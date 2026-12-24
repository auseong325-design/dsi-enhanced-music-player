// The bottom drawer: toys to fiddle with while the music plays. They
// lie in the drawer (box) or one of them is in the hand. What a toy does is
// in player/toys.twl, one file each; this page gives it the stylus, time,
// sound, pictures and the song.
//
// Time: the ARM7 puts 240 stylus positions a second into a ring (pen.c) and
// each of them is one step of movement and sound, taken between two blocks
// of the decoder (studio_quick). The picture follows once a frame.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <nds.h>
#include "shell.h"
#include "icons.h"
#include "../audio_out.h"
#include "../flow.h"
#include "../media.h"
#include "../pc_sound.h"
#include "../player.h"
#include "../storage.h"
#include "../../../toys.twl/floor.h"
#include "../../../toys.twl/toy.h"
#include "../../../toys.twl/gen/box.h"
#include "pen_ipc.h"

enum { VIEW_BOX, VIEW_TOY, VIEW_LIST };         // LIST: the drawer's own file is missing, names only
enum { SAVE_ROOM = 64 };
enum { SLOT_COVER = 36, SLOT_NAME, SLOT_TITLE, SLOT_ARTIST, SLOT_TIME, SLOT_TIP, SLOT_LINE = SLOT_TIP + 3 };

static int view, which;                         // the toy in the hand
static bool open_, loaded, going, go_has;
static int go_page = -1;
static char go_arg[512];
static int show_in;                             // pictures until the 3D layer appears
static uint32_t frames;
static bool top_now;
static struct {
    char magic[4];
    uint8_t version, last, spare[2];
    struct { int16_t x, y, a; uint8_t placed, size, data[SAVE_ROOM]; } t[TOYS];
} kept;
static bool kept_read, kept_dirty;

static const uint8_t wear_set[3] = {1, 0, 2};   // sp.toy_wear: 0 as it was, 1 new, 2 worn -> the three states of a file
static const uint8_t loud_set[3] = {110, 200, 0};       // sp.toy_sound: 0 low, 1 normal, 2 off, of 256

static bool there(int i) { return toys[i] != NULL; }
// Two telephones share one place: kept.spare[0] tells which one lies there.
static bool second(int i) { return i == TOY_PHONE && toy_phone_2 && (kept.spare[0] & 1); }
static const toy_t *toy_at(int i) { return second(i) ? toy_phone_2 : toys[i]; }
static const char *name_of(int i) { return TX(toy_at(i)->ko, toy_at(i)->en); }

// ---------------------------------------------------------------------------
// What the toys may ask for (toy.h)

static tune_t song;
const tune_t *tune(void) { return &song; }
uint32_t toy_ms(void) { return ms(); }
void toy_changed(void) { kept_dirty = true; }
void toy_top(void) { top_now = true; }

float toy_random(void)
{
    static uint32_t seed = 1;
    if (seed == 1) seed = cpuGetTiming() | 1;
    seed = seed * 1664525u + 1013904223u;
    return (seed >> 8) * (1.f / 16777216);
}

void toy_go(int page, const char *arg)
{
    // At the end of the tick: the toy that asks is in the middle of its own step and is put away by this.
    if (go_page >= 0) return;
    go_page = page;
    go_has = arg != NULL;
    snprintf(go_arg, sizeof(go_arg), "%s", arg ? arg : "");
}

void tune_key(int what)
{
    if (what == TUNE_PAUSE) app_do(ACT_PLAY_PAUSE, 0);
    else app_do(what == TUNE_NEXT ? ACT_NEXT : ACT_PREV, 0);
}

void tune_seek(uint32_t to)
{
    // The player may be in the next song since listen(). Its path is changed in place, only the number tells.
    static now_playing_t n;
    if (!song.valid || song.remote) return;
    player_now(&n);
    if (n.valid && now()->np.valid && n.index == now()->np.index) app_do(ACT_SEEK_TO, (int)(song.len && to > song.len ? song.len : to));
}

bool tune_cover(uint16_t *out, int size)
{
    const int box = media_art_box();
    if (!now()->np.valid || !media_np_ok || strcmp(media_np_key, now()->np.path) || size < 1 || size > MEDIA_ART_MAX) return false;
    // The mean of the pixels each one covers, without a division per pixel: 128 x 128 would take a tenth of a second.
    uint8_t from[MEDIA_ART_MAX + 1];
    for (int i = 0; i <= size; i++) from[i] = i * box / size;
    for (int y = 0; y < size; y++)
    {
        const int y0 = from[y], y1 = from[y + 1] > y0 ? from[y + 1] : y0 + 1;
        unsigned wide = 0, part = 0;                    // 65536 / the number of pixels, for the last width
        if (y % 16 == 15) pump();
        for (int x = 0; x < size; x++)
        {
            const int x0 = from[x], x1 = from[x + 1] > x0 ? from[x + 1] : x0 + 1;
            unsigned r = 0, g = 0, b = 0;
            for (const uint16_t *line = media_np_art + y0 * box, *end = media_np_art + y1 * box; line < end; line += box)
                for (int u = x0; u < x1; u++) { r += line[u] & 31; g += line[u] >> 5 & 31; b += line[u] >> 10 & 31; }
            if (wide != (unsigned)(x1 - x0)) { wide = x1 - x0; part = 65536 / (wide * (y1 - y0)) + 1; }
            out[y * size + x] = 0x8000 | (b * part >> 16) << 10 | (g * part >> 16) << 5 | r * part >> 16;
        }
    }
    return true;
}

void row(int slot, int x, int y, int w, const char *text, uint16_t color, int align)
{
    if (!part(slot, hs(hi(hi(hi(7, x | y << 8), w | align << 9), color), text))) return;
    rect(TOP, x, y, w, 14, T->panel);
    label(TOP, x, y, w, text, color, align);
}

void row16(int slot, int x, int y, int w, const char *text, uint16_t color, int align)
{
    if (!part(slot, hs(hi(hi(hi(9, x | y << 8), w | align << 9), color), text))) return;
    rect(TOP, x, y, w, 18, T->panel);
    label16(TOP, x, y, w, text, color, align);
}

bool area(int slot, int x, int y, int w, int h, uint32_t key, bool all)
{
    if (!part(slot, key) && !all) return false;
    rect(TOP, x, y, w, h, T->panel);
    return true;
}

void ring2(int cx, int cy, int r0, int r1, uint16_t c)
{
    for (int y = -r1; y <= r1; y++)
    {
        int out = -1, in = -1;                  // half of the row that lies in the disc, and in the hole
        while ((out + 1) * (out + 1) + y * y <= r1 * r1 + r1) out++;
        while (r0 > 0 && (in + 1) * (in + 1) + y * y < r0 * r0) in++;
        if (out < 0) continue;
        if (in < 0) { rect(TOP, cx - out, cy + y, 2 * out + 1, 1, c); continue; }
        rect(TOP, cx - out, cy + y, out - in, 1, c);
        rect(TOP, cx + in + 1, cy + y, out - in, 1, c);
    }
}

void line2(int x0, int y0, int x1, int y1, uint16_t c)
{
    const int dx = abs(x1 - x0), dy = abs(y1 - y0), n = dx > dy ? dx : dy;
    for (int i = 0; i <= n; i++) rect(TOP, n ? x0 + (x1 - x0) * i / n : x0, n ? y0 + (y1 - y0) * i / n : y0, 1, 1, c);
}

int words(uint16_t *px, int w, int h, int x, int y, int room, const char *text, int font, uint16_t ink, bool hand)
{
    enum { WIDE = 40, HIGH = 24 };              // room for one letter
    uint16_t *cell = malloc(256 * HIGH * 2);
    if (!cell || !text) { free(cell); return 0; }
    const int dots = 2 * utext_width_font(font, ".");
    const bool cut = utext_width_font(font, text) > room;
    int at = 0;
    for (unsigned n = 0; *text; n++)
    {
        char one[8] = "";
        int k = 1;
        while ((text[k] & 0xC0) == 0x80 && k < 6) k++;
        memcpy(one, text, k);
        text += k;
        int step = utext_width_font(font, one);
        if (cut && at + step > room - dots) { strcpy(one, ".."); step = dots; text = ""; }
        for (int i = 0; i < HIGH; i++) memset(cell + i * 256, 0, WIDE * 2);
        utext_offscreen(cell);
        utext_draw(UTEXT_OFFSCREEN, font, 4, 4, step + 2, one, ink | 0x8000);
        const int up = hand ? (int)(n * 5 % 7) / 3 - 1 : 0;     // no two letters stand on the same height
        for (int v = 0; v < HIGH; v++)
            for (int u = 0; u < WIDE; u++)
            {
                const int tx = x + at + u - 4, ty = y + v - 4 + up;
                if ((cell[v * 256 + u] & 0x8000) && tx >= 0 && tx < w && ty >= 0 && ty < h) px[ty * w + tx] = cell[v * 256 + u];
            }
        at += step;
    }
    free(cell);
    return at;
}

// ---------------------------------------------------------------------------
// The song: its place between two looks at the player, how loud it is, beats

static void listen(void)
{
    static uint32_t seen_ms, seen_at, last_beat, look;
    static int32_t slow;                        // the mean of the bass, for beats
    static int16_t pcm[2 * 1024];
    const now_playing_t *np = &now()->np;
    song.valid = np->valid;
    if (!np->valid)
    {
        song = (tune_t){.title = "", .artist = ""};
        return;
    }
    // With its place in the list: for one picture the path can be the next song's while the title is still the old one,
    // and what is written on a label then must be written again.
    const uint32_t id = (hs(3, np->path) + (uint32_t)np->index * 2654435761u) | 1;
    if (id != song.id) seen_ms = ~0u;
    const char *slash = strrchr(np->path, '/');
    song.title = np->info.tags.title[0] ? np->info.tags.title : slash ? slash + 1 : np->path;
    song.artist = np->info.tags.artist;
    song.id = id;
    song.playing = np->state == PS_PLAYING;
    song.len = np->len_ms;
    song.remote = now()->pc;
    if (np->pos_ms != seen_ms) { seen_ms = np->pos_ms; seen_at = ms(); }
    const uint32_t since = song.playing ? ms() - seen_at : 0;
    song.ms = seen_ms + (since < 400 ? since : 400);
    song.beat = song.beat > .035f ? song.beat - .035f : 0;
    if (!song.playing || (frames & 1)) { if (!song.playing) song.level *= .95f; return; }
    if (player_audio_low() || !audio_peek_stereo(pcm, 1024)) return;
    int32_t bass = 0, low = 0, sum = 0;
    for (int i = 0; i < 2048; i += 8)           // every fourth frame, both channels
    {
        const int32_t v = (pcm[i] + pcm[i + 1]) >> 1;
        sum += v < 0 ? -v : v;
        bass += (v - bass) >> 4;                // up to about 120 Hz
        low += bass < 0 ? -bass : bass;
    }
    const float loud = sum * (1.f / 256 / 9000);
    song.level += ((loud > 1 ? 1 : loud) - song.level) * .35f;
    low >>= 8;
    look++;
    if (low > 260 && low > slow + (slow >> 1) && ms() - last_beat > 230) { last_beat = ms(); song.beat = 1; }
    slow += (low - slow) / (look < 30 ? 6 : 24);
}

// ---------------------------------------------------------------------------
// Kept between two sessions: where the toys lie, and up to 64 bytes each

static const char *kept_path(void)
{
    static char path[96];
    snprintf(path, sizeof(path), "%s_dsimusic/drawer/toys.dat", card());
    return path;
}

static void kept_load(void)
{
    if (!kept_read)
    {
        kept_read = true;
        if (store_load(kept_path(), &kept, sizeof(kept), false) != sizeof(kept) || memcmp(kept.magic, "TOYS", 4) || kept.version != 1)
        {
            memset(&kept, 0, sizeof(kept));
            memcpy(kept.magic, "TOYS", 4);
            kept.version = 1;
        }
        if (kept.last > TOYS) kept.last = 0;
        for (int i = 0; i < TOYS; i++)
            if (there(i) && toys[i]->save && toys[i]->save_size <= SAVE_ROOM && kept.t[i].size == toys[i]->save_size)
                memcpy(toys[i]->save, kept.t[i].data, toys[i]->save_size);
    }
}

static void kept_save(void)
{
    if (!kept_dirty || pico_usb_shut()) return;     // later: toys_put_back()
    for (int i = 0; i < TOYS; i++)
        if (there(i) && toys[i]->save && toys[i]->save_size <= SAVE_ROOM)
        {
            kept.t[i].size = toys[i]->save_size;
            memcpy(kept.t[i].data, toys[i]->save, toys[i]->save_size);
        }
    char dir[64];
    snprintf(dir, sizeof(dir), "%s_dsimusic/drawer", card());
    mkdir(dir, 0777);
    if (store_save(kept_path(), &kept, sizeof(kept))) kept_dirty = false;
}

// While USB has the cartridge the toys come out of the memory.
bool toy_card(void) { return !pico_usb_shut(); }
bool toy_mic(void) { return !pico_usb_speaker(); }
void toy_no_card(void) { toast(TX("PC 연결을 끝내면 할 수 있어요", "Possible after the PC connection")); }

void toy_keep(void) { kept_dirty = true; kept_save(); }

static bool carries;
bool toys_carried(void) { return carries; }

bool toys_carry(void)
{
    const int wear = wear_set[sp.toy_wear % 3];
    if (carries) return true;
    kept_load();
    carries = !pack_carry("box", BOX_MAKE, wear);
    for (int i = 0; carries && i < TOYS; i++)
    {
        const int n = (i + (kept.last ? kept.last - 1 : 0)) % TOYS;
        if (there(n) && pack_carry(toy_at(n)->id, toy_at(n)->make, wear) == PACK_NO_MEMORY) break;
        if (i == TOYS - 1 && toy_phone_2)       // and the telephone that is not in its place
        {
            const toy_t *t = second(TOY_PHONE) ? toys[TOY_PHONE] : toy_phone_2;
            pack_carry(t->id, t->make, wear);
        }
    }
    if (!carries) pack_put_back();
    return carries;
}

void toys_put_back(void)
{
    if (!carries) return;
    pack_put_back();
    carries = false;
    for (int i = 0; i < TOYS; i++)
    {
        const bool held = open_ && view == VIEW_TOY && which == i;
        if (there(i) && toys[i]->card && !(held && !second(i))) toys[i]->card();
        if (i == TOY_PHONE && toy_phone_2 && toy_phone_2->card && !(held && second(i))) toy_phone_2->card();
    }
    kept_save();
}

// ---------------------------------------------------------------------------
// The drawer with everything in it

static heap_thing_t heap[TOYS + 1];             // the last one: the finger on the bare floor
static uint8_t heap_of[TOYS + 1];               // which toy
static int heap_n;                              // toys in it
static int in_hand = -1, marked = -1;           // index into heap
static float hand[2], grip[2], tilt[2], rise[TOYS + 1];
static int hand_steps, still;
static bool hand_moved, finger;
static float hand_x, hand_y;

// What the picture shows of the floor, in centimetres: see box_eye().
#define BOX_WIDE 11.3f
#define BOX_HIGH 7.1f
#define BOX_LEAN 24.f

static void heap_put(int k)                     // its own place in a tidy drawer
{
    const int i = heap_of[k];
    heap[k] = (heap_thing_t){.r = box_form[i].r, .half = box_form[i].half, .heavy = box_form[i].heavy};
    heap[k].x = (i % 4 - 1.5f) * 5.4f + (i / 4 & 1 ? .25f : -.25f);
    heap[k].y = (1 - i / 4) * 4.5f;
    heap[k].a = (i * 37 % 11 - 5) * .06f;
}

static void heap_fill(void)
{
    heap_n = 0;
    in_hand = marked = -1;
    finger = false;
    for (int i = 0; i < TOYS; i++)
    {
        if (!there(i)) continue;
        const int k = heap_n++;
        heap_of[k] = i;
        heap_put(k);
        if (kept.t[i].placed)
        {
            heap[k].x = clampf(kept.t[i].x * .01f, -BOX_WIDE + 1, BOX_WIDE - 1);
            heap[k].y = clampf(kept.t[i].y * .01f, -BOX_HIGH + 1, BOX_HIGH - 1);
            heap[k].a = clampf(kept.t[i].a * .001f, -3.15f, 3.15f);
        }
        rise[k] = 0;
    }
    tilt[0] = tilt[1] = 0;
    still = 0;
}

static void heap_keep(void)
{
    for (int k = 0; k < heap_n; k++)
    {
        const int i = heap_of[k];
        const int16_t x = (int16_t)(heap[k].x * 100), y = (int16_t)(heap[k].y * 100), a = (int16_t)(heap[k].a * 1000);
        if (kept.t[i].placed && kept.t[i].x == x && kept.t[i].y == y && kept.t[i].a == a) continue;
        kept.t[i].x = x; kept.t[i].y = y; kept.t[i].a = a;
        kept.t[i].placed = 1;
        kept_dirty = true;
    }
}

static void box_eye(void)
{
    // From above, leaning towards the reader. The strip covers the first 22 lines.
    const mt away = mt_move(0, 0, -36.5f), lean = mt_turn(0, -BOX_LEAN), look = mt_mul(&away, &lean);
    gx_look(&look, 24, 54, .13f);
}

static int box_find(int x, int y)
{
    // What lies under the stylus: the nearest one, tall things a little earlier.
    int best = -1;
    float near = 9;
    for (int k = 0; k < heap_n; k++)
    {
        const mt m = mt_move(0, 0, box_form[heap_of[k]].tall * .5f);
        float px, py;
        if (!gx_pick(&m, x, y, 0, &px, &py)) continue;
        const float c = cosf(heap[k].a), s = sinf(heap[k].a);
        px -= heap[k].x;
        py -= heap[k].y;
        const float along = clampf(px * c + py * s, -heap[k].half, heap[k].half);
        const float dx = px - along * c, dy = py - along * s, d = sqrtf(dx * dx + dy * dy) - heap[k].r;
        if (d < .35f && d < near) { near = d; best = k; }
    }
    return best;
}

static void pick_up(int k);

static void box_pen(int what, int x, int y)
{
    float px, py;
    const bool on = gx_pick(&mt_one, x, y, 0, &px, &py);
    if (what == PEN_ON)
    {
        in_hand = marked = box_find(x, y);
        top_now = true;
        hand_steps = 0;
        hand_moved = false;
        hand_x = x; hand_y = y;
        still = 0;
        if (!on) return;
        hand[0] = px; hand[1] = py;
        if (in_hand >= 0) { grip[0] = px - heap[in_hand].x; grip[1] = py - heap[in_hand].y; }
        else
        {
            finger = true;
            heap[heap_n] = (heap_thing_t){.x = px, .y = py, .r = .45f, .heavy = 1, .held = true};
        }
    }
    else if (what == PEN_GO)
    {
        if (fabsf(x - hand_x) + fabsf(y - hand_y) > 5) hand_moved = true;
        if (on) { hand[0] = px; hand[1] = py; }
    }
    else
    {
        const int k = in_hand;
        if (k >= 0) heap[k].held = false;
        in_hand = -1;
        finger = false;
        still = 0;
        if (k >= 0 && !hand_moved && hand_steps < 150) pick_up(k);
    }
}

static void box_step(void)
{
    static unsigned turn;
    static uint8_t rest[TOYS + 1];
    hand_steps++;
    if (++turn & 3) return;                     // 60 times a second is enough here
    for (int k = 0; k <= heap_n; k++) if (rest[k]) rest[k]--;
    const float dt = 4 * DT;
    const bool leaning = fabsf(tilt[0]) + fabsf(tilt[1]) > 1;
    if (in_hand >= 0 && hand_moved)
    {
        heap_thing_t *o = &heap[in_hand];
        o->held = true;
        o->vx = clampf((hand[0] - grip[0] - o->x) * 22, -60, 60);
        o->vy = clampf((hand[1] - grip[1] - o->y) * 22, -60, 60);
        o->w *= .8f;
    }
    if (finger)
    {
        heap_thing_t *o = &heap[heap_n];
        o->vx = clampf((hand[0] - o->x) * 30, -60, 60);
        o->vy = clampf((hand[1] - o->y) * 30, -60, 60);
    }
    // Everything asleep: nothing to work out.
    if (still > 40 && !leaning && !finger && !(in_hand >= 0 && hand_moved)) return;
    heap_hit_t hit[4];
    const int n = heap_step(heap, heap_n + finger, BOX_WIDE, BOX_HIGH, tilt, hit, 4, dt);
    for (int i = 0; i < n; i++)
    {
        if (hit[i].a >= heap_n || rest[hit[i].a]) continue;
        rest[hit[i].a] = 3;                     // one knock in 50 ms each
        const int a = heap_of[hit[i].a];
        const float loud = clampf(hit[i].hard * .016f, .05f, .9f), pan = heap[hit[i].a].x / BOX_WIDE * .7f;
        if (hit[i].b == heap_n && finger) continue;
        snd(hit[i].b < 0 ? S_BOX_WALL : box_form[a].soft ? S_BOX_SOFT : S_BOX_HARD, loud, 1.15f - box_form[a].heavy * .12f, pan);
    }
    float fast = 0;
    for (int k = 0; k < heap_n; k++) fast += fabsf(heap[k].vx) + fabsf(heap[k].vy) + fabsf(heap[k].w);
    still = fast < .05f ? still + 1 : 0;
    tilt[0] *= .9f;
    tilt[1] *= .9f;
}

static void box_draw(void)
{
    box_eye();
    for (int k = 0; k < heap_n; k++)
    {
        const int i = heap_of[k];
        const float want = k == in_hand ? .5f : k == marked ? .7f : 0;
        rise[k] += (want - rise[k]) * .3f;
        mt s = mt_move(heap[k].x + .25f + rise[k] * .5f, heap[k].y - .3f - rise[k] * .5f, .02f + k * .004f), a = mt_turn(2, heap[k].a * 57.2958f);
        mt wide = mt_scale((heap[k].half + heap[k].r) * 1.35f, heap[k].r * 1.35f, 1);
        s = mt_mul(&s, &a);
        s = mt_mul(&s, &wide);
        gx_part(&s, &box_part[BOX_SHADOW]);
        mt m = mt_move(heap[k].x, heap[k].y, rise[k]);
        m = mt_mul(&m, &a);
        gx_part(&m, &box_part[second(i) ? BOX_LIE : i]);
    }
}

static void box_keys(unsigned down, unsigned rep)
{
    if (!loaded) return;                        // the list stands in for a box that found no memory
    // The cross goes from one to the next in that direction.
    const int dx = (rep & KEY_RIGHT ? 1 : 0) - (rep & KEY_LEFT ? 1 : 0), dy = (rep & KEY_UP ? 1 : 0) - (rep & KEY_DOWN ? 1 : 0);
    if (dx || dy)
    {
        int best = -1;
        float score = 1e9f;
        if (marked < 0) best = 0;
        else
            for (int k = 0; k < heap_n; k++)
            {
                const float x = heap[k].x - heap[marked].x, y = heap[k].y - heap[marked].y;
                const float along = x * dx + y * dy, aside = fabsf(x * dy) + fabsf(y * dx);
                if (k == marked || along < .4f || along + aside * 2 > score) continue;
                score = along + aside * 2;
                best = k;
            }
        if (best >= 0 && best != marked) { marked = best; snd(S_BOX_SOFT, .25f, 1.2f, heap[best].x / BOX_WIDE * .5f); top_now = true; }
    }
    if ((down & KEY_A) && marked >= 0) { pick_up(marked); return; }
    if (down & KEY_X)
    {
        // A knock against the whole drawer.
        const float way = toy_random() < .5f ? -1 : 1;
        for (int k = 0; k < heap_n; k++)
        {
            heap[k].vx += way * (30 + toy_random() * 25);
            heap[k].vy += (toy_random() - .5f) * 50;
            heap[k].w += (toy_random() - .5f) * 9;
        }
        snd(S_BOX_WALL, .8f, .8f, 0);
        still = 0;
    }
    if (down & KEY_Y)
    {
        for (int k = 0; k < heap_n; k++) heap_put(k);
        snd(S_BOX_WALL, .4f, 1.2f, 0);
        still = 0;
    }
}

// ---------------------------------------------------------------------------
// What a toy costs, for tests only (make TOY_TIMES=1)

#ifdef TOY_TIMES
#include <malloc.h>
static struct { uint32_t most, sum, n; } cost[2];           // steps, pictures; in cycles of 33.5 MHz
static unsigned most_polys, most_verts;
static void cost_add(int what, uint32_t t)
{
    if (t > cost[what].most) cost[what].most = t;
    cost[what].sum += t;
    cost[what].n++;
}
static void cost_write(const char *id)
{
    if (pico_usb_shut()) return;
    char path[96];
    snprintf(path, sizeof(path), "%s_dsimusic/toy-times.txt", card());
    FILE *f = cost[1].n ? fopen(path, "a") : NULL;
    if (f)
    {
        fprintf(f, "%s: step %u us, worst %u; picture %u us, worst %u; %u polygons, %u vertices; opened %u KB, %u sounds, heap %u\n", id,
                (unsigned)(cost[0].sum / (cost[0].n + 1) * 10 / 335), (unsigned)(cost[0].most * 10 / 335), (unsigned)(cost[1].sum / cost[1].n * 10 / 335),
                (unsigned)(cost[1].most * 10 / 335), most_polys, most_verts, (unsigned)((pack.tex_size + pack.pal_size + pack.data_size + pack.sound_room) >> 10), snd_count, (unsigned)mallinfo().uordblks);
        fclose(f);
    }
    memset(cost, 0, sizeof(cost));
    most_polys = most_verts = 0;
}
#define COST(what, work) do { const uint32_t t0 = cpuGetTiming(); work; cost_add(what, cpuGetTiming() - t0); } while (0)
#else
#define COST(what, work) do { work; } while (0)
#define cost_write(id) ((void)0)
#endif

// ---------------------------------------------------------------------------
// Opening and putting down

static void volume(void) { snd_volume(loud_set[sp.toy_sound % 3] / 256.f * (app_gain() / 32768.f) * (song.playing ? .62f : 1)); }

static const char *trouble(int why)
{
    switch (why)
    {
    case PACK_MISSING: return TX("장난감 파일이 없어요", "Its file is missing");
    case PACK_FOREIGN: return TX("다른 판의 장난감 파일이에요", "Its file is from another version");
    case PACK_NO_MEMORY: return TX("메모리가 모자라요", "Not enough memory");
    case PACK_AWAY: return TX("PC 연결을 끝내면 꺼낼 수 있어요", "After the PC connection");
    default: return TX("장난감 파일이 상했어요", "Its file is damaged");
    }
}

static bool pen_was, swallow = true;            // swallow: the rest of this touch is not the toy's
static int pen_x, pen_y, touched;               // touched: pictures with the stylus on this toy
static unsigned mine;                           // buttons that were pressed on this toy and are still down
static bool tips;
void toy_read(void) { if (tips) { tips = false; top_now = true; } }

static void let_go(void)                        // the stylus and the buttons are taken away from the toy
{
    if (mine)
    {
        const unsigned up = mine & ~KEY_B;      // B counts when a finger lets it go
        mine = 0;
        if (view == VIEW_TOY && loaded && toy_at(which)->keys) toy_at(which)->keys(0, 0, up);
    }
    if (pen_was)
    {
        pen_was = false;
        if (view == VIEW_TOY) { if (loaded && toy_at(which)->pen) toy_at(which)->pen(PEN_OFF, pen_x, pen_y); }
        else if (view == VIEW_BOX) { hand_moved = true; box_pen(PEN_OFF, pen_x, pen_y); }
    }
    swallow = true;
}

static void put_away(void)                      // the open file and everything that uses it
{
    let_go();
    go_page = -1;                               // a page it asked for a moment ago is not opened from somewhere else
    // From here on no step reaches it, whatever leave() waits for.
    const bool was = loaded;
    loaded = false;
    gx_show(false);
    snd_quiet();
    if (was && view == VIEW_TOY && toy_at(which)->leave) toy_at(which)->leave();
    if (was) cost_write(view == VIEW_TOY ? toy_at(which)->id : "box");
    pack_free(&pack);
}

static void hide(void)                          // something of the shell's lies over the toys
{
    gx_show(false);
    show_in = 2;
    let_go();
    snd_quiet();
}

static int load(int v, int i)
{
    put_away();
    const char *id = v == VIEW_TOY ? toy_at(i)->id : "box";
    const int wear = wear_set[sp.toy_wear % 3];
    const int why = pack_load(&pack, id, v == VIEW_TOY ? toy_at(i)->make : BOX_MAKE, wear);
    redraw_all();
    if (why) return why;
    gx_skin(pack.list, pack.tex, pack.tex_size, pack.pal, pack.pal_size);
    snd_open(&pack.bank, wear);
    volume();
    view = v;
    loaded = true;
    show_in = 2;
    return PACK_OK;
}

static void open_box(void)
{
    marked = in_hand = -1;
    const int why = load(VIEW_BOX, 0);
    if (why) { view = VIEW_LIST; toast(trouble(why)); return; }
    heap_fill();
}

static bool take(int i)
{
    if (view == VIEW_BOX) heap_keep();
    const int why = there(i) ? load(VIEW_TOY, i) : PACK_MISSING;
    if (why) { open_box(); toast(trouble(why)); return false; }
    which = i;
    if (kept.last != i + 1) { kept.last = i + 1; kept_dirty = true; }
    touched = 0;
    tips = true;
    loaded = false;                             // no step before it is ready
    toy_at(i)->enter();
    loaded = true;
    return true;
}

static int wanted = -1;                         // taken at the next tick, after the picture of the lifted toy
static int wanted_in;
static void pick_up(int k)
{
    if (wanted >= 0) return;
    marked = k;
    wanted = heap_of[k];
    wanted_in = 5;
    snd(S_BOX_LIFT, .5f, 1, heap[k].x / BOX_WIDE * .5f);
}

static void put_down(void)
{
    const int was = which;
    put_away();
    kept_save();
    open_box();
    for (int k = 0; k < heap_n; k++)
        if (heap_of[k] == was) { rise[k] = 1.6f; snd_in(20, box_form[was].soft ? S_BOX_SOFT : S_BOX_HARD, .5f, 1, heap[k].x / BOX_WIDE * .5f); }
}

static bool phone_ready(bool other)
{
    const toy_t *t = other ? toy_phone_2 : toys[TOY_PHONE];
    return t && pack_ready(t->id, t->make);
}
static void take_phone(bool other)
{
    kept.spare[0] = (uint8_t)((kept.spare[0] & ~1) | other);
    kept_dirty = true;
    take(TOY_PHONE);
}
static void next_toy(void)                      // the two telephones one after the other
{
    if (which == TOY_PHONE && !second(which) && phone_ready(true)) { take_phone(true); return; }
    for (int i = 1; i <= TOYS; i++)
    {
        const int n = (which + i) % TOYS;
        if (n == TOY_PHONE) { if (phone_ready(false) || phone_ready(true)) { take_phone(!phone_ready(false)); return; } }
        else if (there(n) && pack_ready(toys[n]->id, toys[n]->make)) { take(n); return; }
    }
}

// ---------------------------------------------------------------------------
// One step of 1/240 s

static void step(bool down, int x, int y)
{
    if (down && !pen_was && !swallow && y < STRIP) swallow = true;      // the strip is the shell's
    if (swallow) { if (!down) swallow = false; down = false; }
    if (down)
    {
        const int what = pen_was ? PEN_GO : PEN_ON;
        if (y < STRIP) y = STRIP;
        if (what == PEN_ON || x != pen_x || y != pen_y)
        {
            if (view == VIEW_BOX) box_pen(what, x, y);
            else if (toy_at(which)->pen) toy_at(which)->pen(what, x, y);
        }
        pen_x = x;
        pen_y = y;
    }
    else if (pen_was)
    {
        if (view == VIEW_BOX) box_pen(PEN_OFF, pen_x, pen_y);
        else if (toy_at(which)->pen) toy_at(which)->pen(PEN_OFF, pen_x, pen_y);
    }
    pen_was = down;
    snd_tick();
    COST(0, if (view == VIEW_BOX) box_step(); else toy_at(which)->step());
}

static bool pad_touch;                          // as the buttons' own message has it, once a frame
static int pad_x, pad_y;
#ifndef MUSIC_UI_TEST
static pen_ring_t ring __attribute__((aligned(32)));
static uint32_t seen;
static int silent;

static void ring_on(bool on)
{
    if (on)
    {
        memset(&ring, 0, sizeof(ring));
        DC_FlushRange(&ring, sizeof(ring));
        seen = 0;
        silent = 0;
        fifoSendValue32(PEN_FIFO_CHANNEL, (uint32_t)&ring | PEN_EVEN);
    }
    else fifoSendValue32(PEN_FIFO_CHANNEL, 0);
}

static void drain(bool skip)
{
    const pen_ring_t *r = memUncached(&ring);
    const uint32_t head = r->head;
    if (head == seen) return;
    silent = 0;
    if (skip) { seen = head; return; }
    // After a long pause of the program, three pictures are made up for and
    // the rest is dropped, but no touch is lost.
    if (head - seen > PEN_RING - 8) seen = head - (PEN_RING - 8);
    for (; seen != head; seen++)
    {
        const volatile pen_raw_t *s = &r->s[seen % PEN_RING];
        const int px = s->px, y = s->py > 191 ? 191 : s->py;
        const bool down = px & PEN_DOWN;
        if (head - seen > 12 && down == pen_was) continue;
        step(down, px & 255, y);
    }
}
#else
static int silent = 9;
static void ring_on(bool on) { (void)on; }
static void drain(bool skip) { (void)skip; }
#endif

static bool dark(void) { return !app_screens_visible(); }

static bool pad_down(void)
{
#ifndef MUSIC_UI_TEST
    if (!(keysHeld() & KEY_TOUCH)) pad_touch = false;       // the lift may have gone to a button of the strip
#endif
    return pad_touch;
}

static void page_quick(void)
{
    if (!open_ || !loaded) return;
    drain(dark() || show_in > 1);
}

// ---------------------------------------------------------------------------
// The upper sheet: the song above, below it how to touch the toy, later what
// the toy has to say

static void sheet_song(bool all)
{
    static uint16_t *art;
    const uint32_t key = hi(hi(11, song.id), media_np_ok ? hs(1, media_np_key) : 0);
    if (part(SLOT_COVER, key))
    {
        enum { ART = 60 };
        rect(TOP, 17, 48, ART + 2, ART + 2, blend(T->line, T->text, 60));
        if (!art) art = malloc(ART * ART * 2);
        const skin_img_t *note = kit_skinned() ? skin_get("cover_note") : NULL;
        if (art && tune_cover(art, ART)) pixels_draw(TOP, art, ART, ART, ART, 18, 49);
        else if (note && note->w >= ART && note->h >= ART) pixels_draw(TOP, note->px + (note->h - ART) / 2 * note->w + (note->w - ART) / 2, note->w, ART, ART, 18, 49);
        else { rect(TOP, 18, 49, ART, ART, T->bg); kit_stamp(TOP, 41, 73, T->accent); }
        free(art);
        art = NULL;
    }
    char time[32], a[16], b[16];
    row(SLOT_NAME, 88, 47, 152, view == VIEW_TOY ? name_of(which) : view == VIEW_BOX && marked >= 0 ? name_of(heap_of[marked]) :
        TX("맨 아래 칸", "Bottom drawer"), T->accent, LEFT);
    if (!song.valid)
    {
        row(SLOT_TITLE, 88, 64, 152, TX("노래가 쉬고 있어요", "No song yet"), T->sub, LEFT);
        row(SLOT_ARTIST, 88, 79, 152, "", T->sub, LEFT);
        row(SLOT_TIME, 88, 95, 152, "", T->sub, LEFT);
    }
    else
    {
        fmt_time(a, sizeof(a), song.ms);
        fmt_time(b, sizeof(b), song.len);
        snprintf(time, sizeof(time), song.len ? "%s / %s" : "%s", a, b);
        row(SLOT_TITLE, 88, 64, 152, song.title, T->text, LEFT);
        row(SLOT_ARTIST, 88, 79, 152, song.remote && !*song.artist ? TX("PC에서", "From the PC") : song.artist, T->sub, LEFT);
        row(SLOT_TIME, 88, 95, 152, time, T->text, LEFT);
    }
    if (part(SLOT_LINE, 1) || all) rect(TOP, 17, 114, 222, 1, blend(T->panel, T->line, 200));
}

static void sheet_tips(const char *const lines[3])
{
    // "Key|what it does": the key in a small frame, as on the buttons of a manual.
    for (int i = 0; i < 3; i++)
    {
        const char *t = lines[i] ? lines[i] : "", *bar = strchr(t, '|');
        if (!part(SLOT_TIP + i, hs(31, t))) continue;
        const int y = 120 + i * 21;
        rect(TOP, 12, y, 232, 18, T->panel);
        if (!bar) { label(TOP, 18, y + 2, 222, t, T->text, LEFT); continue; }
        char key[24];
        snprintf(key, sizeof(key), "%.*s", (int)(bar - t), t);
        const int w = utext_width(key) + 10;
        rrect(TOP, 17, y, w, 17, blend(T->line, T->text, 60));
        rrect(TOP, 18, y + 1, w - 2, 15, blend(T->panel, T->accent, 40));
        label(TOP, 17, y + 2, w, key, T->text, CENTER);
        const int x = w + 25 < 74 ? 74 : w + 25;
        label(TOP, x, y + 2, 240 - x, bar + 1, T->text, LEFT);
    }
}

static const char *const box_tips_ko[3] = {"톡|집어 들고 논다", "밀기|서로 부딪혀 달그락", "X|서랍을 툭 친다"};
static const char *const box_tips_en[3] = {"Tap|pick it up", "Push|they knock together", "X|bump the drawer"};

static void page_draw(bool all)
{
    const bool toy = view == VIEW_TOY;
    if (covered()) hide();
    char count[16] = "";
    if (toy)
    {
        int at = 0, n = 0;
        for (int i = 0; i < TOYS; i++) if (there(i)) { n++; if (i <= which) at++; }
        if (toy_phone_2) { n++; if (which > TOY_PHONE || second(which)) at++; }
        snprintf(count, sizeof(count), "%d/%d", at, n);
    }
    heading(TX("장난감 상자", "Toy box"), count);
    title(toy ? name_of(which) : TX("장난감 상자", "Toy box"));
    action(toy ? TX("다음", "Next") : view == VIEW_BOX ? TX("정리", "Tidy") : "");
    inside(toy);
    static bool tipped;
    const toy_t *t = toy ? toy_at(which) : NULL;
    const bool tip = !t || tips || !t->top;
    if (tip != tipped) { tipped = tip; if (!all) { redraw_all(); top_now = true; return; } }
    if (all)
    {
        panel(TOP, 8, 40, 240, 146);
        if (!covered())
        {
            if (view == VIEW_BOX) floor_box();
            else if (toy) floor_paint(sp.toy_floor);
            else floor_draw();
        }
    }
    if (!t || !t->whole || tip)
    {
        sheet_song(all);
        if (tip) sheet_tips(t ? (language_en ? t->tip_en : t->tip_ko) : language_en ? box_tips_en : box_tips_ko);
    }
    if (!tip) t->top(all);
    if (view == VIEW_LIST && !covered())
        for (int i = 0, k = 0; i < TOYS; i++)
            if (there(i)) { btn(i, 6 + 83 * (k % 3), 30 + 38 * (k / 3), 78, 32, false, name_of(i)); k++; }
}

// ---------------------------------------------------------------------------
// START

static char menu_text[4][40];
static const char *menu_items[10];
static int menu_own, menu_count;
static bool menu_phones;                        // after the toy's own lines: the other telephone

static const char *floor_word(void)
{
    static const char *const ko[FLOORS] = {"서랍 천", "고무판", "나무 책상", "노란 장판", "이불"};
    static const char *const en[FLOORS] = {"lining", "cutting mat", "wooden desk", "yellow floor", "quilt"};
    return language_en ? en[sp.toy_floor % FLOORS] : ko[sp.toy_floor % FLOORS];
}

static const char *loud_word(void)
{
    return sp.toy_sound % 3 == 0 ? TX("작게", "low") : sp.toy_sound % 3 == 1 ? TX("보통", "normal") : TX("끔", "off");
}

static const char *wear_word(void)
{
    return sp.toy_wear % 3 == 0 ? TX("적당히", "of its time") : sp.toy_wear % 3 == 1 ? TX("새것", "new") : TX("풍화", "worn");
}

static void sample(void)
{
    if (!loaded) return;
    volume();
    if (view == VIEW_TOY && toy_at(which)->taste) toy_at(which)->taste();
    else if (view == VIEW_BOX) { snd(S_BOX_HARD, .8f, 1, -.3f); snd_in(30, S_BOX_SOFT, .7f, 1, .3f); }
}

static void answer(int i)
{
    const bool toy = view == VIEW_TOY;
    char say[64];
    if (i < 0) return;
    if (toy && i >= 4 && i < 4 + menu_own) { if (toy_at(which)->chosen) toy_at(which)->chosen(i - 4); return; }
    if (toy && menu_phones && i == 4 + menu_own)
    {
        const bool other = !second(which);
        if (phone_ready(other)) take_phone(other); else toast(trouble(PACK_AWAY));
        return;
    }
    switch (i)
    {
    case 0:
        sp.toy_sound = (sp.toy_sound + 1) % 3;
        snprintf(say, sizeof(say), TX("소리: %s", "Sound: %s"), loud_word());
        toast(say);
        sample();
        break;
    case 1:
        sp.toy_wear = (sp.toy_wear + 1) % 3;
        snprintf(say, sizeof(say), TX("소리 상태: %s", "Recording: %s"), wear_word());
        toast(say);
        if (loaded)
        {
            const int wear = wear_set[sp.toy_wear];
            snd_quiet();
            const int why = pack_wear(&pack, toy ? toy_at(which)->id : "box", toy ? toy_at(which)->make : BOX_MAKE, wear);
            if (why == PACK_AWAY)
            {
                sp.toy_wear = (sp.toy_wear + 2) % 3;
                snd_open(&pack.bank, wear_set[sp.toy_wear]);
                toast(TX("PC 연결을 끝내면 바꿀 수 있어요", "Changes after the PC connection"));
                return;
            }
            if (why) { toast(trouble(why)); open_box(); return; }
            snd_open(&pack.bank, wear);
        }
        sample();
        break;
    case 2:
        if (!toy) { box_keys(KEY_Y, 0); return; }
        sp.toy_floor = (sp.toy_floor + 1) % FLOORS;
        snprintf(say, sizeof(say), TX("바닥: %s", "Floor: %s"), floor_word());
        toast(say);
        break;
    case 3: tips = !tips; touched = 0; return;
    default:
        if (toy && toy_at(which)->forget) { toy_at(which)->forget(); kept_dirty = true; }
        return;
    }
    prefs_changed();
}

static void menu(void)
{
    hide();
    const bool toy = view == VIEW_TOY;
    menu_count = menu_own = 0;
    snprintf(menu_text[0], sizeof(menu_text[0]), TX("소리: %s", "Sound: %s"), loud_word());
    snprintf(menu_text[1], sizeof(menu_text[1]), TX("소리 상태: %s", "Recording: %s"), wear_word());
    if (toy) snprintf(menu_text[2], sizeof(menu_text[2]), TX("바닥: %s", "Floor: %s"), floor_word());
    else snprintf(menu_text[2], sizeof(menu_text[2]), "%s", TX("가지런히 놓기", "Tidy up"));
    for (int i = 0; i < 3; i++) menu_items[menu_count++] = menu_text[i];
    if (toy)
    {
        menu_items[menu_count++] = tips ? TX("설명 접기", "Hide the tips") : TX("만지는 법", "How to touch it");
        const char *own[3] = {0};
        menu_own = toy_at(which)->menu ? toy_at(which)->menu(own) : 0;
        if (menu_own > 3) menu_own = 3;
        for (int i = 0; i < menu_own; i++) menu_items[menu_count++] = own[i];
        menu_phones = which == TOY_PHONE && toy_phone_2;
        if (menu_phones) menu_items[menu_count++] = second(which) ? TX("접는 전화기로", "The folding one") : TX("눕는 전화기로", "The lying one");
        if (toy_at(which)->forget) menu_items[menu_count++] = TX("처음대로", "As new");
    }
    ask(toy ? name_of(which) : TX("장난감 상자", "Toy box"), menu_items, menu_count, answer);
}

// ---------------------------------------------------------------------------
// The page

static bool page_open(const char *arg)
{
    kept_load();
    if (!open_)
    {
        gx_open();
        ring_on(true);
        open_ = true;
    }
    wanted = -1;
    pen_was = false;
    swallow = true;
    // Back from another page: the toy is still in the hand.
    if (arg && *arg >= '0' && *arg <= '9' && atoi(arg) < TOYS && there(atoi(arg))) take(atoi(arg));
    else if (view == VIEW_TOY && there(which)) take(which);
    else open_box();
    return true;
}

static bool page_leave(void)
{
    if (view == VIEW_TOY && !going) { put_down(); return false; }
    if (view == VIEW_BOX && loaded) heap_keep();
    return true;
}

static void page_close(void)
{
    go_page = -1;
    put_away();
    kept_save();
    if (open_) { ring_on(false); gx_close(); flow_restore(); }
    open_ = false;
    if (!going) view = VIEW_BOX;
}

static void page_event(int id)
{
    if (id == EV_MENU) menu();
    else if (id == EV_ACTION) { if (view == VIEW_TOY) next_toy(); else box_keys(KEY_Y, 0); }
    else if (view == VIEW_LIST && id >= 0 && id < TOYS && there(id)) take(id);
}

static bool page_input(const pad_t *p)
{
    enum { MINE = KEY_A | KEY_B | KEY_X | KEY_Y | KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT };
    static int b_held;
    pad_touch = p->touch;
    pad_x = p->x;
    pad_y = p->y;
    if (view == VIEW_LIST || !loaded) return false;
    if (p->down & KEY_START) return false;
    const unsigned other = sp.left ? KEY_R : KEY_L;     // the shoulder away from the pen
    if (view == VIEW_TOY)
    {
        const toy_t *t = toy_at(which);
        if (p->down & other) { next_toy(); return true; }
        const bool b_key = t->b_is_key || (t->busy && t->busy());
        const unsigned own = b_key ? MINE : MINE & ~KEY_B, down = p->down & own;
        // One that was pressed for a menu, or for the toy before, is not this toy's.
        mine |= down;
        const unsigned held = p->held & mine, up = p->up & mine;
        if (b_key)
        {
            b_held = held & KEY_B ? b_held + 1 : 0;
            if (b_held == 30) { put_down(); return true; }
        }
        else if (p->down & KEY_B) { put_down(); return true; }
        mine &= ~up;
        if ((down | held | up) && t->keys) t->keys(down, held, up);
    }
    else
    {
        if (p->down & KEY_B) return false;              // out of the drawer
        if (p->down & other) { if (kept.last && there(kept.last - 1)) take(kept.last - 1); return true; }
        if (p->rep & MINE) box_keys(p->down & MINE, p->rep & MINE);
    }
    // Touches of the strip are the shell's, everything below is the toy's.
    return !((p->tap || p->touch || p->lift) && p->y < STRIP && !pen_was);
}

static void picture(void)
{
    const toy_t *t = view == VIEW_TOY ? toy_at(which) : NULL;
    if (t && t->vblank) t->vblank();
    // The last picture stays while the sound needs the time, or while its successor is still waiting.
    if (!gx_ready() || (player_playing() && player_audio_low())) return;
    if (now()->economy && (frames & 1)) return;
    COST(1, if (t) { if (t->frame) t->frame(); t->draw(); } else box_draw());
#ifdef TOY_TIMES
    gx_count = true;
#endif
    gx_end();
#ifdef TOY_TIMES
    if (gx_polys > most_polys) most_polys = gx_polys;
    if (gx_verts > most_verts) most_verts = gx_verts;
#endif
    if (show_in && !--show_in) gx_show(true);
}

static bool page_tick(void)
{
    static bool slept;
    static uint32_t told;
    frames++;
    if (!loaded) return top_now ? (top_now = false, true) : false;
    if (dark())
    {
        if (!slept)
        {
            slept = true;
            let_go();
            go_page = -1;                       // letting go of a note asks for its page
            snd_quiet();
            if (view == VIEW_TOY && toy_at(which)->dark) toy_at(which)->dark();
        }
        drain(true);
        return false;
    }
    slept = false;
    listen();
    volume();
    if (wanted >= 0 && --wanted_in <= 0)
    {
        const int i = wanted;
        wanted = -1;
        take(i);
        return true;
    }
    // Without a word from the ring the buttons' own message has to do.
    if (++silent > 3) for (int i = 0; i < 4; i++) step(pad_down(), pad_x, pad_y);
    if (go_page >= 0)
    {
        const int page = go_page;
        go_page = -1;
        going = true;
        const bool gone = go(page, go_has ? go_arg : NULL);
        going = false;
        if (gone) return true;
    }
    picture();
    if (covered()) hide();                      // the toy asked something
    if (pen_was) touched++;
    if (view == VIEW_TOY && tips && toy_at(which)->top && touched > 300) { tips = false; top_now = true; }
    // Pictures of the next song are looked up while nobody holds the toy.
    static int calm;
    calm = pen_was ? 0 : calm + 1;
    if (calm > 45) media_update(now(), view == VIEW_BOX && still < 20);
    const uint32_t t = song.ms / 1000 + song.id;
    if (t != told || top_now) { told = t; top_now = false; return true; }
    return false;
}

const page_t page_toys = {.ko = "장난감", .en = "Toys", .action_ko = "정리", .action_en = "Tidy", .open = page_open, .leave = page_leave,
                          .close = page_close, .draw = page_draw, .event = page_event, .input = page_input, .tick = page_tick,
                          .quick = page_quick};
