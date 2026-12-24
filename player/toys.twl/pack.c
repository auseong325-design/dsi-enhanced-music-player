// The file of a toy: lists, pictures, palettes, sounds. It lies inside the
// player's own .nds (assets/toys, put there by ndstool), or as a copy in
// _dsimusic/toys on the card for launchers that do not say where the player
// was started from. Every byte is checked before the 3D circuit sees it.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <strings.h>
#include <unistd.h>
#include "toy.h"
#include "../arm9/source/storage.h"

const char *pack_rom;
pack_t pack;

enum { SLICE = 32768, LARGEST = 1 << 20 };

typedef struct { int fd; uint32_t base, size; } file_t;

static uint8_t sector[512] __attribute__((aligned(32)));
static int sector_of = -1;              // the open file it is from
static uint32_t sector_at;

static int start(const char *path)
{
    sector_of = -1;
    return open(path, O_RDONLY);
}

static bool take(int fd, uint32_t at, void *out, uint32_t n)
{
    if (lseek(fd, at, SEEK_SET) != (off_t)at) return false;
    uint8_t *o = out;
    while (n)
    {
        const uint32_t k = n < SLICE ? n : SLICE;
        if (read(fd, o, k) != (ssize_t)k) return false;
        o += k;
        n -= k;
        pump();
    }
    return true;
}

// The card's driver gets whole, aligned sectors; the few odd bytes of the
// tables come through here.
static bool peek(int fd, uint32_t at, uint8_t *out, uint32_t n)
{
    while (n)
    {
        const uint32_t sec = at & ~511u, in = at & 511, k = 512 - in < n ? 512 - in : n;
        if (fd != sector_of || sec != sector_at)
        {
            sector_of = -1;
            if (lseek(fd, sec, SEEK_SET) != (off_t)sec || read(fd, sector, 512) < (ssize_t)(in + k)) return false;
            sector_of = fd;
            sector_at = sec;
        }
        memcpy(out, sector + in, k);
        out += k;
        at += k;
        n -= k;
    }
    return true;
}

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// One name in a folder of the file table of a .nds. Returns its number, -1 = none.
static int rom_find(int fd, uint32_t names, uint32_t size, unsigned folder, const char *want, bool dir)
{
    uint8_t e[8], name[128];
    if (folder * 8 + 8 > size || !peek(fd, names + folder * 8, e, 8)) return -1;
    uint32_t at = le32(e);
    unsigned id = e[4] | e[5] << 8;
    for (int i = 0; i < 512; i++)
    {
        uint8_t n;
        if (at >= size || !peek(fd, names + at, &n, 1) || !n) return -1;
        const unsigned len = n & 127, more = n & 128 ? 2 : 0;
        if (at + 1 + len + more > size || !peek(fd, names + at + 1, name, len + more)) return -1;
        if (!!more == dir && strlen(want) == len && !strncasecmp((char *)name, want, len))
            return dir ? (name[len] | name[len + 1] << 8) & 0xFFF : (int)id;
        if (!more) id++;
        at += 1 + len + more;
    }
    return -1;
}

static bool in_rom(file_t *f, const char *path, const char *id)
{
    uint8_t h[16];
    char name[24];
    const int fd = start(path);
    if (fd < 0) return false;
    snprintf(name, sizeof(name), "%s.toy", id);
    const off_t end = lseek(fd, 0, SEEK_END);
    if (end > 0x8000 && peek(fd, 0x40, h, 16))
    {
        const uint32_t names = le32(h), size = le32(h + 4), fat = le32(h + 8), fat_size = le32(h + 12);
        if (names < (uint32_t)end && size < 1 << 20 && names + size <= (uint32_t)end && fat < (uint32_t)end && fat_size <= (uint32_t)end - fat)
        {
            const int dir = rom_find(fd, names, size, 0, "toys", true), at = dir < 0 ? -1 : rom_find(fd, names, size, dir, name, false);
            if (at >= 0 && (uint32_t)at * 8 + 8 <= fat_size && peek(fd, fat + at * 8, h, 8))
            {
                const uint32_t a = le32(h), b = le32(h + 4);
                if (a < b && b <= (uint32_t)end && !(a & 3)) { *f = (file_t){fd, a, b - a}; return true; }
            }
        }
    }
    close(fd);
    return false;
}

// Without a word from the launcher: the player itself, by its name where the
// guides put it, or by any name in the card's root or its folder "roms".
static const char *look_around(const char *id)
{
    static char path[300];
    static bool looked;
    static const char *const places[] = {"roms", ""};
    if (looked) return NULL;
    looked = true;
    file_t f;
    for (int i = 0; i < 2; i++)
    {
        snprintf(path, sizeof(path), "%s%s%sdsi_music.nds", card(), places[i], *places[i] ? "/" : "");
        if (in_rom(&f, path, id)) { close(f.fd); return path; }
    }
    int opened = 0;                     // each one takes a few sectors
    for (int i = 2; i--; )
    {
        snprintf(path, sizeof(path), "%s%s", card(), places[i]);
        DIR *d = opendir(path);
        if (!d) continue;
        struct dirent *e;
        bool found = false;
        for (int n = 0; n < 400 && opened < 64 && !found && (e = readdir(d)); n++)
        {
            const char *dot = strrchr(e->d_name, '.');
            if (!(n & 7)) pump();
            if (!dot || (strcasecmp(dot, ".nds") && strcasecmp(dot, ".dsi") && strcasecmp(dot, ".srl"))) continue;
            if ((size_t)snprintf(path, sizeof(path), "%s%s%s%s", card(), places[i], *places[i] ? "/" : "", e->d_name) >= sizeof(path)) continue;
            opened++;
            if (in_rom(&f, path, id)) { close(f.fd); found = true; }
            pump();
        }
        closedir(d);
        if (found) return path;
    }
    return NULL;
}

static bool head_right(const file_t *f, pack_head_t *h, uint32_t make, int *why)
{
    *why = PACK_DAMAGED;
    if (f->size < sizeof(*h) || !peek(f->fd, f->base, (uint8_t *)h, sizeof(*h))) return false;
    if (memcmp(h->magic, "TOY1", 4) || h->count != PACK_SECTIONS || h->size != f->size) return false;
    if (h->make != make) { *why = PACK_FOREIGN; return false; }
    for (int i = 0; i < PACK_SECTIONS; i++)
    {
        const pack_section_t *s = &h->section[i];
        if ((s->at & 31) || s->at < sizeof(*h) || s->at > f->size || s->size > LARGEST || s->size > f->size - s->at) return false;
    }
    if (h->section[PACK_TEX].size > 131072 || h->section[PACK_PAL].size > 65536) return false;
    return true;
}

static int find(file_t *f, pack_head_t *h, const char *id, uint32_t make)
{
    static char path[96];
    int why, worst = PACK_MISSING;
    for (int i = 0; i < 3; i++)
    {
        if (i == 1)
        {
            snprintf(path, sizeof(path), "%s_dsimusic/toys/%s.toy", card(), id);
            f->fd = start(path);
            if (f->fd < 0) continue;
            const off_t end = lseek(f->fd, 0, SEEK_END);
            f->base = 0;
            f->size = end > 0 ? (uint32_t)end : 0;
        }
        else
        {
            if (i == 2) { const char *p = look_around(id); if (!p) continue; pack_rom = p; }
            if (!pack_rom || !strchr(pack_rom, ':') || !in_rom(f, pack_rom, id)) continue;
        }
        if (head_right(f, h, make, &why)) return PACK_OK;
        close(f->fd);
        worst = why;
    }
    return worst;
}

static bool section(const file_t *f, const pack_head_t *h, int i, uint8_t *out)
{
    const pack_section_t *s = &h->section[i];
    if (!s->size) return true;
    if (!take(f->fd, f->base + s->at, out, s->size)) return false;
    // In pieces: the sum over 100 KB takes some milliseconds.
    uint32_t crc = 0;
    for (uint32_t at = 0; at < s->size; at += SLICE)
    {
        crc = store_crc(crc, out + at, s->size - at < SLICE ? s->size - at : SLICE);
        pump();
    }
    return crc == s->crc;
}

static bool bank_right(const pack_head_t *h, const pack_t *p)
{
    const uint32_t clips = h->section[PACK_CLIP].size / sizeof(clip_t), groups = h->section[PACK_GROUP].size / sizeof(group_t);
    if (clips % 3) return false;
    for (uint32_t i = 0; i < clips; i++)
    {
        const clip_t *k = &p->bank.clip[i];
        const uint32_t room = h->section[PACK_SOUND + i / (clips / 3)].size;
        if ((k->at & 3) || k->size < 8 || (k->size & 3) || k->at > room || k->size > room - k->at || k->timer < 64) return false;
    }
    for (uint32_t i = 0; i < groups; i++)
        if (!p->bank.group[i].count || p->bank.group[i].first + p->bank.group[i].count > clips / 3) return false;
    return true;
}

// ---------------------------------------------------------------------------
// Carried: what pack_load() reads of a file, kept in memory for the time in
// which nobody may touch the cartridge (the PC's sound comes through it)

typedef struct { const char *id; int wear; uint32_t total; pack_head_t h; uint8_t *part; } carried_t;
static carried_t *carried;
static int carried_n;

static const carried_t *carry_of(const char *id, uint32_t make)
{
    for (int i = 0; i < carried_n; i++) if (!strcmp(carried[i].id, id) && carried[i].h.make == make) return &carried[i];
    return NULL;
}

// Everything but the sounds, each part at a multiple of 32.
static uint32_t places(const pack_head_t *h, uint32_t at[PACK_SECTIONS])
{
    uint32_t total = 0;
    for (int i = 0; i < PACK_SOUND; i++) { at[i] = total; total += (h->section[i].size + 31) & ~31u; }
    return total;
}

static int read_all(const file_t *f, const pack_head_t *h, const uint32_t at[PACK_SECTIONS], uint32_t total, int wear, uint8_t *b)
{
    for (int i = 0; i < PACK_SOUND; i++) if (!section(f, h, i, b + at[i])) return PACK_DAMAGED;
    return section(f, h, PACK_SOUND + wear, b + total) ? PACK_OK : PACK_DAMAGED;
}

static void copy_all(uint8_t *out, const uint8_t *in, uint32_t n)
{
    for (uint32_t at = 0; at < n; at += SLICE) { memcpy(out + at, in + at, n - at < SLICE ? n - at : SLICE); pump(); }
}

bool pack_ready(const char *id, uint32_t make) { return !carried || carry_of(id, make); }

int pack_carry(const char *id, uint32_t make, int wear)
{
    enum { MOST = 16, SPARE = 1 << 20 };        // what stays free for the toy in the hand and the connection
    if (carry_of(id, make)) return PACK_OK;
    if (!carried && !(carried = calloc(MOST, sizeof(*carried)))) return PACK_NO_MEMORY;
    if (carried_n == MOST) return PACK_NO_MEMORY;
    file_t f;
    carried_t *c = &carried[carried_n];
    const int found = find(&f, &c->h, id, make);
    if (found) return found;
    uint32_t at[PACK_SECTIONS];
    c->id = id;
    c->wear = wear < 0 || wear > 2 ? 1 : wear;
    c->total = places(&c->h, at);
    void *spare = malloc(SPARE);
    c->part = spare ? big_alloc(c->total + c->h.section[PACK_SOUND + c->wear].size + 32) : NULL;
    free(spare);
    const int result = c->part ? read_all(&f, &c->h, at, c->total, c->wear, c->part) : PACK_NO_MEMORY;
    close(f.fd);
    if (result) { free(c->part); c->part = NULL; }
    else carried_n++;
    return result;
}

void pack_put_back(void)
{
    for (int i = 0; i < carried_n; i++) free(carried[i].part);
    free(carried);
    carried = NULL;
    carried_n = 0;
}

int pack_load(pack_t *p, const char *id, uint32_t make, int wear)
{
    file_t f = {.fd = -1};
    static pack_head_t h;
    *p = (pack_t){0};
    const carried_t *c = carry_of(id, make);
    if (c) h = c->h;
    else if (carried) return PACK_AWAY;
    else
    {
        const int found = find(&f, &h, id, make);
        if (found) return found;
    }
    uint32_t at[PACK_SECTIONS], room = 0;
    const uint32_t total = places(&h, at);
    for (int i = 0; i < 3; i++) if (h.section[PACK_SOUND + i].size > room) room = h.section[PACK_SOUND + i].size;
    room = (room + 31) & ~31u;
    if (wear < 0 || wear > 2) wear = 1;
    int result = PACK_NO_MEMORY;
    uint8_t *b = total + room <= LARGEST ? big_alloc(total + room + 32) : NULL;
    if (b)
    {
        if (c) { copy_all(b, c->part, total + h.section[PACK_SOUND + c->wear].size); result = PACK_OK; }
        else result = read_all(&f, &h, at, total, wear, b);
        p->block = b;
        p->list = (const uint32_t *)(b + at[PACK_LIST]);
        p->tex = b + at[PACK_TEX]; p->tex_size = h.section[PACK_TEX].size;
        p->pal = b + at[PACK_PAL]; p->pal_size = h.section[PACK_PAL].size;
        p->data = b + at[PACK_DATA]; p->data_size = h.section[PACK_DATA].size;
        p->sound = b + total;
        p->sound_room = room;
        p->bank = (bank_t){(const clip_t *)(b + at[PACK_CLIP]), (const group_t *)(b + at[PACK_GROUP]), p->sound,
                           (int)(h.section[PACK_CLIP].size / sizeof(clip_t) / 3), (int)(h.section[PACK_GROUP].size / sizeof(group_t))};
        if (!result && !bank_right(&h, p)) result = PACK_DAMAGED;
        if (result) pack_free(p);
        else { DC_FlushRange(p->sound, room); DC_FlushRange(b, total); }
    }
    if (f.fd >= 0) close(f.fd);
    return result;
}

int pack_wear(pack_t *p, const char *id, uint32_t make, int wear)
{
    file_t f;
    static pack_head_t h;
    if (!p->block || wear < 0 || wear > 2) return PACK_MISSING;
    const carried_t *c = carry_of(id, make);
    if (c && c->wear == wear) { copy_all(p->sound, c->part + c->total, c->h.section[PACK_SOUND + wear].size); DC_FlushRange(p->sound, p->sound_room); return PACK_OK; }
    if (carried) return PACK_AWAY;
    const int found = find(&f, &h, id, make);
    if (found) return found;
    int result = PACK_DAMAGED;
    if (h.section[PACK_SOUND + wear].size <= p->sound_room && section(&f, &h, PACK_SOUND + wear, p->sound)) result = PACK_OK;
    DC_FlushRange(p->sound, p->sound_room);
    close(f.fd);
    return result;
}

void pack_free(pack_t *p)
{
    free(p->block);
    *p = (pack_t){0};
}
