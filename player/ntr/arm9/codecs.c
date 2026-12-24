// The DS has 4 MiB for everything. Decoders other than MP3, FLAC and PCM live in
// files (tools/make_codec.py): in the ROM's own file system, or, for launchers
// that do not tell the program where its ROM is, in _dsmusic/codecs on the card.
#include "codecs.h"
#include <nds.h>
#include <filesystem.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "formats.h"
#include "library.h"

typedef struct {
    uint32_t magic, build, bytes, bss, relocations, crc, spare[2];
} head_t;

enum { KINDS = 4 };
typedef struct {
    const char *name;
    uint8_t *image;
    unsigned size;
    unsigned users;                         // Open songs
    const decoder_ops_t *const *table;      // Starts the image: its decoders
    const decoder_ops_t *real[KINDS];       // Those in use, also ones the codec chose itself
    decoder_ops_t ops[KINDS];               // The same, with our close
} codec_t;

enum { CODEC_MPA, CODEC_OGG, CODEC_OPUS, CODEC_APE, CODEC_MP4, CODEC_TTA, CODEC_WV, CODEC_WMA, CODEC_MIDI, CODEC_NDS, CODEC_XMP, CODEC_CHIP, CODEC_GSF, CODEC_SID, CODECS };
static codec_t codecs[CODECS] = {
    {.name = "mpa"}, {.name = "ogg"}, {.name = "opus"}, {.name = "ape"}, {.name = "mp4"}, {.name = "tta"}, {.name = "wv"},
    {.name = "wma"}, {.name = "midi"}, {.name = "nds"}, {.name = "xmp"}, {.name = "chip"}, {.name = "gsf"}, {.name = "sid"}
};

extern const uint8_t codec_build[];         // An absolute symbol, not an address

static void unload(codec_t *c)
{
    if (c->users) return;
    free(c->image);
    c->image = NULL;
}

void codecs_trim(void)
{
    for (int i = 0; i < CODECS; i++) unload(codecs + i);
}

unsigned codecs_held(void)
{
    unsigned n = 0;
    for (int i = 0; i < CODECS; i++) if (codecs[i].image) n += codecs[i].size;
    return n;
}

static FILE *open_file(const char *name)
{
    static int rom = -1;
    char path[64];
    if (rom < 0) rom = nitroFSInit(NULL);
    for (int i = !rom; i < 2; i++)
    {
        static const char *const places[] = {"nitro:/codecs/%s.bin", "fat:/_dsmusic/codecs/%s.bin"};
        snprintf(path, sizeof(path), places[i], name);
        FILE *f = fopen(path, "rb");
        if (f) return f;
    }
    return NULL;
}

static uint32_t crc32_of(uint32_t crc, const uint8_t *p, uint32_t n)
{
    static const uint32_t half[16] = {
        0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4, 0x4db26158, 0x5005713c,
        0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c, 0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c};
    while (n--)
    {
        crc ^= *p++;
        crc = crc >> 4 ^ half[crc & 15];
        crc = crc >> 4 ^ half[crc & 15];
    }
    return crc;
}

static uint8_t *read_module(const char *name, void (*pump)(void), const char **error, unsigned *size)
{
    *error = "Copy _dsmusic/codecs to the card";
    FILE *f = open_file(name);
    if (!f) return NULL;
    setvbuf(f, NULL, _IONBF, 0);
    head_t h;
    *error = "_dsmusic/codecs is of another version";
    uint8_t *image = NULL;
    bool ok = false;
    if (fread(&h, sizeof(h), 1, f) != 1 || h.magic != 0x31435344 || h.build != (uint32_t)codec_build ||
        (h.bytes & 31) || h.bytes > 1024 * 1024 || h.bss > 1024 * 1024 || h.relocations > h.bytes / 4) goto done;
    // The relocations are read to where the cleared data goes.
    uint32_t table = (h.relocations * 2 + 3) & ~3u, room = table > h.bss ? table : h.bss;
    *error = "Out of memory";
    image = memalign(32, h.bytes + room);
    if (!image) goto done;
    *error = "The decoder file is damaged";
    // Whole sectors after the first part, unless nobody waits for the sound.
    uint32_t crc = ~0u, part = pump ? 16384 - sizeof(h) : h.bytes + table;
    for (uint32_t at = 0, end = h.bytes + table; at < end; at += part, part = 16384)
    {
        if (part > end - at) part = end - at;
        if (fread(image + at, part, 1, f) != 1) goto done;
        crc = crc32_of(crc, image + at, part);
        if (pump) pump();
    }
    if (~crc != h.crc) goto done;
    uint32_t *word = (uint32_t *)image, *end = (uint32_t *)(image + h.bytes);
    const uint16_t *step = (const uint16_t *)end;
    for (uint32_t i = 0; i < h.relocations; i++, step++)
    {
        word += *step;
        if (word >= end) goto done;
        if (*step != 0xffff) *word += (uint32_t)image;      // 0xffff only moves on
    }
    memset(end, 0, h.bss);
    DC_FlushRange(image, h.bytes + h.bss);
    IC_InvalidateRange(image, h.bytes);
    *size = h.bytes + room;
    *error = NULL;
    ok = true;
done:
    if (!ok)
    {
        free(image);
        image = NULL;
    }
    fclose(f);
    return image;
}

uint8_t *module_load(const char *name, void (*pump)(void), const char **error)
{
    unsigned size;
    return read_module(name, pump, error, &size);
}

static const char *load(codec_t *c)
{
    if (c->image) return NULL;
    codecs_trim();
    const char *error;
    c->image = read_module(c->name, NULL, &error, &c->size);
    c->table = (const decoder_ops_t *const *)c->image;
    memset(c->real, 0, sizeof(c->real));
    return error;
}

static void close_codec(decoder_t *d)
{
    codec_t *c = codecs;
    while (d->ops < c->ops || d->ops >= c->ops + KINDS) c++;
    c->real[d->ops - c->ops]->close(d);
    c->users--;
}

static void wrap(decoder_t *d, codec_t *c)
{
    if (d->ops >= c->ops && d->ops < c->ops + KINDS) return;
    int i = 0;
    while (i < KINDS - 1 && c->real[i] && c->real[i] != d->ops) i++;
    c->real[i] = d->ops;
    c->ops[i] = *d->ops;
    c->ops[i].close = close_codec;
    d->ops = &c->ops[i];
}

static bool open_codec(decoder_t *d, track_info_t *info, codec_t *c, unsigned index)
{
    const char *error = load(c);
    if (error)
    {
        snprintf(d->error, sizeof(d->error), "%s", error);
        return false;
    }
    c->users++;
    d->ops = c->table[index];
    bool ok = (d->probing && d->ops->probe ? d->ops->probe : d->ops->open)(d, info);
    if (d->priv) wrap(d, c);                // Our caller closes it, also after an error
    else c->users--;
    return ok;
}

#define DECODER(name, codec, index) \
    static bool open_##name(decoder_t *d, track_info_t *info) { return open_codec(d, info, codecs + codec, index); } \
    const decoder_ops_t name##_ops = {.open = open_##name}
DECODER(mpa, CODEC_MPA, 0);
DECODER(ape, CODEC_APE, 0);
DECODER(m4a, CODEC_MP4, 0);
DECODER(adts, CODEC_MP4, 1);
DECODER(tta, CODEC_TTA, 0);
DECODER(wv, CODEC_WV, 0);
DECODER(wma, CODEC_WMA, 0);
DECODER(midi, CODEC_MIDI, 0);
DECODER(stream, CODEC_NDS, 0);
DECODER(sdat, CODEC_NDS, 1);
DECODER(xmp, CODEC_XMP, 0);
DECODER(gme, CODEC_CHIP, 0);
DECODER(vgm, CODEC_CHIP, 1);
DECODER(gsf, CODEC_GSF, 0);
DECODER(sid, CODEC_SID, 0);

// Opus is a file of its own, larger than the rest of Ogg together.
static bool open_ogg(decoder_t *d, track_info_t *info)
{
    uint8_t h[36] = {0};
    dio_read(d, h, sizeof(h));
    dio_seek(d, 0, SEEK_SET);
    return open_codec(d, info, codecs + (memcmp(h + 28, "OpusHead", 8) ? CODEC_OGG : CODEC_OPUS), 0);
}
const decoder_ops_t ogg_ops = {.open = open_ogg};
