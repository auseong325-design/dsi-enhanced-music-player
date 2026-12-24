// Tag helpers for the added decoders. One reader runs at a time on ARM9, so
// the text scratch stays in main memory instead of the DTCM stack.
#include <string.h>
#include <strings.h>
#include "tags.h"

enum { TEXT = 1024 };
static uint8_t scratch[TEXT + 4];

extern const uint8_t sjis_row[128];
extern const uint16_t sjis_table[][188];

static bool is_utf8(const uint8_t *p, uint32_t n)
{
    for (uint32_t i = 0; i < n;)
    {
        unsigned c = p[i++], more = c < 0x80 ? 0 : c >= 0xc2 && c < 0xe0 ? 1 :
                     (c & 0xf0) == 0xe0 ? 2 : c >= 0xf0 && c < 0xf5 ? 3 : 4;
        if (more == 4 || i + more > n) return false;
        while (more--) if ((p[i++] & 0xc0) != 0x80) return false;
    }
    return true;
}

static uint32_t from_sjis(uint8_t *out, uint32_t cap, const uint8_t *p, uint32_t n)
{
    uint32_t used = 0;
    for (uint32_t i = 0; i < n && used + 3 <= cap; i++)
    {
        uint32_t c = p[i];
        if (c >= 0xa1 && c <= 0xdf) c += 0xff61 - 0xa1;
        else if (c >= 0x80)
        {
            unsigned row = sjis_row[c - 0x80], b = i + 1 < n ? p[i+1] : 0;
            c = '?';
            if (row && b >= 0x40 && b <= 0xfc && b != 0x7f)
            {
                i++;
                c = sjis_table[row - 1][b - 0x40 - (b > 0x7f)];
                if (!c) c = '?';
            }
        }
        if (c < 0x80) out[used++] = c;
        else if (c < 0x800)
        {
            out[used++] = 0xc0 | c >> 6;
            out[used++] = 0x80 | (c & 63);
        }
        else
        {
            out[used++] = 0xe0 | c >> 12;
            out[used++] = 0x80 | (c >> 6 & 63);
            out[used++] = 0x80 | (c & 63);
        }
    }
    return used;
}

void format_tag(track_info_t *info, const char *key, int encoding, const void *text, uint32_t n)
{
    const uint8_t *p = text;
    if (encoding != TEXT_UTF16 && encoding != TEXT_UTF16BE)
    {
        const uint8_t *end = memchr(p, 0, n);
        if (end) n = end - p;
        while (n && p[n-1] == ' ') n--;
    }
    if (!n) return;
    if (encoding == TEXT_SJIS && !is_utf8(p, n))
    {
        n = from_sjis(scratch + 1, TEXT, p, n);
        encoding = TEXT_UTF8;
    }
    else
    {
        if (n > TEXT) n = TEXT;
        memmove(scratch + 1, p, n);
        if (encoding == TEXT_SJIS) encoding = TEXT_UTF8;
    }
    scratch[0] = encoding;
    decoder_parse_tag(info, key, scratch, n + 1);
}

void format_comment(track_info_t *info, const uint8_t *text, uint32_t n)
{
    if (n) decoder_parse_tag(info, "", text, n > TEXT ? TEXT : n);
}

void format_comments(decoder_t *d, track_info_t *info, uint32_t left)
{
    uint8_t word[4];
    if (left < 8 || dio_read(d, word, 4) != 4) return;
    uint32_t n = le32(word);
    if (n > left - 8 || dio_seek(d, n, SEEK_CUR) || dio_read(d, word, 4) != 4) return;
    left -= n + 8;
    for (uint32_t i = 0, count = le32(word); i < count && i < 512 && left >= 4; i++)
    {
        if (dio_read(d, word, 4) != 4) return;
        n = le32(word);
        left -= 4;
        if (n > left) return;
        uint32_t take = n < TEXT ? n : TEXT;
        if (dio_read(d, scratch, take) != take || dio_seek(d, n - take, SEEK_CUR)) return;
        format_comment(info, scratch, take);
        left -= n;
    }
}

// APEv2: a footer, and items counted back from it.
static void read_ape(decoder_t *d, track_info_t *info, long *audio_end)
{
    uint8_t h[32];
    long at = *audio_end - 32;
    if (at < 0 || dio_seek(d, at, SEEK_SET) || dio_read(d, h, 32) != 32 ||
        memcmp(h, "APETAGEX", 8)) return;
    uint32_t size = le32(h + 12), count = le32(h + 16), flags = le32(h + 20);
    long whole = (long)size + (flags & 0x80000000u ? 32 : 0);
    if (size < 32 || size > 0x1000000 || whole > *audio_end) return;
    long pos = *audio_end - (long)size;
    *audio_end -= whole;
    for (uint32_t i = 0; i < count && i < 256 && pos + 9 < at; i++)
    {
        char key[33];
        if (dio_seek(d, pos, SEEK_SET) || dio_read(d, h, 8) != 8) return;
        uint32_t n = le32(h), kind = le32(h + 4) >> 1 & 3, used = 0;
        while (used < 32 && dio_read(d, key + used, 1) == 1 && key[used]) used++;
        if (used == 32) return;
        key[used] = 0;
        long value = dio_tell(d);
        if (n > (uint32_t)(at - value)) return;
        pos = value + n;
        if (kind == 0)
        {
            const char *name = !strcasecmp(key, "Track") ? "TRACKNUMBER" :
                               !strcasecmp(key, "Disc") ? "DISCNUMBER" : key;
            uint32_t take = n < 512 ? n : 512;
            if (dio_read(d, scratch, take) == take) format_tag(info, name, TEXT_UTF8, scratch, take);
        }
        else if (kind == 1 && !strncasecmp(key, "Cover Art", 9) &&
                 (!info->art_size || !strcasecmp(key, "Cover Art (Front)")))
        {
            // A file name, a terminator, then the picture.
            uint32_t take = n < 256 ? n : 256;
            if (dio_read(d, scratch, take) != take) return;
            uint8_t *end = memchr(scratch, 0, take);
            if (!end) continue;
            uint32_t skip = end + 1 - scratch;
            info->art_offset = value + skip;
            info->art_size = n - skip;
        }
    }
}

long format_tags(decoder_t *d, track_info_t *info, long *audio_end)
{
    long start = id3v2_tags(d, info, 0), end = d->file_size;
    uint8_t mark[3];
    if (end >= 128 && !dio_seek(d, end - 128, SEEK_SET) && dio_read(d, mark, 3) == 3 && !memcmp(mark, "TAG", 3)) end -= 128;
    *audio_end = end;
    read_ape(d, info, audio_end);
    // Last, as its fields are cut at 30 characters
    id3v1_tags(d, info, &end);
    dio_seek(d, start < *audio_end ? start : *audio_end, SEEK_SET);
    return start;
}
