// MP4 (also QuickTime, plain or fragmented) and CAF files: finds the packets of the first
// audio track that can be played. Tables stay in the file, so an audio book of a day
// needs no more memory than a song.
#include <stdlib.h>
#include <string.h>
#include "track.h"

enum { WINDOW = 4096, SMALL = 1024, PARTS = 32768, GROUP = 256 };

typedef struct { uint32_t at, end; } span_t;

#define KIND(a, b, c, d) ((uint32_t)(a) << 24 | (b) << 16 | (c) << 8 | (d))

// n <= 512 bytes of the file, which stay until the next call for the same window
static const uint8_t *look(decoder_t *d, window_t *w, uint32_t at, uint32_t n)
{
    uint32_t from = at - w->at;
    if (from > w->have || w->have - from < n)
    {
        w->at = at & ~511u;
        long got = w->at < (uint32_t)d->file_size ? dio_scan(d, w->at, w->data, w->room) : 0;
        w->have = got > 0 ? got : 0;
        from = at - w->at;
        if (from > w->have || w->have - from < n) return NULL;
    }
    return w->data + from;
}

// The next box in s and its contents. A box longer than what is around it ends there.
static bool next_box(decoder_t *d, track_t *t, span_t *s, uint32_t *kind, span_t *in)
{
    const uint8_t *p;
    if (s->at >= s->end || s->end - s->at < 8 || !(p = look(d, t->w, s->at, 8))) return false;
    uint32_t n = be32(p), head = 8;
    *kind = be32(p + 4);
    if (n == 1)
    {
        if (!(p = look(d, t->w, s->at, 16))) return false;
        head = 16;
        n = be32(p + 8) ? UINT32_MAX : be32(p + 12);
    }
    if (n == 0 || n > s->end - s->at) n = s->end - s->at;
    if (n < head) return false;
    in->at = s->at + head;
    in->end = s->at += n;
    return true;
}

static bool find_box(decoder_t *d, track_t *t, span_t s, uint32_t kind, span_t *in)
{
    uint32_t k;
    while (next_box(d, t, &s, &k, in)) if (k == kind) return true;
    return false;
}

// --- Tags --------------------------------------------------------------------------

static void smooth(track_t *t, const uint8_t *text, uint32_t n)     // " 00000000 00000840 000001CA 00000000003F31F6 ..."
{
    uint64_t v[4] = {0};
    uint32_t i = 0;
    for (unsigned k = 0; k < 4; k++)
    {
        while (i < n && text[i] == ' ') i++;
        uint32_t from = i;
        for (; i < n && text[i] > ' '; i++)
        {
            int c = text[i] | 32, digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (digit < 0) return;
            v[k] = v[k] << 4 | digit;
        }
        if (i == from) return;
    }
    if (!v[3] || v[1] > 1 << 20 || v[2] > 1 << 20 || v[3] >> 40) return;
    t->exact = true;
    t->start = v[1];
    t->padding = v[2];
    t->length = v[3];
}

static void read_items(decoder_t *d, track_info_t *info, track_t *t, span_t list)
{
    uint32_t kind;
    span_t item;
    while (next_box(d, t, &list, &kind, &item))
    {
        static const struct { uint32_t kind; const char *key; } names[] = {
            {KIND(0xa9,'n','a','m'), "TITLE"}, {KIND(0xa9,'A','R','T'), "ARTIST"}, {KIND('a','A','R','T'), "ALBUMARTIST"},
            {KIND(0xa9,'a','l','b'), "ALBUM"}, {KIND(0xa9,'g','e','n'), "GENRE"}};
        const char *key = NULL;
        char name[40];
        for (unsigned i = 0; i < sizeof(names) / sizeof(*names); i++) if (names[i].kind == kind) key = names[i].key;
        uint32_t part;
        span_t in;
        while (next_box(d, t, &item, &part, &in))
        {
            uint32_t n = in.end - in.at;
            if (part == KIND('n','a','m','e') && kind == KIND('-','-','-','-') && n > 4 && n < sizeof(name) + 4)
            {
                const uint8_t *p = look(d, t->w, in.at, n);
                if (!p) return;
                memcpy(name, p + 4, n - 4);
                name[n - 4] = 0;
                key = name;
            }
            if (part != KIND('d','a','t','a') || n <= 8) continue;
            uint32_t take = n < 512 ? n : 512;
            const uint8_t *p = look(d, t->w, in.at, take);
            if (!p) return;
            unsigned type = be32(p) & 0xffffff;
            p += 8;
            take -= 8;
            char number[12];
            if (kind == KIND('c','o','v','r'))
            {
                if (!info->art_size) info->art_offset = in.at + 8, info->art_size = n - 8;
            }
            else if (kind == KIND('t','r','k','n') || kind == KIND('d','i','s','k'))
            {
                if (take < 4) continue;
                snprintf(number, sizeof(number), "%u", (unsigned)be16(p + 2));
                if (be16(p + 2)) format_tag(info, kind == KIND('d','i','s','k') ? "DISCNUMBER" : "TRACKNUMBER", TEXT_UTF8, number, strlen(number));
            }
            else if (kind == KIND('g','n','r','e'))
            {
                if (take < 2 || !be16(p)) continue;
                snprintf(number, sizeof(number), "%u", (unsigned)be16(p) - 1);
                format_tag(info, "GENRE", TEXT_UTF8, number, strlen(number));
            }
            else if (key == name && !strcasecmp(name, "iTunSMPB")) smooth(t, p, take);
            else if (key) format_tag(info, key, type == 2 ? TEXT_UTF16BE : TEXT_UTF8, p, take);
        }
    }
}

static void read_tags(decoder_t *d, track_info_t *info, track_t *t, span_t holder)
{
    span_t in;
    if (find_box(d, t, holder, KIND('u','d','t','a'), &in)) read_tags(d, info, t, in);
    if (!find_box(d, t, holder, KIND('m','e','t','a'), &in)) return;
    const uint8_t *p = look(d, t->w, in.at, 8);
    if (p && be32(p + 4) != KIND('h','d','l','r')) in.at += 4;      // Not in QuickTime files
    if (find_box(d, t, in, KIND('i','l','s','t'), &in)) read_items(d, info, t, in);
}

// --- Description of the samples ----------------------------------------------------------

// Contents of the MPEG-4 descriptor at p, or NULL
static const uint8_t *descriptor(const uint8_t *p, const uint8_t *end, unsigned tag, uint32_t *n)
{
    if (p >= end || *p++ != tag) return NULL;
    uint32_t v = 0;
    for (int i = 0; i < 4 && p < end; i++)
    {
        v = v << 7 | (*p & 127);
        if (!(*p++ & 128)) break;
    }
    *n = v < (uint32_t)(end - p) ? v : (uint32_t)(end - p);
    return p;
}

static bool read_stream(decoder_t *d, track_t *t, const uint8_t *p, const uint8_t *end)
{
    uint32_t n;
    if (!(p = descriptor(p, end, 3, &n)) || n < 3) return false;
    end = p + n;
    unsigned flags = p[2];
    p += 3 + (flags & 0x80 ? 2 : 0);
    if (flags & 0x40 && p < end) p += 1 + *p;
    if (flags & 0x20) p += 2;
    if (p >= end || !(p = descriptor(p, end, 4, &n)) || n < 13) return false;
    end = p + n;
    if (*p != 0x40 && (*p < 0x66 || *p > 0x68))
    {
        snprintf(d->error, sizeof(d->error), *p == 0x69 || *p == 0x6b ? "MP3 in an MP4 file is not supported" : "Unsupported codec in an MP4 file");
        return false;
    }
    if (!(p = descriptor(p + 13, end, 5, &n)) || n < 2) return false;
    t->coding = AAC;
    t->setup_bytes = n < sizeof(t->setup) ? n : sizeof(t->setup);
    memcpy(t->setup, p, t->setup_bytes);
    return true;
}

static bool copy_setup(decoder_t *d, track_t *t, span_t s, coding_t coding)
{
    uint32_t n = s.end - s.at < sizeof(t->setup) ? s.end - s.at : sizeof(t->setup);
    const uint8_t *p = look(d, t->w, s.at, n);
    if (!p) return false;
    memcpy(t->setup, p, n);
    t->setup_bytes = n;
    t->coding = coding;
    return true;
}

static bool read_entry(decoder_t *d, track_t *t, uint32_t kind, span_t s)
{
    const uint8_t *p = look(d, t->w, s.at, 28);
    if (!p || s.end - s.at < 28) return false;
    unsigned version = be16(p + 8);
    t->channels = be16(p + 16);
    t->rate = be16(p + 24);
    span_t in = {s.at + 28 + (version == 1 ? 16 : version == 2 ? 36 : 0), s.end}, more;
    if (in.at > in.end) return false;
    if (find_box(d, t, in, KIND('w','a','v','e'), &more)) in = more;
    if (kind == KIND('m','p','4','a'))
    {
        if (!find_box(d, t, in, KIND('e','s','d','s'), &more) || more.end - more.at < 5) return false;
        uint32_t n = more.end - more.at < 512 ? more.end - more.at : 512;
        if (!(p = look(d, t->w, more.at, n))) return false;
        return read_stream(d, t, p + 4, p + n);
    }
    if (kind == KIND('a','l','a','c')) return copy_setup(d, t, in, ALAC);
    if (kind == KIND('O','p','u','s')) return find_box(d, t, in, KIND('d','O','p','s'), &more) && copy_setup(d, t, more, OPUS);
    snprintf(d->error, sizeof(d->error), kind == KIND('d','r','m','s') || kind == KIND('e','n','c','a') ? "Copy protected file" :
             "Unsupported codec in an MP4 file");
    return false;
}

// --- Plain files ---------------------------------------------------------------------------

static bool read_table(decoder_t *d, track_t *t, span_t s, uint32_t entry, uint32_t *at, uint32_t *count)
{
    const uint8_t *p = look(d, t->w, s.at, 8);
    if (!p || s.end - s.at < 8) return false;
    *at = s.at + 8;
    *count = be32(p + 4);
    if (*count > (s.end - *at) / entry) *count = (s.end - *at) / entry;
    return true;
}

static bool read_samples(decoder_t *d, track_t *t, span_t s)
{
    uint32_t kind, entries, at;
    span_t in;
    const uint8_t *p;
    bool known = false;
    while (next_box(d, t, &s, &kind, &in))
    {
        if (kind == KIND('s','t','s','d') && read_table(d, t, in, 1, &at, &entries))
        {
            span_t entry;
            in.at = at;
            for (unsigned i = 0; i < 8 && !known && next_box(d, t, &in, &kind, &entry); i++) known = read_entry(d, t, kind, entry);
            if (!known) return false;
        }
        else if (kind == KIND('s','t','t','s') && read_table(d, t, in, 8, &at, &entries))
        {
            t->time = 0;
            for (; entries--; at += 8)
            {
                if (!(p = look(d, t->w, at, 8))) break;
                t->time += (uint64_t)be32(p) * be32(p + 4);
                if (!(entries & 511) && !decoder_continue()) return false;
            }
        }
        else if (kind == KIND('s','t','s','c')) read_table(d, t, in, 12, &t->runs, &t->run_count);
        else if (kind == KIND('s','t','c','o')) t->offset_bytes = 4, read_table(d, t, in, 4, &t->chunks, &t->chunk_count);
        else if (kind == KIND('c','o','6','4')) t->offset_bytes = 8, read_table(d, t, in, 8, &t->chunks, &t->chunk_count);
        else if (kind == KIND('s','t','s','z') || kind == KIND('s','t','z','2'))
        {
            if (in.end - in.at < 12 || !(p = look(d, t->w, in.at, 12))) return false;
            bool small = kind == KIND('s','t','z','2');
            t->fixed = small ? 0 : be32(p + 4);
            t->size_bytes = small ? p[7] / 8 : 4;
            t->packets = be32(p + 8);
            t->sizes = in.at + 12;
            if (!t->size_bytes) return false;       // 4 bits: nothing uses that
            uint32_t most = t->fixed ? (uint32_t)d->file_size / t->fixed : (in.end - t->sizes) / t->size_bytes;
            if (t->packets > most) t->packets = most;
        }
    }
    return known;
}

static bool chunk_run(decoder_t *d, track_t *t, uint32_t packet)
{
    if (!t->run_each || packet < t->run_packet)
    {
        const uint8_t *p = look(d, t->w + 2, t->runs, 12);
        if (!p || !t->run_count) return false;
        t->run = t->run_chunk = t->run_packet = 0;
        t->run_each = be32(p + 4);
    }
    while (true)
    {
        uint32_t next = t->chunk_count;
        const uint8_t *p = NULL;
        if (t->run + 1 < t->run_count)
        {
            if (!(p = look(d, t->w + 2, t->runs + 12 * (t->run + 1), 12))) return false;
            if (be32(p) && be32(p) - 1 < next) next = be32(p) - 1;
        }
        if (next < t->run_chunk) return false;
        uint64_t total = (uint64_t)(next - t->run_chunk) * t->run_each;
        if (packet - t->run_packet < total) break;
        if (!p) return false;
        t->run++;
        t->run_chunk = next;
        t->run_packet += total;
        t->run_each = be32(p + 4);
        if (!(t->run & 255) && !decoder_continue()) return false;
    }
    uint32_t k = (packet - t->run_packet) / t->run_each, at = t->run_chunk + k;
    const uint8_t *p = look(d, t->w + 1, t->chunks + at * t->offset_bytes, t->offset_bytes);
    if (!p || (t->offset_bytes == 8 && be32(p))) return false;
    t->now = (run_t){.first = t->run_packet + k * t->run_each, .count = t->run_each, .data = be32(p + t->offset_bytes - 4),
                     .fixed = t->fixed, .stride = t->size_bytes, .width = t->size_bytes};
    t->now.sizes = t->sizes + t->now.first * t->size_bytes;
    return true;
}

// --- Fragments --------------------------------------------------------------------------------

static bool add_run(track_t *t, const run_t *r)
{
    if (!r->count) return true;
    if (t->parts == t->room)
    {
        uint32_t room = t->room ? 2 * t->room : 64;
        run_t *more = room > PARTS ? NULL : realloc(t->part, room * sizeof(*more));
        if (!more) return false;
        t->part = more;
        t->room = room;
    }
    t->part[t->parts++] = *r;
    t->packets = r->first + r->count;
    return true;
}

typedef struct { uint32_t track, size, time; } usual_t;         // trex

static bool read_fragment(decoder_t *d, track_t *t, span_t s, uint32_t start, const usual_t *usual)
{
    uint32_t kind;
    span_t traf;
    while (next_box(d, t, &s, &kind, &traf))
    {
        if (kind != KIND('t','r','a','f')) continue;
        uint32_t base = start, size = usual->size, time = usual->time, data = start;
        bool ours = false;
        span_t in;
        while (next_box(d, t, &traf, &kind, &in))
        {
            uint32_t n = in.end - in.at;
            const uint8_t *p = look(d, t->w, in.at, n < 32 ? n : 32);
            if (!p || n < 8) continue;
            uint32_t flags = be32(p) & 0xffffff;
            if (kind == KIND('t','f','h','d'))
            {
                ours = !usual->track || be32(p + 4) == usual->track;
                const uint8_t *q = p + 8, *end = p + (n < 32 ? n : 32);
                if (flags & 1)
                {
                    if (q + 8 <= end && !be32(q)) base = data = be32(q + 4);
                    q += 8;
                }
                if (flags & 2) q += 4;
                if (flags & 8 && q + 4 <= end) time = be32(q);
                if (flags & 8) q += 4;
                if (flags & 16 && q + 4 <= end) size = be32(q);
            }
            else if (kind == KIND('t','r','u','n') && ours)
            {
                uint32_t skip = 8;
                run_t r = {.first = t->packets, .count = be32(p + 4), .width = 4};
                if (flags & 1 && n >= 12) data = base + be32(p + 8), skip += 4;
                if (flags & 4) skip += 4;
                r.data = data;
                r.stride = 4 * __builtin_popcount(flags & 0xf00);
                r.fixed = flags & 0x200 ? 0 : size;
                r.sizes = in.at + skip + (flags & 0x100 ? 4 : 0);
                if (skip > n || (r.stride && r.count > (n - skip) / r.stride) || (!r.fixed && !r.stride)) return false;
                if (r.fixed) data += r.count * r.fixed;
                else if (!(flags & 1)) return false;        // Would need the sum of the run before
                if (!add_run(t, &r)) return false;
                // Only the last packet can be shorter.
                uint32_t each = time, last = time;
                if (flags & 0x100 && r.count)
                {
                    if (!(p = look(d, t->w, r.sizes - 4, 4))) return false;
                    each = be32(p);
                    if (!(p = look(d, t->w, r.sizes - 4 + (r.count - 1) * r.stride, 4))) return false;
                    last = be32(p);
                }
                if (r.count) t->time += (uint64_t)(r.count - 1) * each + last;
            }
        }
    }
    return true;
}

// --- MP4 -------------------------------------------------------------------------------------

static void read_edits(decoder_t *d, track_t *t, span_t s, uint32_t movie_scale)
{
    const uint8_t *p = look(d, t->w, s.at, 8);
    if (!p || t->exact) return;
    unsigned wide = p[0] == 1 ? 8 : 4, entry = 2 * wide + 4;
    uint32_t at, count;
    if (!read_table(d, t, s, entry, &at, &count)) return;
    uint64_t end = 0;
    for (; count--; at += entry)
    {
        if (!(p = look(d, t->w, at, entry))) return;
        uint64_t length = wide == 8 ? be64(p) : be32(p), from = wide == 8 ? be64(p + 8) : be32(p + 4);
        if (from == (wide == 8 ? UINT64_MAX : UINT32_MAX)) continue;        // Silence
        if (from >> 40 || length >> 40) return;
        if (!t->edited) t->start = from;
        t->edited = true;
        t->length_scale = movie_scale;
        // Only the first and last edges count, in units of the movie from the first one.
        uint64_t to = (from > t->start ? (from - t->start) * movie_scale / (t->scale ? t->scale : 1) : 0) + length;
        if (!length) end = 0;
        else if (to > end) end = to;
    }
    t->length = end;
}

static bool read_track(decoder_t *d, track_t *t, span_t trak, uint32_t movie_scale, uint32_t *id)
{
    span_t media, in;
    const uint8_t *p;
    if (!find_box(d, t, trak, KIND('m','d','i','a'), &media)) return false;
    if (!find_box(d, t, media, KIND('h','d','l','r'), &in) || !(p = look(d, t->w, in.at, 12)) ||
        be32(p + 8) != KIND('s','o','u','n')) return false;
    if (!find_box(d, t, media, KIND('m','d','h','d'), &in) || !(p = look(d, t->w, in.at, 24))) return false;
    t->scale = be32(p + (p[0] == 1 ? 20 : 12));
    if (!find_box(d, t, media, KIND('m','i','n','f'), &in) || !find_box(d, t, in, KIND('s','t','b','l'), &in) ||
        !read_samples(d, t, in)) return false;
    if (find_box(d, t, trak, KIND('t','k','h','d'), &in) && (p = look(d, t->w, in.at, 24))) *id = be32(p + (p[0] == 1 ? 20 : 12));
    if (find_box(d, t, trak, KIND('e','d','t','s'), &in) && find_box(d, t, in, KIND('e','l','s','t'), &in))
        read_edits(d, t, in, movie_scale);
    return true;
}

static bool read_movie(decoder_t *d, track_info_t *info, track_t *t, span_t movie, usual_t *usual)
{
    span_t s = movie, in, more;
    uint32_t kind, scale = 0;
    const uint8_t *p;
    if (find_box(d, t, movie, KIND('m','v','h','d'), &in) && (p = look(d, t->w, in.at, 24))) scale = be32(p + (p[0] == 1 ? 20 : 12));
    read_tags(d, info, t, movie);
    bool found = false;
    while (!found && next_box(d, t, &s, &kind, &in))
        if (kind == KIND('t','r','a','k')) found = read_track(d, t, in, scale, &usual->track);
    if (!found) return false;
    if (find_box(d, t, movie, KIND('m','v','e','x'), &in))
        while (next_box(d, t, &in, &kind, &more))
            if (kind == KIND('t','r','e','x') && more.end - more.at >= 24 && (p = look(d, t->w, more.at, 24)) &&
                be32(p + 4) == usual->track) usual->time = be32(p + 12), usual->size = be32(p + 16);
    return true;
}

static bool open_mp4(decoder_t *d, track_info_t *info, track_t *t)
{
    span_t file = {0, (uint32_t)d->file_size}, in;
    uint32_t kind, start = 0;
    usual_t usual = {0};
    bool found = false, whole = true;
    for (; whole && next_box(d, t, &file, &kind, &in); start = file.at)
    {
        if (kind == KIND('m','o','o','v') && !found)
        {
            if (!read_movie(d, info, t, in, &usual)) return false;
            found = true;
        }
        else if (kind == KIND('m','o','o','f') && found && (t->parts || !t->packets))
            whole = read_fragment(d, t, in, start, &usual) && decoder_continue();
        else if (kind == KIND('m','d','a','t')) t->audio += in.end - in.at;
        if (found && t->packets && !t->parts) break;
    }
    return found && t->packets;
}

// --- CAF ---------------------------------------------------------------------------------------

static uint32_t read_varint(decoder_t *d, track_t *t, uint32_t *at)
{
    uint32_t v = 0;
    for (int i = 0; i < 5; i++)
    {
        const uint8_t *p = look(d, t->w, *at, 1);
        if (!p) return 0;
        ++*at;
        v = v << 7 | (*p & 127);
        if (!(*p & 128)) break;
    }
    return v;
}

static bool open_caf(decoder_t *d, track_info_t *info, track_t *t)
{
    uint32_t at = 8, data = 0, table = 0, table_end = 0, fixed = 0, per = 0;
    const uint8_t *p;
    while ((p = look(d, t->w, at, 12)))
    {
        uint32_t kind = be32(p), n = be32(p + 4) ? UINT32_MAX : be32(p + 8), room = d->file_size - at - 12;
        span_t in = {at + 12, at + 12 + (n < room ? n : room)};
        if (kind == KIND('d','e','s','c') && in.end - in.at >= 32 && (p = look(d, t->w, in.at, 32)))
        {
            uint64_t bits = be64(p);
            double rate;
            memcpy(&rate, &bits, 8);
            t->rate = rate >= 1000 && rate < 1e6 ? (uint32_t)rate : 0;
            t->coding = !memcmp(p + 8, "aac ", 4) || !memcmp(p + 8, "aach", 4) || !memcmp(p + 8, "aacp", 4) ? AAC :
                        !memcmp(p + 8, "alac", 4) ? ALAC : !memcmp(p + 8, "opus", 4) ? OPUS : 0;
            fixed = be32(p + 16);
            per = be32(p + 20);
            t->channels = be32(p + 24);
        }
        else if (kind == KIND('k','u','k','i') && t->coding)
        {
            coding_t coding = t->coding;
            if (coding != AAC) copy_setup(d, t, in, coding);
            else
            {
                uint32_t bytes = in.end - in.at < 512 ? in.end - in.at : 512;
                if ((p = look(d, t->w, in.at, bytes)) && !read_stream(d, t, p, p + bytes)) copy_setup(d, t, in, AAC);
            }
        }
        else if (kind == KIND('p','a','k','t') && in.end - in.at >= 24 && (p = look(d, t->w, in.at, 24)))
        {
            t->packets = be32(p) ? 0 : be32(p + 4);
            if (!be32(p + 8) && be32(p + 12))
            {
                t->exact = true;
                t->length = be32(p + 12);
                t->start = be32(p + 16);
                t->padding = be32(p + 20);
            }
            table = in.at + 24;
            table_end = in.end;
        }
        else if (kind == KIND('d','a','t','a') && in.end - in.at > 4) data = in.at + 4, t->audio = in.end - data;
        else if (kind == KIND('i','n','f','o') && in.end - in.at > 4)
        {
            uint32_t take = in.end - in.at < 512 ? in.end - in.at : 512;
            if (!(p = look(d, t->w, in.at, take))) return false;
            for (uint32_t i = 4; i < take; )        // Pairs of terminated strings
            {
                const char *key = (const char *)p + i, *value = memchr(key, 0, take - i);
                if (!value++ || value >= (const char *)p + take) break;
                uint32_t left = (const char *)p + take - value;
                const char *end = memchr(value, 0, left);
                uint32_t length = end ? (uint32_t)(end - value) : left;
                format_tag(info, !strcmp(key, "track number") ? "TRACKNUMBER" : key, TEXT_UTF8, value, length);
                i = value - (const char *)p + length + 1;
            }
        }
        if (n >= room) break;
        at = in.end;
    }
    if (!t->coding || !data) return false;
    if (fixed)
    {
        run_t r = {.count = t->audio / fixed, .data = data, .fixed = fixed};
        t->packets = 0;
        return add_run(t, &r);
    }
    uint32_t left = t->packets;
    t->packets = 0;
    while (left && table < table_end)
    {
        run_t r = {.first = t->packets, .count = left < GROUP ? left : GROUP, .data = data, .sizes = table, .stride = !per};
        for (uint32_t i = 0; i < r.count; i++)
        {
            data += read_varint(d, t, &table);
            if (!per) read_varint(d, t, &table);
        }
        if (!add_run(t, &r) || !decoder_continue()) return false;
        left -= r.count;
    }
    return t->packets;
}

// --------------------------------------------------------------------------------------------------

bool track_open(decoder_t *d, track_info_t *info, track_t *t)
{
    if (!(t->memory = malloc(WINDOW + 2 * SMALL + 31))) return false;
    uint8_t *p = (uint8_t *)(((uintptr_t)t->memory + 31) & ~(uintptr_t)31);
    t->w[0] = (window_t){.data = p, .room = WINDOW};
    t->w[1] = (window_t){.data = p + WINDOW, .room = SMALL};
    t->w[2] = (window_t){.data = p + WINDOW + SMALL, .room = SMALL};
    const uint8_t *h = look(d, t->w, 0, 8);
    bool ok = h && (!memcmp(h, "caff", 4) ? open_caf : open_mp4)(d, info, t);
    if (!ok && !d->error[0]) snprintf(d->error, sizeof(d->error), "No playable track in this file");
    return ok;
}

uint32_t track_average(decoder_t *d, track_t *t)
{
    if (t->fixed) return t->fixed;
    if (t->parts || t->size_bytes != 4) return t->packets ? t->audio / t->packets : 0;
    enum { SPOTS = 8, EACH = 512 };
    uint64_t sum = 0;
    uint32_t count = 0, spots = t->packets > SPOTS * EACH ? SPOTS : (t->packets + EACH - 1) / EACH;
    for (uint32_t i = 0; i < spots; i++)
    {
        uint32_t from = t->packets > SPOTS * EACH ? (t->packets - EACH) / (SPOTS - 1) * i : EACH * i;
        for (uint32_t k = from; k < from + EACH && k < t->packets; k++, count++)
        {
            const uint8_t *p = look(d, t->w, t->sizes + 4 * k, 4);
            if (!p) return 0;
            sum += be32(p);
        }
    }
    return count ? (uint32_t)(sum / count) : 0;
}

void track_close(track_t *t)
{
    free(t->part);
    free(t->memory);
}

static bool load_run(decoder_t *d, track_t *t, uint32_t packet)
{
    if (!t->parts)
    {
        if (!chunk_run(d, t, packet)) return false;
    }
    else
    {
        uint32_t lo = 0, hi = t->parts;
        while (hi - lo > 1)
        {
            uint32_t mid = (lo + hi) / 2;
            if (t->part[mid].first <= packet) lo = mid; else hi = mid;
        }
        t->now = t->part[lo];
    }
    t->next = t->now.first;
    t->at = t->now.data;
    t->size_at = t->now.sizes;
    return packet - t->now.first < t->now.count;
}

bool track_find(decoder_t *d, track_t *t, uint32_t packet, uint32_t *at, uint32_t *bytes)
{
    if (packet >= t->packets) return false;
    const run_t *r = &t->now;
    if ((packet - r->first >= r->count || packet < t->next) && !load_run(d, t, packet)) return false;
    if (r->fixed)
    {
        *at = t->at + (packet - t->next) * r->fixed;
        *bytes = r->fixed;
        t->next = packet + 1;
        t->at = *at + r->fixed;
        return true;
    }
    while (true)
    {
        uint32_t n = 0;
        if (r->width)
        {
            const uint8_t *p = look(d, t->w, t->size_at, r->width);
            if (!p) return false;
            for (unsigned i = 0; i < r->width; i++) n = n << 8 | p[i];
            t->size_at += r->stride;
        }
        else
        {
            n = read_varint(d, t, &t->size_at);
            if (r->stride) read_varint(d, t, &t->size_at);
        }
        *at = t->at;
        t->at += n;
        if (t->next++ == packet)
        {
            *bytes = n;
            return true;
        }
        if (!(t->next & 4095) && !decoder_continue()) return false;
    }
}
