#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <nds.h>

#include "art.h"
#include "cover_cache.h"
#include "media.h"
#include "decoder.h"
#include "flow.h"

// Texture memory: VRAM B (texture slot 0) and D (slot 1), 26 covers of 64x64.
#define TEX 64
#define TEX_SLOTS 26
#define PH_NOTE 0           // Placeholder textures
#define PH_FOLDER 1
#define COVERS (TEX_SLOTS - 2)
#define VIS 6               // Covers drawn on each side of the centre
#define KEEP 10             // Covers kept loaded on each side

// Layout in f32 (4096 = one cover width), tuned with a PC model of this
// code: camera distance, first side cover offset, spacing of the others,
// how far back they stand and how far they are turned.
#define CAM_D floattof32(2.85)
#define OFF floattof32(0.95)
#define SP floattof32(0.27)
#define DEPTH floattof32(0.6)
#define ANG (52 * DEGREES_IN_CIRCLE / 360)
// Perspective: 50 degree vertical field of view, the cover centres on
// screen line 78 (off-axis frustum), near plane 0.5, far plane 10.
#define NEAR_H 0.23316      // 0.5 * tan(25 deg)
#define HORIZON_K 0.1875    // (96 - 78) / 96
#define PX_PER_UNIT 206     // Screen pixels per unit at distance 1

// Floor reflection: bands of falling opacity under each cover.
#define BANDS 5
static const uint8_t band_alpha[BANDS] = { 10, 7, 5, 3, 1 };
#define REFL 0.36

enum { S_TEX, S_NONE };

typedef struct {
    int entry;              // -1 = free
    uint8_t state;
} slot_t;

static slot_t slots[COVERS];
static uint32_t revision;
static char cwd[256] = "\x01";
static int pos;             // 1/256 entries
static int drag = FLOW_NO_DRAG;
static bool dirty = true, shown, moving;
static bool crowded;        // Opening a neighbour could read a large folder
static uint16_t frame_color = 0xFFFF;
static int side_shade = 24, gloss_alpha = 4;
static const uint16_t *style_note, *style_folder;   // of the theme, which outlives them

// The storage driver must only see 32-byte-aligned buffers (see
// engine/decoder.c).
static uint16_t cover[COVER_BOX * COVER_BOX] __attribute__((aligned(32)));

// ---------------------------------------------------------------------------
// Textures

// Texture memory byte offset -> CPU address (bank mapped to LCD).
static uint16_t *vram_at(uint32_t off)
{
    return off < 0x20000 ? VRAM_B + off / 2 : VRAM_D + (off - 0x20000) / 2;
}

static void vram_open(uint32_t off, bool open)
{
    if (off < 0x20000)
        vramSetBankB(open ? VRAM_B_LCD : VRAM_B_TEXTURE_SLOT0);
    else
        vramSetBankD(open ? VRAM_D_LCD : VRAM_D_TEXTURE_SLOT1);
}

static uint16_t *tex_addr(int s)
{
    return vram_at((uint32_t)s * TEX * TEX * 2);
}

static uint32_t tex_format(int s)
{
    return ((uint32_t)(s * TEX * TEX * 2) >> 3) | (TEXTURE_SIZE_64 << 20) | (TEXTURE_SIZE_64 << 23) |
           ((uint32_t)GL_RGBA << 26);
}

// Copies 64x64 pixels into texture s with a one-texel frame. The bank is
// mapped to the CPU only for the copy.
static void upload(int s, const uint16_t *px)
{
    uint32_t off = (uint32_t)s * TEX * TEX * 2;
    vram_open(off, true);
    uint16_t *d = tex_addr(s);
    for (int y = 0; y < TEX; y++)
        for (int x = 0; x < TEX; x++)
            d[y * TEX + x] = (x == 0 || y == 0 || x == TEX - 1 || y == TEX - 1) ? frame_color
                                                                                : (px[y * TEX + x] | 0x8000);
    vram_open(off, false);
    dirty = true;
}

// ---------------------------------------------------------------------------
// Setup

void flow_init(void)
{
    vramSetBankB(VRAM_B_TEXTURE_SLOT0);
    vramSetBankD(VRAM_D_TEXTURE_SLOT1);
    glInit();
    glEnable(GL_TEXTURE_2D | GL_ANTIALIAS | GL_BLEND);
    glClearColor(0, 0, 0, 0);       // Transparent: the UI bitmap shows behind
    glClearPolyID(63);
    glClearDepth(0x7FFF);
    glViewport(0, 0, 255, 191);
    // Translucent 3D pixels (reflections, anti-aliased edges) blend with
    // the layers behind using their own alpha.
    REG_BLDCNT = BLEND_ALPHA | BLEND_SRC_BG0 | BLEND_DST_BG1 | BLEND_DST_BG2 | BLEND_DST_BACKDROP;
    for (int i = 0; i < COVERS; i++)
        slots[i].entry = -1;
    glFlush(0);
    flow_show(false);
}

void flow_set_style(const uint16_t *note, const uint16_t *folder, uint16_t frame, int shade, int gloss)
{
    frame_color = frame | 0x8000;
    side_shade = shade;
    gloss_alpha = gloss;
    style_note = note;
    style_folder = folder;
    upload(PH_NOTE, note);
    upload(PH_FOLDER, folder);
    // Covers are framed in the new colour: load them again.
    for (int i = 0; i < COVERS; i++)
        slots[i].entry = -1;
}

void flow_restore(void)
{
    flow_show(false);
    if (style_note) flow_set_style(style_note, style_folder, frame_color, side_shade, gloss_alpha);
    revision--;
}

void flow_show(bool on)
{
    if (on)
        REG_DISPCNT |= DISPLAY_BG0_ACTIVE;
    else
        REG_DISPCNT &= ~DISPLAY_BG0_ACTIVE;
    if (on && !shown)
        dirty = true;
    if (!on) { moving=false; drag=FLOW_NO_DRAG; }
    shown = on;
}

// ---------------------------------------------------------------------------
// Drawing

// rel: position relative to the centre (f32). Returns x, z (f32) and the
// turn angle of the cover.
static void layout(int32_t rel, int32_t *x, int32_t *z, int *ang)
{
    int32_t a = rel < 0 ? -rel : rel;
    int s = rel < 0 ? -1 : 1;
    if (a < 4096)
    {
        *x = mulf32(rel, OFF);
        *z = -mulf32(a, DEPTH);
        *ang = s * (int)((int64_t)a * ANG >> 12);
    }
    else
    {
        *x = s * (OFF + mulf32(a - 4096, SP));
        *z = -DEPTH;
        *ang = s * ANG;
    }
}

// Quad over the cover's width from y_bottom to y_top (v16), texture rows
// t_top..t_bottom (1/16 texels).
static void quad(int y_bottom, int y_top, int t_top, int t_bottom)
{
    glBegin(GL_QUADS);
    glTexCoord2t16(0, t_top);
    glVertex3v16(-2048, y_top, 0);
    glTexCoord2t16(TEX * 16, t_top);
    glVertex3v16(2048, y_top, 0);
    glTexCoord2t16(TEX * 16, t_bottom);
    glVertex3v16(2048, y_bottom, 0);
    glTexCoord2t16(0, t_bottom);
    glVertex3v16(-2048, y_bottom, 0);
    glEnd();
}

static int find_slot(int entry)
{
    for (int i = 0; i < COVERS; i++)
        if (slots[i].entry == entry)
            return i;
    return -1;
}

static void draw_cover(const browser_t *br, int e, int32_t rel, int id)
{
    int32_t x, z;
    int ang;
    layout(rel, &x, &z, &ang);
    int s = find_slot(e);
    int tex = s >= 0 && slots[s].state == S_TEX ? 2 + s : br->entries[e].dir ? PH_FOLDER : PH_NOTE;
    int32_t a = rel < 0 ? -rel : rel;
    if (a > 4096)
        a = 4096;
    int shade = 31 - ((31 - side_shade) * a >> 12);

    glPushMatrix();
    glTranslatef32(x, 0, z);
    glRotateYi(ang);
    GFX_TEX_FORMAT = tex_format(tex);
    GFX_COLOR = RGB15(shade, shade, shade);
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(0));
    quad(-2048, 2048, 0, TEX * 16);
    // Reflection: the cover mirrored under itself, fading out.
    for (int i = 0; i < BANDS; i++)
    {
        int ya = -2048 - (int)(REFL * 4096) * i / BANDS;
        int yb = -2048 - (int)(REFL * 4096) * (i + 1) / BANDS;
        int ta = TEX * 16 - (int)(REFL * TEX * 16) * i / BANDS;
        int tb = TEX * 16 - (int)(REFL * TEX * 16) * (i + 1) / BANDS;
        glPolyFmt(POLY_ALPHA(band_alpha[i]) | POLY_CULL_NONE | POLY_ID(1 + id));
        quad(yb, ya, ta, tb);
    }
    // Gloss: a faint white sheen over the upper part, just in front.
    if (gloss_alpha > 0)
    {
        GFX_TEX_FORMAT = 0;
        GFX_COLOR = RGB15(31, 31, 31);
        glTranslatef32(0, 0, 16);
        glPolyFmt(POLY_ALPHA(gloss_alpha) | POLY_CULL_NONE | POLY_ID(20 + id));
        quad(200, 2048, 0, 0);
    }
    glPopMatrix(1);
}

static void projection(void)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustumf32(floattof32(-NEAR_H * 4 / 3), floattof32(NEAR_H * 4 / 3),
                 floattof32(-NEAR_H * (1 + HORIZON_K)), floattof32(NEAR_H * (1 - HORIZON_K)),
                 floattof32(0.5), floattof32(10));
    glMatrixMode(GL_MODELVIEW);
}

static void render(const browser_t *br)
{
    projection();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef32(0, 0, -CAM_D);
    int ce = (pos + 128) >> 8;
    // Far to near, so the translucent parts blend in order.
    for (int a = VIS; a >= 0; a--)
        for (int sgn = -1; sgn <= 1; sgn += 2)
        {
            if (a == 0 && sgn > 0)
                continue;
            int e = ce + sgn * a;
            if (e >= 0 && e < br->count)
                draw_cover(br, e, (e * 256 - pos) * 16, sgn * a + VIS);
        }
    glFlush(GL_TRANS_MANUALSORT);
}

void flow_forget(void) { revision--; }

static char song[512], asked[512];      // of track_art and folder_art, which are not finished with these

bool flow_frame(const browser_t *br)
{
    if (revision != br->revision || strcmp(cwd, br->cwd) != 0)
    {
        revision = br->revision;
        // Another folder: new covers, no travel from the old position.
        snprintf(cwd, sizeof(cwd), "%s", br->cwd);
        for (int i = 0; i < COVERS; i++)
            slots[i].entry = -1;
        pos = br->cursor * 256;
        drag = FLOW_NO_DRAG;
        dirty = true;
        cover_forget();
        song[0]=asked[0]='\0';
        unsigned bytes = 0;
        for (int i = 0; i < br->count && bytes < COVER_DIR_BYTES; i++)
            bytes += cover_dir_bytes(br->entries[i].name);
        crowded = bytes >= COVER_DIR_BYTES;
    }
    int max = br->count > 0 ? (br->count - 1) * 256 : 0;
    int target = drag != FLOW_NO_DRAG ? drag : br->cursor * 256;
    if (target < 0)
        target = 0;
    if (target > max)
        target = max;
    int d = target - pos;
    if (d != 0)
    {
        // Ease out, at least 1/20 cover per frame.
        int step = d / 4;
        if (step > -13 && step < 13)
            step = d > 0 ? (d < 13 ? d : 13) : (d > -13 ? d : -13);
        pos += step;
        dirty = true;
    }
    moving = pos != target;
    if (dirty && shown)
    {
        dirty = false;
        render(br);
    }
    return moving;
}

bool flow_moving(void)
{
    return moving || drag != FLOW_NO_DRAG;
}

void flow_drag(int p)
{
    drag = p;
}

int flow_pos(void)
{
    return pos;
}

int flow_hit(const browser_t *br, int px, int py)
{
    if (br->count == 0)
        return -1;
    int ce = (pos + 128) >> 8;
    if (py < 36 || py > 128)
        return -1;
    // The closest projected centre can be a side cover even when the
    // stylus is on the centre texture. Test their actual projected spans,
    // front first, then allow a four-pixel margin in a gap.
    int best=-1, distance=5;
    for (int k=0;k<=2*VIS;k++)
    {
        int e=ce+((k&1) ? (k+1)/2 : -(k/2));
        if (e<0 || e>=br->count) continue;
        int32_t x,z;
        int ang;
        layout((e*256-pos)*16,&x,&z,&ang);
        int sine=sinLerp(ang)/2, cosine=cosLerp(ang)/2;
        int depth=CAM_D-z;
        int left=128+(x-cosine)*PX_PER_UNIT/(depth-sine);
        int right=128+(x+cosine)*PX_PER_UNIT/(depth+sine);
        int d=px<left ? left-px : px>right ? px-right : 0;
        if (d>=distance || abs(py-78)>2048*PX_PER_UNIT/(depth-abs(sine))+4) continue;
        if (!d) return e;
        distance=d;
        best=e;
    }
    return best;
}

// ---------------------------------------------------------------------------
// Reduce a 96x96 thumbnail into a 64x64 texture in place. Each 3x3 source
// cell gives four pixels with area weights 4,2,2,1. The smaller output
// advances behind both source rows, so unconsumed inputs stay intact.
static void shrink(void)
{
    for (int y=0;y<TEX;y++)
        for (int x=0;x<TEX;x++)
        {
            int ix=x*3/2, iy=y*3/2;
            const uint16_t *p=cover+iy*COVER_BOX+ix;
            unsigned a=p[(y&1)*COVER_BOX+(x&1)];
            unsigned b=p[(y&1)*COVER_BOX+1-(x&1)];
            unsigned c=p[(1-(y&1))*COVER_BOX+(x&1)];
            unsigned d=p[(1-(y&1))*COVER_BOX+1-(x&1)];
            unsigned out=0x8000;
            for (int shift=0;shift<15;shift+=5)
                out |= (((a>>shift&31)*4+(b>>shift&31)*2+(c>>shift&31)*2+(d>>shift&31)+4)/9)<<shift;
            cover[y*TEX+x]=(uint16_t)out;
        }
}

// Both return 1 with the picture in cover, 0 without one, -1 for "go on in the
// next turn". What is known by then is kept for the same path.
static int track_art(const char *path)
{
    static track_info_t info;
    static bool known;
    if (strcmp(song,path))
    {
        known=decoder_supported(path) && decoder_probe(path,&info);
        snprintf(song,sizeof(song),"%s",path);
        if (known && media_enough()) return -1;
    }
    const cover_result_t got=known ? cover_fetch(path,&info,cover,COVER_BOX,media_art_background(),media_enough) : COVER_NONE;
    if (got==COVER_LATER) return -1;
    song[0]='\0';
    return got==COVER_READY;
}

static int folder_art(const char *dir)
{
    static char p[512];
    static enum { FILES, FIRST_SONG, SONG } step;
    int len=(int)strlen(dir);
    if (!len || len>=(int)sizeof(p)-3) return 0;
    if (strcmp(asked,dir))
    {
        strcpy(asked,dir);
        snprintf(p,sizeof(p),"%s%sx",dir,dir[len-1]=='/' ? "" : "/");
        step=FILES;
    }
    int result=0;
    if (step==FILES)
    {
        const cover_result_t got=cover_fetch(p,NULL,cover,COVER_BOX,media_art_background(),media_enough);
        if (got==COVER_LATER) return -1;
        if (got==COVER_READY) result=1;
        else
        {
            step=FIRST_SONG;
            if (media_enough()) return -1;
        }
    }
    if (step==FIRST_SONG)
    {
        DIR *d=opendir(dir);
        int scanned=0;
        unsigned bytes=0;
        struct dirent *e;
        len=(int)(strrchr(p,'/')+1-p);
        while (d && bytes<COVER_DIR_BYTES && (e=readdir(d)))
        {
            bytes+=cover_dir_bytes(e->d_name);
            if ((++scanned&31)==0 && art_yield && art_yield()) { result=-1; break; }
            if (*e->d_name=='.' || e->d_type==DT_DIR || !decoder_supported(e->d_name) ||
                strlen(e->d_name)>=sizeof(p)-len) continue;
            strcpy(p+len,e->d_name);
            step=SONG;
            break;
        }
        if (d) closedir(d);
    }
    if (step==SONG) result=track_art(p);
    if (result>=0) asked[0]='\0';
    return result;
}

// A slot for 'entry': a free one, else the one farthest from the cursor
// if that is outside the kept range.
static int take_slot(int cursor)
{
    int best = -1, best_d = KEEP;
    for (int i = 0; i < COVERS; i++)
    {
        if (slots[i].entry < 0)
            return i;
        int d = abs(slots[i].entry - cursor);
        if (d > best_d)
        {
            best_d = d;
            best = i;
        }
    }
    return best;
}

void flow_work(const browser_t *br, bool neighbors)
{
    if (!shown || !br->count || revision!=br->revision || strcmp(cwd,br->cwd) ||
        moving || drag!=FLOW_NO_DRAG) return;
    int c=br->cursor;
    static char path[512];
    // A large folder loads only the selected entry, as in economy mode.
    for (int k=0;k<=(neighbors && !crowded ? 2*KEEP:0);k++)
    {
        int e=c+((k&1) ? (k+1)/2 : -(k/2));
        if (e<0 || e>=br->count || find_slot(e)>=0) continue;
        int s=take_slot(c);
        if (s<0) return;
        snprintf(path,sizeof(path),"%s",browser_path(br,e));
        int r;
        if (br->entries[e].dir) r=folder_art(path);
        else if (media_art_box()==COVER_BOX && e==media_pv_index && media_pv_loaded)
        {
            r=media_pv_ok ? 1:0;
            if (r) memcpy(cover,media_pv_art,sizeof(cover));
        }
        else if (media_art_box()==COVER_BOX && media_np_ok && !strcmp(path,media_np_key))
        {
            memcpy(cover,media_np_art,sizeof(cover));
            r=1;
        }
        else r=track_art(path);
        if (r<0) return;
        slots[s].entry=e;
        slots[s].state=r>0 ? S_TEX : S_NONE;
        if (r>0)
        {
            shrink();
            upload(2+s,cover);
        }
        return;
    }
}
