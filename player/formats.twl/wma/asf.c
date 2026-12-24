#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "asf.h"

enum { MAX_PACKET = 1 << 20, MAX_BLOCK = 1 << 17, MAX_OBJECTS = 1000, MAX_ATTRIBUTES = 4000 };

static bool fail(decoder_t *d, const char *text)
{
    snprintf(d->error, sizeof(d->error), "%s", text);
    return false;
}

// The first four bytes tell the objects apart, the rest is compared as well.
static const uint8_t guids[][16] = {
    {0x30,0x26,0xb2,0x75,0x8e,0x66,0xcf,0x11,0xa6,0xd9,0x00,0xaa,0x00,0x62,0xce,0x6c},
    {0x36,0x26,0xb2,0x75,0x8e,0x66,0xcf,0x11,0xa6,0xd9,0x00,0xaa,0x00,0x62,0xce,0x6c},
    {0xa1,0xdc,0xab,0x8c,0x47,0xa9,0xcf,0x11,0x8e,0xe4,0x00,0xc0,0x0c,0x20,0x53,0x65},
    {0x91,0x07,0xdc,0xb7,0xb7,0xa9,0xcf,0x11,0x8e,0xe6,0x00,0xc0,0x0c,0x20,0x53,0x65},
    {0xb5,0x03,0xbf,0x5f,0x2e,0xa9,0xcf,0x11,0x8e,0xe3,0x00,0xc0,0x0c,0x20,0x53,0x65},
    {0xcb,0xa5,0xe6,0x14,0x72,0xc6,0x32,0x43,0x83,0x99,0xa9,0x69,0x52,0x06,0x5b,0x5a},
    {0x33,0x26,0xb2,0x75,0x8e,0x66,0xcf,0x11,0xa6,0xd9,0x00,0xaa,0x00,0x62,0xce,0x6c},
    {0x40,0xa4,0xd0,0xd2,0x07,0xe3,0xd2,0x11,0x97,0xf0,0x00,0xa0,0xc9,0x5e,0xa8,0x50},
    {0xea,0xcb,0xf8,0xc5,0xaf,0x5b,0x77,0x48,0x84,0x67,0xaa,0x8c,0x44,0xfa,0x4c,0xca},
    {0x94,0x1c,0x23,0x44,0x98,0x94,0xd1,0x49,0xa1,0x41,0x1d,0x13,0x4e,0x45,0x70,0x54},
    {0xfb,0xb3,0x11,0x22,0x23,0xbd,0xd2,0x11,0xb4,0xb7,0x00,0xa0,0xc9,0x55,0xfc,0x6e},
    {0x14,0xe6,0x8a,0x29,0x22,0x26,0x17,0x4c,0xb9,0x35,0xda,0xe0,0x7e,0xe9,0x28,0x9c},
    {0x90,0x08,0x00,0x33,0xb1,0xe5,0xcf,0x11,0x89,0xf4,0x00,0xa0,0xc9,0x03,0x49,0xcb},
    {0x40,0x9e,0x69,0xf8,0x4d,0x5b,0xcf,0x11,0xa8,0xfd,0x00,0x80,0x5f,0x5c,0x44,0x2b},
    {0x50,0xcd,0xc3,0xbf,0x8f,0x61,0xcf,0x11,0x8b,0xb2,0x00,0xaa,0x00,0xb4,0xe2,0x20},
};
enum { HEADER, DATA, FILE_INFO, STREAM, EXTENSION, EXT_STREAM, CONTENT, EXT_CONTENT, METADATA, LIBRARY, CRYPT, EXT_CRYPT,
       INDEX, AUDIO, SPREAD, UNKNOWN };

static int guid(const uint8_t *p)
{
    int k = 0;
    while (k < UNKNOWN && memcmp(p, guids[k], 16)) k++;
    return k;
}

static bool playable(uint32_t tag) { return tag >= WMA_V1 && tag <= WMA_LOSSLESS; }

static void stream(asf_t *a, uint32_t end)
{
    decoder_t *d = a->d;
    uint8_t h[54], f[18];
    if (dio_read(d, h, 54) != 54 || guid(h) != AUDIO) return;
    uint32_t type = le32(h + 40), fix = le32(h + 44), at = dio_tell(d), number = h[48] & 127;
    if (type < 16 || type > end - at || fix > end - at - type || !number) return;
    asf_stream_t s = {.number = number};
    memset(f, 0, sizeof(f));
    dio_read(d, f, type < 18 ? 16 : 18);
    s.tag = le16(f);
    s.channels = le16(f + 2) > 255 ? 255 : le16(f + 2);
    s.rate = le32(f + 4);
    s.bytes = le32(f + 8);
    s.block = le16(f + 12);
    s.bits = le16(f + 14);
    uint32_t extra = type < 18 ? 0 : type - 18;
    if (extra > le16(f + 16)) extra = le16(f + 16);
    s.extra_size = extra > ASF_EXTRA ? ASF_EXTRA : extra;
    dio_read(d, s.extra, s.extra_size);
    if (guid(h + 16) == SPREAD && fix >= 7)
    {
        uint8_t e[7];
        dio_seek(d, at + type, SEEK_SET);
        dio_read(d, e, 7);
        s.span = e[0];
        s.spread = le16(e + 1);
        s.chunk = le16(e + 3);
        if (s.span < 2 || !s.chunk || s.spread / s.chunk < 2 || s.spread % s.chunk) s.span = 0;
    }
    if (!a->s.number || (!playable(a->s.tag) && playable(s.tag))) a->s = s;
    if (playable(s.tag) && a->streams < 4) a->all[a->streams++] = s;
}

// The names we know, in lower case, and the field they go to.
static const struct { const char *name, *field; } names[] = {
    {"title", "TITLE"}, {"author", "ARTIST"}, {"wm/albumtitle", "ALBUM"}, {"wm/genre", "GENRE"},
    {"wm/tracknumber", "TRACKNUMBER"}, {"wm/partofset", "DISCNUMBER"},
    {"replaygain_track_gain", "REPLAYGAIN_TRACK_GAIN"}, {"replaygain_track_peak", "REPLAYGAIN_TRACK_PEAK"},
    {"replaygain_album_gain", "REPLAYGAIN_ALBUM_GAIN"}, {"replaygain_album_peak", "REPLAYGAIN_ALBUM_PEAK"},
};

static void picture(asf_t *a, track_info_t *info, uint32_t size)
{
    decoder_t *d = a->d;
    uint8_t h[64];
    uint32_t at = dio_tell(d), n = size < 5 ? 0 : 5;
    if (!n || dio_read(d, h, 5) != 5) return;
    uint32_t bytes = le32(h + 1);
    bool front = h[0] == 3;
    if (info->art_size && !front) return;
    // Two texts in UTF-16, each with a terminator, then the image.
    for (int texts = 0; texts < 2;)
    {
        uint32_t k = size - n > sizeof(h) ? sizeof(h) : (size - n) & ~1u;
        if (n > 4096 || !k || dio_read(d, h, k) != k) return;
        for (uint32_t i = 0; i < k && texts < 2; i += 2, n += 2)
            if (!h[i] && !h[i + 1]) texts++;
    }
    if (!bytes || bytes > size - n) return;
    info->art_offset = at + n;
    info->art_size = bytes;
}

static void attribute(asf_t *a, track_info_t *info, const char *name, unsigned type, uint32_t size)
{
    decoder_t *d = a->d;
    if (type == 1 && !strcmp(name, "wm/picture")) picture(a, info, size);
    if (type == 1) return;
    for (unsigned k = 0; k < sizeof(names) / sizeof(*names); k++)
    {
        if (strcmp(name, names[k].name)) continue;
        uint8_t v[256];
        uint32_t n = size > sizeof(v) ? sizeof(v) : size;
        n = dio_read(d, v, n);
        if (type == 0)
        {
            format_tag(info, names[k].field, TEXT_UTF16, v, n & ~1u);
            return;
        }
        if (n < 2) return;
        char text[12];
        int len = snprintf(text, sizeof(text), "%lu", (unsigned long)(n < 4 ? le16(v) : le32(v)));
        format_tag(info, names[k].field, TEXT_UTF8, text, len);
        return;
    }
}

// Lower case ASCII of a UTF-16 name, empty if it is too long for ours.
static void read_name(decoder_t *d, char out[32], uint32_t bytes)
{
    uint8_t t[64];
    out[0] = 0;
    if (bytes > sizeof(t) || dio_read(d, t, bytes) != bytes) return;
    unsigned n = 0;
    for (uint32_t i = 0; i + 1 < bytes && n < 31 && (t[i] || t[i + 1]); i += 2)
        out[n++] = t[i + 1] || t[i] > 126 ? '?' : t[i] >= 'A' && t[i] <= 'Z' ? t[i] + 32 : t[i];
    out[n] = 0;
}

static void attributes(asf_t *a, track_info_t *info, uint32_t at, uint32_t end, bool library)
{
    decoder_t *d = a->d;
    uint8_t h[12];
    char name[32];
    if (dio_read(d, h, 2) != 2) return;
    unsigned count = le16(h);
    if (count > MAX_ATTRIBUTES) count = MAX_ATTRIBUTES;
    at += 2;
    for (; count; count--)
    {
        uint32_t head = library ? 12 : 2, len, type, size;
        if (at > end || end - at < head + 4) return;
        dio_seek(d, at, SEEK_SET);
        if (dio_read(d, h, head) != head) return;
        len = le16(library ? h + 4 : h);
        at += head;
        if (len > end - at) return;
        read_name(d, name, len);
        at += len;
        if (library)
        {
            type = le16(h + 6);
            size = le32(h + 8);
        }
        else
        {
            if (end - at < 4) return;
            dio_seek(d, at, SEEK_SET);
            if (dio_read(d, h, 4) != 4) return;
            type = le16(h);
            size = le16(h + 2);
            at += 4;
        }
        if (size > end - at) return;
        dio_seek(d, at, SEEK_SET);
        attribute(a, info, name, type, size);
        at += size;
    }
}

static void content(asf_t *a, track_info_t *info, uint32_t at, uint32_t end)
{
    decoder_t *d = a->d;
    uint8_t h[10], v[256];
    if (dio_read(d, h, 10) != 10) return;
    at += 10;
    for (int k = 0; k < 2; k++)
    {
        uint32_t size = le16(h + 2 * k), n = size > sizeof(v) ? sizeof(v) : size;
        if (size > end - at) return;
        dio_seek(d, at, SEEK_SET);
        n = dio_read(d, v, n);
        format_tag(info, k ? "ARTIST" : "TITLE", TEXT_UTF16, v, n & ~1u);
        at += size;
    }
}

// Objects from at to end. The extension object holds more of them, and an
// extended stream object may end with a stream object.
static bool objects(asf_t *a, track_info_t *info, uint32_t at, uint32_t end, int depth, bool *protected)
{
    decoder_t *d = a->d;
    for (int count = 0; count < MAX_OBJECTS && end - at >= 24; count++)
    {
        uint8_t h[80];
        dio_seek(d, at, SEEK_SET);
        if (dio_read(d, h, 24) != 24) return false;
        uint64_t size = le64(h + 16);
        if (size < 24 || size > end - at) return depth || a->packet_size;
        uint32_t body = at + 24, stop = at + size;
        at = stop;
        switch (guid(h))
        {
        case FILE_INFO:
            if (size < 104 || dio_read(d, h, 80) != 80) return false;
            a->play = le64(h + 40);
            a->preroll = le64(h + 56) > 600000 ? 0 : le32(h + 56);
            a->packet_size = le32(h + 72);
            if (a->packet_size < le32(h + 68)) a->packet_size = le32(h + 68);
            // Live recordings leave the sizes open.
            if (h[64] & 1) a->play = 0;
            else a->packets = le64(h + 32) >> 32 ? 0 : le32(h + 32);
            break;
        case STREAM:
            if (size >= 78) stream(a, stop);
            break;
        case EXTENSION:
            if (!depth && size >= 46) objects(a, info, body + 22, stop, 1, protected);
            break;
        case EXT_STREAM:
        {
            if (depth != 1 || size < 88 || dio_read(d, h, 64) != 64) break;
            uint32_t p = body + 64;
            unsigned stream_names = le16(h + 60), systems = le16(h + 62);
            for (; stream_names && stop - p >= 4; stream_names--)
            {
                dio_seek(d, p, SEEK_SET);
                if (dio_read(d, h, 4) != 4 || le16(h + 2) > stop - p - 4) break;
                p += 4 + le16(h + 2);
            }
            for (; !stream_names && systems && stop - p >= 22; systems--)
            {
                dio_seek(d, p, SEEK_SET);
                if (dio_read(d, h, 22) != 22 || le32(h + 18) > stop - p - 22) break;
                p += 22 + le32(h + 18);
            }
            if (!stream_names && !systems) objects(a, info, p, stop, 2, protected);
            break;
        }
        case CONTENT:
            if (size >= 34) content(a, info, body, stop);
            break;
        case EXT_CONTENT:
        case METADATA:
        case LIBRARY:
            if (size >= 26) attributes(a, info, body, stop, guid(h) != EXT_CONTENT);
            break;
        case CRYPT:
        case EXT_CRYPT:
            *protected = true;
            break;
        }
    }
    return true;
}

bool asf_open(asf_t *a, decoder_t *d, track_info_t *info)
{
    uint8_t h[56];
    bool protected = false;
    memset(a, 0, sizeof(*a));
    a->d = d;
    dio_seek(d, 0, SEEK_SET);
    if (dio_read(d, h, 30) != 30 || guid(h) != HEADER) return fail(d, "Not an ASF file");
    uint64_t size = le64(h + 16);
    if (size < 30 || size > (uint32_t)d->file_size) return fail(d, "Damaged header");
    if (!objects(a, info, 30, size, 0, &protected) || !a->packet_size || a->packet_size > MAX_PACKET)
        return fail(d, "Damaged header");
    if (!a->s.number) return fail(d, "No audio in this file");
    if (protected) return fail(d, "DRM protected");

    // The packets, then maybe an index.
    uint32_t at = size, file = d->file_size;
    for (int count = 0; count < 16 && file - at >= 24; count++)
    {
        dio_seek(d, at, SEEK_SET);
        size_t n = dio_read(d, h, 56);
        int kind = n < 24 ? UNKNOWN : guid(h);
        size = n < 24 ? 0 : le64(h + 16);
        if (kind == DATA && !a->data && n >= 50)
        {
            a->data = at + 50;
            uint32_t fit = (file - a->data + a->packet_size - 1) / a->packet_size, told = le64(h + 40) >> 32 ? 0 : le32(h + 40);
            if (!a->packets || a->packets > told) a->packets = told;
            if (!a->packets || a->packets > fit) a->packets = fit;
        }
        else if (kind == INDEX && n >= 56 && a->data)
        {
            uint64_t step = le64(h + 40) / 10000;
            uint32_t entries = le32(h + 52);
            if (step && step < 1000000 && entries <= (file - at - 56) / 6)
            {
                a->index = at + 56;
                a->index_count = entries;
                a->index_ms = step;
            }
            break;
        }
        if (size < 24 || size > file - at || d->probing) break;
        at += size;
    }
    if (!a->data || !a->packets) return fail(d, "No audio in this file");
    // A recording of a broadcast may name more streams than it has.
    for (int k = 0; a->streams > 1 && k < a->streams; k++)
    {
        uint32_t time, found;
        a->s = a->all[k];
        if (asf_time(a, 0, a->packets < 32 ? a->packets : 32, &time, &found)) return true;
    }
    if (a->streams) a->s = a->all[0];
    return true;
}

bool asf_start(asf_t *a)
{
    a->room = a->s.span ? a->s.span * a->s.spread : 0;
    if (a->room > MAX_BLOCK || a->room < a->s.block)
    {
        a->s.span = 0;
        a->room = a->s.block;
    }
    a->buffer = malloc(a->s.span ? a->room * 2 : a->room);
    asf_jump(a, 0);
    return a->buffer;
}

void asf_close(asf_t *a)
{
    free(a->buffer);
    a->buffer = NULL;
}

void asf_jump(asf_t *a, uint32_t packet)
{
    a->packet = packet;
    a->left = a->piece_left = a->packed = 0;
    a->fill = 0;
    a->ready = NULL;
    a->gap = a->any = a->stopped = false;
}

static inline uint32_t read_var(asf_t *a, unsigned type, uint32_t missing)
{
    uint8_t b[4] = {0};
    if (!(type &= 3)) return missing;
    unsigned n = type == 3 ? 4 : type;
    dio_read(a->d, b, n);
    a->at += n;
    return le32(b);
}

// The head of the next packet.
static bool open_packet(asf_t *a)
{
    decoder_t *d = a->d;
    while (a->packet < a->packets)
    {
        if (a->poll && !(a->packet & 7) && !decoder_continue())
        {
            a->stopped = true;
            return false;
        }
        uint32_t start = a->data + a->packet++ * a->packet_size;
        uint8_t h[2];
        a->at = start;
        dio_seek(d, start, SEEK_SET);
        if (dio_read(d, h, 1) != 1) return false;
        if (h[0] & 0x80)        // Error correction data
        {
            if (h[0] & 0x60) continue;
            a->at += 1 + (h[0] & 15);
            dio_seek(d, a->at, SEEK_SET);
            if (dio_read(d, h, 1) != 1) return false;
        }
        if (dio_read(d, h + 1, 1) != 1) return false;
        a->at += 2;
        a->flags = h[1];
        uint32_t length = read_var(a, h[0] >> 5, a->packet_size);
        read_var(a, h[0] >> 1, 0);
        uint32_t padding = read_var(a, h[0] >> 3, 0);
        a->at += 6;             // Send time and duration
        a->multiple = h[0] & 1;
        a->left = 1;
        if (a->multiple)
        {
            dio_seek(d, a->at++, SEEK_SET);
            if (dio_read(d, h, 1) != 1) return false;
            a->left = h[0] & 63;
            a->sizes = h[0] >> 6;
        }
        if (length > a->packet_size) length = a->packet_size;
        a->end = start + length;
        if (padding > length || a->at > a->end - padding) a->left = 0;
        else a->end -= padding;
        if (a->left) return true;
    }
    return false;
}

// The next piece of our stream.
static bool next_piece(asf_t *a)
{
    decoder_t *d = a->d;
    for (;;)
    {
        if (a->packed)          // Objects of up to 255 bytes with their length
        {
            uint8_t n;
            dio_seek(d, a->piece, SEEK_SET);
            if (dio_read(d, &n, 1) != 1) return false;
            a->piece++;
            a->packed--;
            if (n > a->packed) n = a->packed;
            a->packed -= n;
            a->piece_left = a->size = n;
            a->offset = 0;
            a->number++;
            a->stamp += a->step;
            if (n) return true;
            continue;
        }
        while (!a->left)
            if (!open_packet(a)) return false;
        a->left--;
        uint8_t h[8];
        dio_seek(d, a->at, SEEK_SET);
        if (dio_read(d, h, 1) != 1) return false;
        a->at++;
        bool ours = (h[0] & 127) == a->s.number;
        uint32_t number = read_var(a, a->flags >> 4, a->number), offset = read_var(a, a->flags >> 2, 0);
        uint32_t extra = read_var(a, a->flags, 0);
        unsigned take = extra > 8 ? 8 : extra;
        if (a->at > a->end || extra > a->end - a->at || dio_read(d, h, take) != take)
        {
            a->left = 0;
            continue;
        }
        a->at += extra;
        uint32_t bytes = a->end - a->at;
        if (a->multiple)
        {
            dio_seek(d, a->at, SEEK_SET);
            uint32_t n = read_var(a, a->sizes, bytes);
            bytes = a->end - a->at;
            if (a->at > a->end || n > bytes)
            {
                a->left = 0;
                continue;
            }
            bytes = n;
        }
        a->piece = a->at;
        a->at += bytes;
        if (!ours || !bytes) continue;
        if (extra == 1)
        {
            a->packed = bytes;
            a->stamp = offset - h[0];
            a->step = h[0];
            a->number = number - 1;
            continue;
        }
        a->number = number;
        a->offset = offset;
        a->piece_left = bytes;
        if (extra >= 8)
        {
            a->size = le32(h);
            a->stamp = le32(h + 4);
        }
        else a->size = 0;       // Unknown, belongs to the last time stamp
        return true;
    }
}

// Interleaved chunks back in order.
static const uint8_t *descramble(asf_t *a)
{
    uint32_t chunk = a->s.chunk, rows = a->s.spread / chunk, span = a->s.span;
    uint8_t *out = a->buffer + a->room;
    for (uint32_t row = 0; row < rows; row++)
        for (uint32_t k = 0; k < span; k++, out += chunk) memcpy(out, a->buffer + (row + k * rows) * chunk, chunk);
    return a->buffer + a->room;
}

const uint8_t *asf_block(asf_t *a)
{
    const uint32_t block = a->s.block;
    for (;;)
    {
        if (a->ready)
        {
            const uint8_t *p = a->ready;
            a->ready = a->unit - (a->taken += block) >= block ? p + block : NULL;
            a->part++;
            a->lost = a->gap;
            a->gap = false;
            return p;
        }
        if (!a->piece_left)
        {
            if (!next_piece(a)) return NULL;
            bool next = !a->any || a->number == (uint8_t)(a->object + 1);
            if (!a->offset)
            {
                // A new object. What is left of the last one is its tail.
                if (!next || (a->any && a->length && a->expect != a->length)) a->gap = true;
                a->object = a->number;
                a->time = a->stamp;
                a->from = a->packet - 1;
                a->length = a->size;
                a->any = true;
                a->fill = a->expect = 0;
                a->part = -1u;
                a->unit = a->s.span && a->size == a->room ? a->room : block;
            }
            else if (!a->any || a->number != a->object || a->offset != a->expect)
            {
                // Something is missing. Wait for the next object.
                if (a->any) a->gap = true;
                a->expect = -1u;
                a->piece_left = 0;
                continue;
            }
        }
        uint32_t n = a->unit - a->fill;
        if (n > a->piece_left) n = a->piece_left;
        dio_seek(a->d, a->piece, SEEK_SET);
        if (dio_read(a->d, a->buffer + a->fill, n) != n) return NULL;
        a->piece += n;
        a->piece_left -= n;
        a->fill += n;
        a->expect += n;
        if (a->fill < a->unit) continue;
        a->fill = a->taken = 0;
        a->ready = a->s.span && a->unit == a->room ? descramble(a) : a->buffer;
    }
}

bool asf_time(asf_t *a, uint32_t packet, uint32_t limit, uint32_t *time, uint32_t *found)
{
    asf_jump(a, packet);
    while (next_piece(a) && a->packet <= limit)
        if (!a->offset)
        {
            *time = a->stamp;
            *found = a->packet - 1;
            return true;
        }
    return false;
}
