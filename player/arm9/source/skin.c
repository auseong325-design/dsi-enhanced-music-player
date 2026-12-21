#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "skin.h"
#include "storage.h"

// Installed packs the chooser lists (pages of nine): the standard set and
// packs the user adds. tools/themes.txt, scripts/workspace.py and
// scripts/deploy_sd.ps1 hold the standard set to this limit.
#define MAX_SKINS 32
#define MAX_IMAGES 1024
#define HASH_SLOTS 2048        // Open addressing over the image names (power of 2)
#define CHUNK (32 * 1024)

typedef struct {
    char id[32];
    char name[32];
    char short_name[16];
    skin_preview_t preview;
} skin_entry_t;

static char base[64];
static skin_entry_t skins[MAX_SKINS];
static int nskins;

static uint8_t *pak;                // Whole theme.pak (32-byte aligned)
static int current = -1;
// Keep names in the pack. Only allocate descriptors for entries actually
// present. The old pack and its index remain valid until validation succeeds.
typedef struct {
    uint16_t slot[HASH_SLOTS]; // Image index + 1, 0 = empty
    skin_img_t images[];
} skin_index_t;
static skin_index_t *active;
static skin_colors_t colors;

// The storage driver must only see 32-byte-aligned buffers (see
// engine/decoder.c), so even the small .ini goes through one.
static char ini_buf[1024] __attribute__((aligned(32)));

static uint16_t hex_color(const char *v)
{
    unsigned long c = strtoul(v, NULL, 16);
    int r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, b = c & 0xFF;
    return 0x8000 | ((b >> 3) << 10) | ((g >> 3) << 5) | (r >> 3);
}

// Reads theme.ini of folder id. name: display name; col (optional): colours.
static char ini_short[16];

static bool read_ini(const char *id, char *name, size_t name_len, skin_colors_t *col)
{
    char path[128];
    snprintf(path, sizeof(path), "%s%s/theme.ini", base, id);
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return false;
    int n = read(fd, ini_buf, sizeof(ini_buf));
    close(fd);
    if (n <= 0 || n >= (int)sizeof(ini_buf) || memchr(ini_buf, 0, n))
        return false;
    ini_buf[n] = '\0';
    snprintf(name, name_len, "%s", id);
    ini_short[0] = '\0';

    char *save;
    for (char *line = strtok_r(ini_buf, "\n", &save); line; line = strtok_r(NULL, "\n", &save))
    {
        char *eq = strchr(line, '=');
        if (eq == NULL)
            continue;
        *eq = '\0';
        char *v = eq + 1;
        size_t vl = strlen(v);
        if (vl && v[vl - 1] == '\r')
            v[--vl] = '\0';
        if (!strcmp(line, "name"))
        {
            snprintf(name, name_len, "%s", v);
            continue;
        }
        if (!strcmp(line, "short"))
        {
            snprintf(ini_short, sizeof(ini_short), "%s", v);
            continue;
        }
        // Reject incompatible desktop packages during both discovery and load.
        if (!strcmp(line, "layout"))
        {
            if (strcmp(v, "dsi") != 0)
                return false;
            continue;
        }
        if (col == NULL)
            continue;
        if (!strcmp(line, "cover_shade") || !strcmp(line, "cover_gloss"))
        {
            char *tail;
            long value = strtol(v, &tail, 10);
            if (tail == v || *tail || value < 0 || value > 31) return false;
            if (!strcmp(line, "cover_shade")) col->cover_shade = value;
            else col->cover_gloss = value;
            continue;
        }
        uint16_t c = vl == 6 && strspn(v, "0123456789abcdefABCDEF") == 6 ? hex_color(v) : 0;
        if (!strcmp(line, "bg")) col->bg = c;
        else if (!strcmp(line, "panel")) col->panel = c;
        else if (!strcmp(line, "button")) col->button = c;
        else if (!strcmp(line, "text")) col->text = c;
        else if (!strcmp(line, "sub")) col->sub = c;
        else if (!strcmp(line, "hilite")) col->hilite = c;
        else if (!strcmp(line, "bar_text")) col->bar_text = c;
        else if (!strcmp(line, "btn_text")) col->btn_text = c;
        else if (!strcmp(line, "btn_on_text")) col->btn_on_text = c;
        else if (!strcmp(line, "tab_text")) col->tab_text = c;
        else if (!strcmp(line, "tab_on_text")) col->tab_on_text = c;
        else if (!strcmp(line, "sel_text")) col->sel_text = c;
        else if (!strcmp(line, "line")) col->line = c;
        else if (!strcmp(line, "scroll")) col->scroll = c;
        else if (!strcmp(line, "shadow")) col->shadow = c;
        else if (!strcmp(line, "lock_text")) col->lock_text = c;
        else if (!strcmp(line, "scope_bg")) col->scope_bg = c;
        else if (!strcmp(line, "scope_bar")) col->scope_bar = c;
        else if (!strcmp(line, "scope_peak")) col->scope_peak = c;
        else if (!strcmp(line, "cover_frame")) col->cover_frame = c;
    }
    return !col || (col->text && col->sub && col->hilite && col->btn_text && col->btn_on_text &&
                    col->tab_text && col->tab_on_text && col->sel_text && col->bar_text &&
                    col->line && col->scroll && col->lock_text);
}

int skin_scan(const char *root)
{
    snprintf(base, sizeof(base), "%s_dsimusic/themes/", root);
    nskins = 0;
    DIR *d = opendir(base);
    if (d == NULL)
        return 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL)
    {
        if (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof(skins[0].id))
            continue;
        // More packs than the list holds: keep the first by folder name,
        // not whichever the directory happens to return first.
        int at = nskins;
        if (nskins == MAX_SKINS)
        {
            at = 0;
            for (int i = 1; i < nskins; i++)
                if (strcmp(skins[i].id, skins[at].id) > 0)
                    at = i;
            if (strcmp(e->d_name, skins[at].id) >= 0)
                continue;
        }
        char path[128];
        struct stat st;
        snprintf(path, sizeof(path), "%s%.31s/theme.pak", base, e->d_name);
        if (stat(path, &st) != 0)
            continue;
        skin_entry_t entry;
        skin_entry_t *s = &entry;
        memcpy(s->id, e->d_name, strlen(e->d_name) + 1);
        skin_colors_t col = {0};
        if (read_ini(s->id, s->name, sizeof(s->name), &col))
        {
            s->preview = (skin_preview_t){ col.panel ? col.panel : col.bg, col.text, col.hilite };
            snprintf(s->short_name, sizeof(s->short_name), "%.15s", ini_short[0] ? ini_short : s->name);
            skins[at] = entry;
            if (at == nskins)
                nskins++;
        }
    }
    closedir(d);
    // Stable order: by folder name.
    for (int i = 1; i < nskins; i++)
        for (int j = i; j > 0 && strcmp(skins[j - 1].id, skins[j].id) > 0; j--)
        {
            skin_entry_t t = skins[j];
            skins[j] = skins[j - 1];
            skins[j - 1] = t;
        }
    return nskins;
}

int skin_count(void)
{
    return nskins;
}

const char *skin_id(int i)
{
    return i >= 0 && i < nskins ? skins[i].id : "";
}

const char *skin_name(int i)
{
    return i >= 0 && i < nskins ? skins[i].name : "";
}

const char *skin_short_name(int i)
{
    return i >= 0 && i < nskins ? skins[i].short_name : "";
}

const char *skin_selected(const char *root)
{
    static char id[32];
    char path[96];
    snprintf(path, sizeof(path), "%s_dsimusic/theme.txt", root);
    id[0] = '\0';
    int fd = open(path, O_RDONLY);
    if (fd >= 0)
    {
        int n = read(fd, ini_buf, sizeof(ini_buf));
        close(fd);
        ini_buf[n > 0 && n < (int)sizeof(ini_buf) ? n : 0] = '\0';
        char *save;
        for (char *line = strtok_r(ini_buf, "\n", &save); line; line = strtok_r(NULL, "\n", &save))
        {
            while (*line == ' ' || *line == '\t')
                line++;
            size_t l = strlen(line);
            while (l && (line[l - 1] == '\r' || line[l - 1] == ' '))
                line[--l] = '\0';
            if (l && line[0] != '#')
            {
                snprintf(id, sizeof(id), "%s", line);
                break;
            }
        }
        return id;
    }
    // First run: write the file with the installed themes as comments.
    const char *def = skin_find("crystal") >= 0 ? "crystal" : nskins > 0 ? skins[0].id : "";
    int n = snprintf(ini_buf, sizeof(ini_buf),
                     "# DSi Hi-Fi Player theme. Put the name of an installed theme on the\n"
                     "# first line that is not a comment, then restart the player.\n"
                     "# Installed:");
    for (int i = 0; i < nskins && n < (int)sizeof(ini_buf) - 40; i++)
        n += snprintf(ini_buf + n, sizeof(ini_buf) - n, " %s", skins[i].id);
    n += snprintf(ini_buf + n, sizeof(ini_buf) - n, "\n%s\n", def);
    snprintf(path, sizeof(path), "%s_dsimusic", root);
    mkdir(path, 0777);
    snprintf(path, sizeof(path), "%s_dsimusic/theme.txt", root);
    (void)store_create(path, ini_buf, n);
    snprintf(id, sizeof(id), "%s", def);
    return id;
}

int skin_find(const char *id)
{
    for (int i = 0; i < nskins; i++)
        if (!strcmp(skins[i].id, id))
            return i;
    return -1;
}

static uint32_t rd32(const uint8_t *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t rd16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

const skin_preview_t *skin_preview(int i)
{
    return i >= 0 && i < nskins ? &skins[i].preview : NULL;
}

// Borrow the single thumbnail's aligned storage for the first 2 KiB of
// directory entries. Large custom packs can omit this optional preview.
static uint16_t tile[32 * 32] __attribute__((aligned(32)));

static bool read_thumbnail(int fd, void (*pump)(void))
{
    const uint8_t *dir = (const uint8_t *)tile;
    if (read(fd, tile, sizeof(tile)) != sizeof(tile) || memcmp(dir, "DPAK", 4)) return false;
    uint32_t count = rd32(dir + 4);
    if (!count || count > MAX_IMAGES) return false;
    uint32_t offset = 0;
    for (uint32_t i = 0; i < count && i < (sizeof(tile)-8)/40; i++)
    {
        const uint8_t *e = dir + 8 + 40*i;
        if (memcmp(e, "cover_note", sizeof("cover_note"))) continue;
        if (rd16(e + 28) != 64 || rd16(e + 30) != 64 || e[32] > 1) return false;
        offset = rd32(e + 36);
        break;
    }
    if ((offset & 1) || offset < 8 + 40 * count || offset > 8 * 1024 * 1024 - 8192) return false;
    // The BGR555 payload need not start at a sector boundary. Use a sliding
    // pair of sectors so every storage request and its destination are aligned.
    unsigned skip = offset % 512;
    off_t base_offset = offset - skip;
    if (lseek(fd, base_offset, SEEK_SET) != base_offset) return false;
    if (skip && read(fd, ini_buf, 512) != 512) return false;
    uint16_t *dst = tile;
    for (unsigned block = 0; block < 16; block++)
    {
        if (pump && !(block & 3)) pump();
        ssize_t n = read(fd, ini_buf + (skip ? 512 : 0), 512);
        if (n < (ssize_t)(skip ? skip : 512) || (block != 15 && n != 512)) return false;
        for (unsigned row = 0; row < 4; row += 2)
            for (unsigned x = 0; x < 64; x += 2)
            {
                const uint8_t *p = (const uint8_t *)ini_buf + skip + row * 128 + x * 2;
                // Accumulate red and blue in parallel, green separately.
                uint32_t rb = 0, g = 0;
                for (int j = 0; j < 4; j++)
                {
                    uint16_t v = rd16(p + (j >> 1) * 128 + (j & 1) * 2);
                    rb += v & 0x7c1f;
                    g += v & 0x03e0;
                }
                *dst++ = 0x8000 | (((rb + 0x0802) >> 2) & 0x7c1f) | (((g + 64) >> 2) & 0x03e0);
            }
        if (skip && block != 15) memcpy(ini_buf, ini_buf + 512, 512);
    }
    return true;
}

const uint16_t *skin_thumbnail(int i, void (*pump)(void))
{
    if (!skin_preview(i)) return NULL;
    char path[128];
    snprintf(path, sizeof(path), "%s%s/theme.pak", base, skins[i].id);
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    bool ok = read_thumbnail(fd, pump);
    close(fd);
    return ok ? tile : NULL;
}

// Checks and indexes a pak held in 'data'.
static uint32_t name_hash(const char *s)
{
    uint32_t h = 2166136261u;
    while (*s)
        h = (h ^ (uint8_t)*s++) * 16777619u;
    return h;
}

static const char *entry(const uint8_t *data, uint32_t i)
{
    return (const char *)data + 8 + 40 * i;
}

static skin_index_t *parse(const uint8_t *data, uint32_t size)
{
    if (size < 8 || memcmp(data, "DPAK", 4)) return NULL;
    uint32_t count = rd32(data + 4);
    if (!count || count > MAX_IMAGES || 8 + count * 40 > size) return NULL;
    skin_index_t *idx = calloc(1, sizeof(*idx) + count * sizeof(skin_img_t));
    if (!idx) return NULL;
    for (uint32_t i = 0; i < count; i++)
    {
        const char *name = entry(data, i);
        const uint8_t *e = (const uint8_t *)name;
        if (!*name || !memchr(name, 0, 24)) goto invalid;
        uint32_t k = name_hash(name) & (HASH_SLOTS - 1);
        while (idx->slot[k])
        {
            if (!strcmp(entry(data, idx->slot[k] - 1), name)) goto invalid;
            k = (k + 1) & (HASH_SLOTS - 1);
        }
        idx->slot[k] = i + 1;
        skin_img_t *im = &idx->images[i];
        im->x = rd16(e + 24);
        im->y = rd16(e + 26);
        im->w = rd16(e + 28);
        im->h = rd16(e + 30);
        uint32_t off = rd32(e + 36);
        if (im->x >= 256 || im->y >= 192 || !im->w || !im->h ||
            im->w > 256 || im->h > 192 || e[32] > 1 ||
            off & 1 || off < 8 + count * 40 || off > size) goto invalid;
        uint32_t n = im->w * im->h;
        if (n > (size - off) / (2 + e[32])) goto invalid;
        if ((!strncmp(name, "top_", 4) || !strncmp(name, "bot_", 4)) &&
            (im->w != 256 || im->h != 192)) goto invalid;
        if ((!strcmp(name, "cover_note") || !strcmp(name, "cover_folder")) &&
            (im->w != 64 || im->h != 64)) goto invalid;
        if ((!strcmp(name, "art_note") || !strcmp(name, "art_folder")) &&
            (im->w != 96 || im->h != 96)) goto invalid;
        im->px = (const uint16_t *)(data + off);
        im->alpha = e[32] ? data + off + n * 2 : NULL;
    }
    return idx;
invalid:
    free(idx);
    return NULL;
}

// A theme can override the built-in fonts. Check every range before the
// renderer retains any pointers into a user-supplied file.
static bool valid_font(const uint8_t *p, uint32_t size)
{
    if (!p || size < 24) return false;
    bool aa = !memcmp(p, "UFA2", 4);
    if (aa ? size < 28 : memcmp(p, "UF12", 4) != 0) return false;
    uint32_t n = rd32(p + 4), rows = rd32(p + 8);
    uint32_t cp = rd32(p + 12), adv = rd32(p + 16), bmp = rd32(p + 20);
    if (!n || n > 65536 || !rows || rows > 40 || cp < (aa ? 28u : 24u) ||
        cp > adv || adv > bmp || bmp > size || n > (adv - cp) / 2 || n > bmp - adv ||
        n > (size - bmp) / (rows * (aa ? 4 : 2))) return false;
    if (aa && ((int32_t)rd32(p + 24) < -40 || (int32_t)rd32(p + 24) > 40)) return false;
    for (uint32_t i = 0; i < n; i++)
        if (p[adv + i] > 16 || !p[adv + i] ||
            (i && rd16(p + cp + 2*i) <= rd16(p + cp + 2*i - 2))) return false;
    return true;
}

void *skin_read_file(const char *path, uint32_t max, uint32_t *size_out, void (*pump)(void))
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return NULL;
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size < 4 || st.st_size > max)
    {
        close(fd);
        return NULL;
    }
    uint32_t size = st.st_size;
    if (size > UINT32_MAX - 31) { close(fd); return NULL; }
    uint8_t *data = aligned_alloc(32, (size + 31) & ~31u);
    if (data == NULL)
    {
        close(fd);
        return NULL;
    }
    // Chunked reads (sector-aligned offsets, aligned destinations) with the
    // audio refilled in between.
    uint32_t got = 0;
    while (got < size)
    {
        uint32_t take = size - got < CHUNK ? size - got : CHUNK;
        long n = read(fd, data + got, take);
        if (n != (long)take)
            break;
        got += n;
        if (pump)
            pump();
    }
    close(fd);
    if (got != size)
    {
        free(data);
        return NULL;
    }
    if (size_out)
        *size_out = size;
    return data;
}

void skin_path(const char *file, char *out, size_t len)
{
    snprintf(out, len, "%s%s/%s", base, current >= 0 ? skins[current].id : "", file);
}

static uint8_t *fonts[2];

bool skin_load(int i, void (*pump)(void))
{
    if (i < 0 || i >= nskins)
        return false;
    if (i == current)
        return true;
    char path[128];
    snprintf(path, sizeof(path), "%s%s/theme.pak", base, skins[i].id);
    uint32_t size = 0;
    uint8_t *data = skin_read_file(path, 8 * 1024 * 1024, &size, pump);
    if (data == NULL)
        return false;
    skin_colors_t col = { .cover_shade = 24, .cover_gloss = 3 };
    char name[32];
    skin_index_t *idx = read_ini(skins[i].id, name, sizeof(name), &col) ? parse(data, size) : NULL;
    if (!idx)
    {
        free(data);
        return false;
    }
    free(active);
    active = idx;
    free(pak);
    pak = data;
    current = i;
    colors = col;
    // Optional anti-aliased fonts (tools/gen_aa_font.py). The UI switches to
    // them right after this returns, before anything draws.
    static const char *font_files[2] = { "font12.bin", "font16.bin" };
    for (int f = 0; f < 2; f++)
    {
        free(fonts[f]);
        skin_path(font_files[f], path, sizeof(path));
        fonts[f] = skin_read_file(path, 3 * 1024 * 1024, &size, pump);
        if (!valid_font(fonts[f], size))
        {
            free(fonts[f]);
            fonts[f] = NULL;
        }
    }
    return true;
}

const uint8_t *skin_font(int font)
{
    return current >= 0 && font >= 0 && font < 2 ? fonts[font] : NULL;
}

bool skin_active(void)
{
    return current >= 0;
}

int skin_current(void)
{
    return current;
}

const skin_img_t *skin_get(const char *name)
{
    if (current < 0)
        return NULL;
    for (uint32_t k = name_hash(name) & (HASH_SLOTS - 1); active->slot[k]; k = (k + 1) & (HASH_SLOTS - 1))
        if (!strcmp(entry(pak, active->slot[k] - 1), name))
            return &active->images[active->slot[k] - 1];
    return NULL;
}

const skin_colors_t *skin_colors(void)
{
    return &colors;
}
