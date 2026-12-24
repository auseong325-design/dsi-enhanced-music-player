// Ogg files: Vorbis, Opus and FLAC streams, with other streams next to them and
// chains of several streams. Seeking bisects on the page positions.
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "flac_config.h"
#include "opus_state.h"
#include "tags.h"
#include "vorbis.h"

enum { MAX_LINKS = 128, TAIL = 65536 + 512, NO_PACKET = -1 };
// Speech modes of Opus take 400 ms until a decoder agrees with one that ran from the start.
enum { OPUS_PREROLL = 19200, CELT_PREROLL = 9600, OPUS_FRAMES = 5760, VORBIS_PREROLL = 8192 };
#define NONE UINT32_MAX
typedef enum { VORBIS, OPUS, FLAC } codec_t;

typedef struct {
    uint32_t at, body, end, serial, number;
    int64_t granule;            // Position after the last packet that ends here, -1 if none does
    uint8_t flags, count;       // flags 1: starts inside a packet, 2: first page, 4: last page
    uint8_t lace[255];
} page_t;

typedef struct {
    uint32_t at, end, serial;   // First header page, and the end of the link in the file
    uint32_t audio;             // First page with audio
    uint64_t first, frames;     // Position in the whole file, and length
    int64_t base;               // Page position of the first decoded sample
    uint32_t skip;              // Decoded samples before the first audible one
} link_t;

typedef struct {
    codec_t codec;
    int rate;
    uint8_t channels;
    vorbis_t *vorbis;
    opus_state_t *opus;
    drflac *flac;
    link_t *link;
    unsigned links, current;
    // Read position: the page, the next segment in it, and the bytes left in
    // the stretch of the packet that lies in this page.
    page_t page;
    unsigned segment;
    uint32_t left, from;
    bool open, more;            // Inside a packet, which goes on after this stretch
    bool ended;
    bool broken;                // The headers of the current link could not be read
    uint32_t skip_bytes;        // FLAC: mapping header before the native stream
    uint8_t *packet;            // Assembled packet
    uint32_t room;
    int64_t at;                 // Decode position in the link, relative to base
    int64_t wanted;             // First position that is still to be heard
    int64_t skim;               // Packets up to here are counted, not decoded
    void *pcm;                  // Decoded frames that did not fit
    uint32_t have, used, room_frames;
    uint8_t header[64];
} ogg_t;

static bool read_page(decoder_t *d, uint32_t at, page_t *p)
{
    uint8_t h[27];
    if (at + 27 > (uint32_t)d->file_size || dio_seek(d, at, SEEK_SET) || dio_read(d, h, 27) != 27 ||
        memcmp(h, "OggS", 5) || h[5] > 7) return false;
    p->at = at;
    p->flags = h[5];
    p->granule = (int64_t)le64(h + 6);
    p->serial = le32(h + 14);
    p->number = le32(h + 18);
    p->count = h[26];
    if (dio_read(d, p->lace, p->count) != p->count) return false;
    p->body = at + 27 + p->count;
    p->end = p->body;
    for (unsigned i = 0; i < p->count; i++) p->end += p->lace[i];
    return p->end <= (uint32_t)d->file_size;
}

// The first page that starts in [at, limit).
static bool find_page(decoder_t *d, uint32_t at, uint32_t limit, page_t *p)
{
    uint8_t part[512];
    if (limit > (uint32_t)d->file_size) limit = d->file_size;
    if (at < limit && read_page(d, at, p)) return true;
    while (at + 27 < limit)
    {
        uint32_t n = d->file_size - at < sizeof(part) ? d->file_size - at : sizeof(part);
        if (dio_seek(d, at, SEEK_SET) || dio_read(d, part, n) != n) return false;
        for (uint32_t i = 0; i + 4 <= n && at + i < limit; i++)
        {
            const uint8_t *hit = memchr(part + i, 'O', n - i);
            if (!hit) break;
            i = hit - part;
            if (i + 4 <= n && at + i < limit && !memcmp(hit, "OggS", 4) && read_page(d, at + i, p)) return true;
        }
        at += n - 3;
        if (!decoder_continue()) return false;
    }
    return false;
}

// The next page of a stream in [at, limit). positioned: only pages where a packet ends.
static bool stream_page(decoder_t *d, uint32_t at, uint32_t limit, uint32_t serial, bool positioned, page_t *p)
{
    while (find_page(d, at, limit, p))
    {
        if (p->serial == serial && (!positioned || p->granule >= 0)) return true;
        at = p->end;
    }
    return false;
}

// The last page of a stream before limit where a packet ends.
static bool last_page(decoder_t *d, uint32_t from, uint32_t limit, uint32_t serial, page_t *out)
{
    page_t *p = malloc(sizeof(*p));
    bool found = false;
    for (uint32_t top = limit, low; p && !found && top > from; top = low)
    {
        low = top - from > TAIL ? top - TAIL : from;
        for (uint32_t at = low; stream_page(d, at, top, serial, true, p); at = p->end)
        {
            *out = *p;
            found = true;
        }
        if (!decoder_continue()) break;
    }
    free(p);
    return found;
}

// Moves the read position to the start of a page.
static void rewind_to(ogg_t *o, uint32_t at)
{
    o->page.end = at;
    o->page.count = o->segment = 0;
    o->left = 0;
    o->open = o->more = o->ended = false;
}

// Goes to the next stretch of packet data. fresh: the start of a new packet.
// False at the end of the packet, or for a fresh one at the end of the link.
static bool stretch(decoder_t *d, bool fresh)
{
    ogg_t *o = d->priv;
    const link_t *l = &o->link[o->current];
    if (!fresh && !o->more) return false;
    bool inside = !fresh;
    for (;;)
    {
        while (o->segment == o->page.count)
        {
            uint32_t number = o->page.number;
            bool known = o->page.count;
            if (o->ended || !stream_page(d, o->page.end, l->end, l->serial, false, &o->page))
            {
                o->ended = true;
                o->page.count = o->segment = 0;
                o->open = o->more = false;
                return false;
            }
            o->segment = 0;
            o->from = o->page.body;
            bool gap = known && o->page.number != number + 1, goes_on = o->page.flags & 1;
            if (gap && known) decoder_bad_frames++;
            if (inside && (!goes_on || gap))        // The rest of the packet is lost
            {
                o->open = o->more = false;
                return false;
            }
            if (!inside && goes_on)                 // Skip to the first packet that starts here
                while (o->segment < o->page.count)
                {
                    uint8_t n = o->page.lace[o->segment++];
                    o->from += n;
                    if (n < 255) break;
                }
        }
        uint32_t n = 0;
        uint8_t last = 255;
        while (o->segment < o->page.count && last == 255) n += last = o->page.lace[o->segment++];
        o->left = n;
        o->more = last == 255;
        o->open = true;
        uint32_t from = o->from;
        o->from += n;
        if (dio_seek(d, from, SEEK_SET)) return false;
        if (n || !o->more) return true;
        inside = true;
    }
}

static void next_packet(decoder_t *d)
{
    ogg_t *o = d->priv;
    while (o->open && o->more) if (!stretch(d, false)) break;
    o->open = o->more = false;
    o->left = 0;
}

// Reads on in the current packet. dst NULL skips.
static uint32_t packet_read(decoder_t *d, void *dst, uint32_t n)
{
    ogg_t *o = d->priv;
    uint32_t done = 0;
    while (done < n && o->open)
    {
        if (!o->left && !stretch(d, false))
        {
            o->open = false;
            break;
        }
        uint32_t k = n - done < o->left ? n - done : o->left;
        if (dst ? dio_read(d, (uint8_t *)dst + done, k) != k : dio_seek(d, k, SEEK_CUR) != 0)
        {
            o->open = false;
            break;
        }
        o->left -= k;
        done += k;
    }
    return done;
}

// Assembles the next packet with zero padding. Returns its size, or NO_PACKET at the
// end of the link. *granule: the page position if the packet is the last to end there.
static int load_packet(decoder_t *d, int64_t *granule)
{
    ogg_t *o = d->priv;
    for (;;)
    {
        next_packet(d);
        if (!stretch(d, true)) return NO_PACKET;
        uint32_t n = 0;
        bool whole = true;
        for (;;)
        {
            if (n + o->left > o->room) whole = false;
            else if (dio_read(d, o->packet + n, o->left) != o->left)
            {
                o->ended = true;
                return NO_PACKET;
            }
            else n += o->left;
            o->left = 0;
            if (!o->more) break;
            if (!stretch(d, false))
            {
                whole = false;
                break;
            }
        }
        o->open = false;
        if (!whole)
        {
            decoder_bad_frames++;
            continue;
        }
        memset(o->packet + n, 0, VORBIS_PAD);
        // Another packet ends on this page if any later segment is short.
        *granule = o->page.granule;
        for (unsigned i = o->segment; i < o->page.count; i++)
            if (o->page.lace[i] < 255) *granule = -1;
        return n;
    }
}

static bool fail(decoder_t *d, const char *text)
{
    if (!d->error[0]) snprintf(d->error, sizeof(d->error), "%s", text);
    return false;
}

static bool memory(decoder_t *d) { return fail(d, "Out of memory"); }

// Comments run through a small buffer: pictures are far larger than that.
static void read_comments(decoder_t *d, track_info_t *info)
{
    ogg_t *o = d->priv;
    uint8_t word[4], *text = o->packet;
    if (packet_read(d, word, 4) != 4) return;
    uint32_t n = le32(word);
    if (packet_read(d, NULL, n) != n || packet_read(d, word, 4) != 4) return;
    for (uint32_t i = 0, count = le32(word); i < count && i < 512; i++)
    {
        if (packet_read(d, word, 4) != 4) return;
        n = le32(word);
        uint32_t take = n < 1024 ? n : 1024;
        if (take > 23 && packet_read(d, text, 23) == 23)
        {
            if (!strncasecmp((char *)text, "METADATA_BLOCK_PICTURE=", 23))
            {
                // Base64 of a FLAC picture block. The image follows its fields.
                if (!info->art_size && o->left)
                {
                    info->art_page = o->page.at;
                    info->art_offset = dio_tell(d);
                    info->art_size = n - 23;
                    info->art_coding = ART_OGG_BASE64;
                }
                if (packet_read(d, NULL, n - 23) != n - 23) return;
                continue;
            }
            if (packet_read(d, text + 23, take - 23) != take - 23) return;
        }
        else if (packet_read(d, text, take) != take) return;
        if (packet_read(d, NULL, n - take) != n - take) return;
        text[take] = 0;
        unsigned gain = !strncasecmp((char *)text, "R128_TRACK_GAIN=", 16) ? RG_TRACK :
                        !strncasecmp((char *)text, "R128_ALBUM_GAIN=", 16) ? RG_ALBUM : 0;
        if (gain && take > 16)
        {
            // 1/256 dB against -23 LUFS. ReplayGain aims 5 dB higher.
            long v = strtol((char *)text + 16, NULL, 10);
            if (v < -32768 || v > 32767) continue;
            int db = (int)(v * 100 / 256) + 500;
            info->tags.rg.flags |= gain;
            if (gain == RG_TRACK) info->tags.rg.track_db100 = db;
            else info->tags.rg.album_db100 = db;
        }
        else format_comment(info, text, take);
    }
}

// The codec of a stream from its first packet, or -1.
static int identify(decoder_t *d, const page_t *p, uint8_t *head)
{
    unsigned n = p->count && p->lace[0] < 64 ? p->lace[0] : 0;
    if (n < 19 || dio_seek(d, p->body, SEEK_SET) || dio_read(d, head, n) != n) return -1;
    if (!memcmp(head, "\1vorbis", 7) && n >= 30) return VORBIS;
    if (!memcmp(head, "OpusHead", 8)) return OPUS;
    if (!memcmp(head, "\x7f" "FLAC\1", 6) && n >= 51 && !memcmp(head + 9, "fLaC", 4)) return FLAC;
    return -1;
}

// The streams that begin at an offset: the first one with a known codec.
static int first_stream(decoder_t *d, uint32_t at, link_t *l, uint8_t *head)
{
    ogg_t *o = d->priv;
    int codec = -1;
    l->at = at;
    if (!l->end) l->end = d->file_size;
    for (unsigned i = 0; i < 32 && find_page(d, at, at + (i ? 1 : 65536), &o->page) && o->page.flags & 2; i++)
    {
        uint8_t h[64];
        int found = codec < 0 ? identify(d, &o->page, h) : -1;
        if (found >= 0)
        {
            codec = found;
            l->serial = o->page.serial;
            memcpy(head, h, sizeof(h));
        }
        at = o->page.end;
    }
    return codec;
}

static unsigned packet_frames(ogg_t *o, const uint8_t *p, int n, unsigned *before)
{
    if (o->codec == OPUS) return opus_state_frames(p, n);
    unsigned now = n > 0 ? vorbis_block(o->vorbis, p[0]) : 0, last = *before;
    if (!now) return 0;
    *before = now;
    return last ? last / 4 + now / 4 : 0;
}

// Reads the headers of the current link and opens the codec. info: only for the first.
static bool start_link(decoder_t *d, track_info_t *info)
{
    ogg_t *o = d->priv;
    link_t *l = &o->link[o->current];
    const uint8_t *h = o->header;
    int64_t granule;
    rewind_to(o, l->at);
    if (load_packet(d, &granule) < 19) return fail(d, "Damaged Ogg header");
    if (o->codec == FLAC)
    {
        // Every header packet is a native metadata block.
        const uint8_t *s = h + 17;
        o->rate = s[10] << 12 | s[11] << 4 | s[12] >> 4;
        o->channels = s[12] >> 1 & 7 ? 2 : 1;       // More are mixed
        if (info)
        {
            info->bits = (s[12] & 1) << 4 | s[13] >> 4;
            info->bits++;
            for (unsigned i = 0; i < 64; i++)
            {
                uint8_t b[4];
                next_packet(d);
                if (!stretch(d, true) || packet_read(d, b, 4) != 4 || b[0] == 255) break;
                uint32_t n = b[1] << 16 | b[2] << 8 | b[3];
                if ((b[0] & 127) == 4) read_comments(d, info);
                else if ((b[0] & 127) == 6 && n >= 32 && !info->art_size && o->left)
                {
                    info->art_page = o->page.at;
                    info->art_offset = dio_tell(d);
                    info->art_size = n;
                    info->art_coding = ART_OGG;
                }
                if (b[0] & 128) break;
            }
            next_packet(d);
        }
    }
    else
    {
        o->channels = o->codec == VORBIS ? h[11] : h[9];
        o->rate = o->codec == VORBIS ? (int)le32(h + 12) : 48000;
        unsigned mark = o->codec == VORBIS ? 7 : 8;
        next_packet(d);
        if (!stretch(d, true) || packet_read(d, o->packet, mark) != mark ||
            memcmp(o->packet, o->codec == VORBIS ? "\3vorbis" : "OpusTags", mark)) return fail(d, "Damaged Ogg header");
        if (info) read_comments(d, info);
        if (o->codec == OPUS)
        {
            l->skip = le16(h + 10);
            if (!HAVE_OPUS) return fail(d, "Unusual Opus file");
            // Family 1 can still be plain stereo.
            if (h[8] > 15 || !o->channels || o->channels > 2 || (h[18] && (h[18] != 1 || h[19] != 1)))
                return fail(d, o->channels > 2 ? "Opus with more than two channels not supported" : "Damaged Opus header");
        }
        else if (!d->probing)
        {
            next_packet(d);
            if (!stretch(d, true)) return fail(d, "Damaged Vorbis header");
            uint32_t n = 0, room = 0;
            uint8_t *setup = NULL;
            vorbis_close(o->vorbis);
            o->vorbis = NULL;
            do
            {
                if (!setup || n + o->left > room)
                {
                    room = n + o->left + (n ? 16384 : 0);
                    uint8_t *more = room < 1 << 20 ? realloc(setup, room + VORBIS_PAD) : NULL;
                    if (!more)
                    {
                        free(setup);
                        return memory(d);
                    }
                    setup = more;
                }
                uint32_t k = o->left;
                if (packet_read(d, setup + n, k) != k) break;
                n += k;
            } while (o->more && stretch(d, false));
            const char *error;
            memset(setup + n, 0, VORBIS_PAD);
            o->vorbis = vorbis_open(h, setup, n, &error);
            free(setup);
            if (!o->vorbis) return fail(d, error);
            o->channels = vorbis_channels(o->vorbis);
            if (o->room_frames && vorbis_max_frames(o->vorbis) > o->room_frames) return fail(d, "Damaged Vorbis header");
        }
        else if (o->channels > 2) o->channels = 2;
        if (o->codec == OPUS && !d->probing && !o->opus &&
            !(o->opus = opus_state_open(o->channels))) return memory(d);
        if (o->opus) opus_state_gain(o->opus, (int16_t)le16(h + 16));
        next_packet(d);
    }
    // The first page with audio. Its position less its packets is where the decoder starts.
    if (!stretch(d, true)) return fail(d, "No audio in this file");
    l->audio = o->page.at;
    l->base = 0;
    if (o->codec != FLAC && !d->probing)
    {
        unsigned before = 0;
        int64_t sum = 0;
        rewind_to(o, l->audio);
        for (int n = 0; n < 4096; n++)
        {
            int bytes = load_packet(d, &granule);
            if (bytes == NO_PACKET) break;
            sum += packet_frames(o, o->packet, bytes, &before);
            if (granule < 0) continue;
            // A short last page only says where to stop.
            if (!(o->page.flags & 4) || granule > sum) l->base = granule - sum;
            break;
        }
        if (l->base < 0) l->skip -= l->base, l->base = 0;
    }
    return true;
}

// Finds the links of a chained file, with a bisection for each boundary.
static bool find_links(decoder_t *d)
{
    ogg_t *o = d->priv;
    page_t *p = malloc(sizeof(*p));
    if (!p) return memory(d);
    link_t *l = o->link;
    uint32_t size = d->file_size;
    l->end = size;
    uint32_t low = size > TAIL ? size - TAIL : 0, last = l->serial;
    if (low < l->at) low = l->at;
    for (uint32_t at = low; find_page(d, at, size, p); at = p->end) last = p->serial;
    // Another serial number at the end can be a stream next to ours.
    page_t *q = &o->page;
    if (last != l->serial && !last_page(d, low, size, l->serial, q) && !d->probing)
        while (o->links < MAX_LINKS)
        {
            uint32_t lo = l->at, hi = size;         // lo: a page of this link, hi: beyond it
            while (hi - lo > 4096)
            {
                uint32_t mid = lo + (hi - lo) / 2;
                if (find_page(d, mid, hi, p) && p->serial == l->serial) lo = p->at;
                else hi = mid;
                if (!decoder_continue()) break;
            }
            uint32_t at = lo;
            while (find_page(d, at, size, p) && !(p->flags & 2 && p->at > lo)) at = p->end;
            l->end = p->flags & 2 && p->at > lo ? p->at : size;
            if (l->end == size || o->links == MAX_LINKS) break;
            uint8_t head[64];
            link_t *n = l + 1;
            if (first_stream(d, l->end, n, head) != (int)o->codec) break;
            n->end = size;
            o->links++;
            l = n;
            if (last == l->serial) break;
        }
    free(p);
    return true;
}

static bool enter(decoder_t *d, unsigned index, track_info_t *info)
{
    ogg_t *o = d->priv;
    link_t *l = &o->link[index];
    o->current = index;
    uint8_t head[64];
    o->broken = true;
    rewind_to(o, l->at);
    if (first_stream(d, l->at, l, head) != (int)o->codec) return fail(d, "Damaged Ogg stream");
    memcpy(o->header, head, sizeof(head));
    o->broken = !start_link(d, info);
    return !o->broken;
}

static size_t flac_input(void *user, void *buf, size_t bytes)
{
    decoder_t *d = user;
    ogg_t *o = d->priv;
    size_t done = 0;
    while (done < bytes)
    {
        if (!o->open && !stretch(d, true)) break;
        if (o->skip_bytes)
        {
            packet_read(d, NULL, o->skip_bytes);
            o->skip_bytes = 0;
        }
        uint32_t n = packet_read(d, (uint8_t *)buf + done, bytes - done);
        done += n;
        if (!o->left && !o->more) o->open = false;
    }
    return done;
}

static drflac_bool32 flac_skip(void *user, int offset, drflac_seek_origin origin)
{
    decoder_t *d = user;
    ogg_t *o = d->priv;
    if (origin == DRFLAC_SEEK_SET)
    {
        if (offset) return DRFLAC_FALSE;
        rewind_to(o, o->link->at);
        o->skip_bytes = 9;
        return DRFLAC_TRUE;
    }
    if (origin != DRFLAC_SEEK_CUR || offset < 0) return DRFLAC_FALSE;
    while (offset)
    {
        if (!o->open && !stretch(d, true)) return DRFLAC_FALSE;
        offset -= packet_read(d, NULL, offset);
        if (!o->left && !o->more) o->open = false;
    }
    return DRFLAC_TRUE;
}

extern const decoder_ops_t ogg_opus_ops, ogg_flac_ops, ogg_flac16_ops;

static bool ogg_open(decoder_t *d, track_info_t *info)
{
    ogg_t *o = d->priv = calloc(1, sizeof(*o));
    if (!o || !(o->link = calloc(d->probing ? 1 : MAX_LINKS, sizeof(link_t)))) return memory(d);
    o->room = d->probing ? 1100 : 65536;
    o->packet = malloc(o->room + VORBIS_PAD);
    if (!o->packet) return memory(d);
    o->links = 1;
    int codec = first_stream(d, 0, o->link, o->header);
    if (codec < 0) return fail(d, "No Vorbis, Opus or FLAC stream");
    o->codec = codec;
    link_t *l = o->link;
    if (!start_link(d, info) || !find_links(d)) return false;
    if (codec == VORBIS) info->bits = 24;
    else if (codec == OPUS) info->bits = 16;
    static const char *const names[] = {"VORBIS", "OPUS", "FLAC"};
    strcpy(info->codec, names[codec]);
    info->rate = o->rate;
    info->channels = o->channels;
    info->gapless = true;
    int channels = o->channels, rate = o->rate;
    uint64_t total = 0;
    for (unsigned i = 0; i < o->links; i++, l++)
    {
        // Later links need their own start position. They must sound like the first.
        if (i && (!enter(d, i, NULL) || o->channels != channels || o->rate != rate))
        {
            d->error[0] = 0;
            o->links = i;
            break;
        }
        page_t *p = &o->page;
        int64_t end = last_page(d, l->audio, l->end, l->serial, p) ? p->granule - l->base - l->skip : 0;
        l->frames = end > 0 ? end : 0;
        l->first = total;
        total += l->frames;
    }
    info->total_frames = total;
    info->kbps = total ? (int)((uint64_t)(o->link[o->links - 1].end - o->link->audio) * o->rate / total / 125) : 0;
    info->vbr = codec != FLAC;
    if (!total) return fail(d, "No audio in this file");
    if (d->probing) return true;
    if ((o->current || o->broken) && !enter(d, 0, NULL)) return false;
    l = o->link;
    if (codec == FLAC)
    {
        flac_skip(d, 0, DRFLAC_SEEK_SET);
        o->flac = drflac_open(flac_input, flac_skip, NULL, d, NULL);
        if (!o->flac) return fail(d, "Damaged FLAC stream");
        d->ops = info->bits <= 16 && o->flac->channels <= 2 ? &ogg_flac16_ops : &ogg_flac_ops;
        return true;
    }
    o->room_frames = codec == VORBIS ? vorbis_max_frames(o->vorbis) : OPUS_FRAMES;
    o->pcm = malloc(o->room_frames * channels * (codec == VORBIS ? 4 : 2));
    if (!o->pcm) return memory(d);
    if (codec == OPUS) d->ops = &ogg_opus_ops;
    rewind_to(o, l->audio);
    o->wanted = l->skip;
    o->skim = -OPUS_PREROLL;
    return true;
}

static void ogg_close(decoder_t *d)
{
    ogg_t *o = d->priv;
    vorbis_close(o->vorbis);
    if (o->opus) opus_state_close(o->opus);
    if (o->flac) drflac_close(o->flac);
    free(o->packet);
    free(o->link);
    free(o->pcm);
    free(o);
}

// Decodes the next packet into out. Returns the frames, 0 is possible. NO_PACKET: end.
static int decode_packet(decoder_t *d, void *out)
{
    ogg_t *o = d->priv;
    int64_t granule;
    int bytes, n;
    for (;;)
    {
        bytes = load_packet(d, &granule);
        if (bytes == NO_PACKET) return bytes;
        int64_t skim = o->skim;
        if (o->codec == OPUS && o->packet[0] >= 0x80) skim += OPUS_PREROLL - CELT_PREROLL;
        if (o->at >= skim) break;
        unsigned frames = o->codec == VORBIS ? vorbis_frames(o->vorbis, o->packet[0]) : opus_state_frames(o->packet, bytes);
        if (!frames || o->at + frames > skim) break;
        if (o->codec == VORBIS) vorbis_skip(o->vorbis, o->packet[0]);
        o->at += frames;
        if (granule >= 0 && granule - o->link[o->current].base > o->at) o->at = granule - o->link[o->current].base;
    }
    n = o->codec == VORBIS ? vorbis_decode(o->vorbis, o->packet, bytes, out) :
                             opus_state_decode(o->opus, o->packet, bytes, out, OPUS_FRAMES);
    if (n < 0)
    {
        decoder_bad_frames++;
        n = 0;
    }
    o->at += n;
    int64_t position = granule - o->link[o->current].base;
    if (granule >= 0 && position > o->at) o->at = position;     // Pages are missing
    return n;
}

// Moves to a position in the current link.
static void locate(decoder_t *d, uint64_t frame)
{
    ogg_t *o = d->priv;
    const link_t *l = &o->link[o->current];
    o->wanted = (int64_t)frame + l->skip;
    int64_t start = o->wanted - (o->codec == OPUS ? OPUS_PREROLL : 0);
    o->skim = o->codec == OPUS ? start : start - VORBIS_PREROLL;
    uint32_t lo = l->audio, hi = l->end, best = NONE;
    int64_t low = 0, high = (int64_t)l->frames + l->skip, before = 0;
    page_t *p = &o->page;
    // Guess from the byte rate, and halve when the guesses do not close in.
    for (int i = 0; hi - lo > 8192 && i < 40; i++)
    {
        uint32_t span = hi - lo, at = lo + span / 2;
        if (i < 8 && high > low && start >= low && start < high)
        {
            uint32_t guess = (uint32_t)((uint64_t)(start - low) * span / (uint64_t)(high - low));
            at = lo + (guess > 6000 ? guess - 6000 : 0);
        }
        if (at >= hi) at = hi - 1;
        if (!stream_page(d, at, hi, l->serial, true, p))
        {
            if (hi == at) break;
            hi = at;
            continue;
        }
        int64_t position = p->granule - l->base;
        if (position <= start)
        {
            best = p->at;
            before = low = position;
            lo = p->end;
        }
        else
        {
            hi = at > lo ? at : lo;
            high = position;
        }
    }
    for (uint32_t at = lo; stream_page(d, at, l->end, l->serial, true, p) && p->granule - l->base <= start; at = p->end)
    {
        best = p->at;
        before = p->granule - l->base;
    }
    o->have = o->used = 0;
    if (o->vorbis) vorbis_restart(o->vorbis);
    if (o->opus) opus_state_restart(o->opus);
    if (best == NONE)
    {
        rewind_to(o, l->audio);
        o->at = 0;
        return;
    }
    // Go on behind the last packet that ends on this page. It sets up the Vorbis overlap.
    rewind_to(o, best);
    int64_t granule = -1;
    int bytes;
    do bytes = load_packet(d, &granule); while (bytes != NO_PACKET && granule < 0);
    if (bytes != NO_PACKET && o->codec == VORBIS) vorbis_decode(o->vorbis, o->packet, bytes, o->pcm);
    o->at = before;
}

static int read_frames(decoder_t *d, void *out, int max, unsigned width)
{
    ogg_t *o = d->priv;
    width *= o->channels;
    while (!o->broken)
    {
        const link_t *l = &o->link[o->current];
        int64_t end = (int64_t)l->frames + l->skip;
        if (o->used < o->have)
        {
            uint32_t n = o->have - o->used;
            if (n > (uint32_t)max) n = max;
            memcpy(out, (uint8_t *)o->pcm + o->used * width, n * width);
            o->used += n;
            o->wanted += n;
            return n;
        }
        int n = NO_PACKET;
        bool direct = false;
        if (o->wanted < end)
        {
            direct = (uint32_t)max >= o->room_frames && o->at >= o->wanted;
            n = decode_packet(d, direct ? out : o->pcm);
        }
        if (n == NO_PACKET)
        {
            if (o->current + 1 >= o->links || !enter(d, o->current + 1, NULL)) return 0;
            l = &o->link[o->current];
            if (o->opus) opus_state_restart(o->opus);
            rewind_to(o, l->audio);
            o->at = 0;
            o->skim = -OPUS_PREROLL;
            o->wanted = l->skip;
            continue;
        }
        if (o->at > end) n -= (int)(o->at - end < n ? o->at - end : n);
        if (direct)
        {
            if (!n) continue;
            o->wanted += n;
            return n;
        }
        int64_t from = o->at > end ? end - n : o->at - n;
        o->have = n;
        o->used = from >= o->wanted ? 0 : o->wanted - from < n ? (uint32_t)(o->wanted - from) : (uint32_t)n;
        if (from > o->wanted) o->wanted = from;     // Lost packets
    }
    return 0;
}

static uint64_t ogg_seek(decoder_t *d, uint64_t frame)
{
    ogg_t *o = d->priv;
    const link_t *last = &o->link[o->links - 1];
    if (frame > last->first + last->frames) frame = last->first + last->frames;
    unsigned i = o->links - 1;
    while (i && o->link[i].first > frame) i--;
    if ((i != o->current || o->broken) && !enter(d, i, NULL)) return frame;
    locate(d, frame - o->link[i].first);
    return frame;
}

static int vorbis_read(decoder_t *d, int32_t *out, int max) { return read_frames(d, out, max, 4); }
static int opus_read(decoder_t *d, int16_t *out, int max) { return read_frames(d, out, max, 2); }

static int flac_read(decoder_t *d, int32_t *out, int max)
{
    drflac *f = ((ogg_t *)d->priv)->flac;
    return f->channels > 2 ? flac_mixed(f, 0, out, max) : (int)drflac_read_pcm_frames_s32(f, max, (drflac_int32 *)out);
}

static int flac_read16(decoder_t *d, int16_t *out, int max)
{
    return (int)drflac_read_pcm_frames_s16(((ogg_t *)d->priv)->flac, max, (drflac_int16 *)out);
}

static uint64_t flac_seek(decoder_t *d, uint64_t frame)
{
    ogg_t *o = d->priv;
    if (frame > o->link->frames) frame = o->link->frames;
    o->codec = FLAC;
    locate(d, frame);
    flac_restart(o->flac, o->at);
    // Decode up to the target. A page holds a few frames at most.
    if (o->flac->currentPCMFrame < frame)
        drflac_read_pcm_frames_s32(o->flac, frame - o->flac->currentPCMFrame, NULL);
    return o->flac->currentPCMFrame;
}

const decoder_ops_t ogg_ops = {.open = ogg_open, .read = vorbis_read, .seek = ogg_seek, .close = ogg_close, .probe = ogg_open};
const decoder_ops_t ogg_opus_ops = {.open = ogg_open, .seek = ogg_seek, .close = ogg_close, .read16 = opus_read, .probe = ogg_open};
const decoder_ops_t ogg_flac_ops = {.open = ogg_open, .read = flac_read, .seek = flac_seek, .close = ogg_close, .probe = ogg_open};
const decoder_ops_t ogg_flac16_ops = {.open = ogg_open, .read = flac_read, .seek = flac_seek, .close = ogg_close, .read16 = flac_read16, .probe = ogg_open};
