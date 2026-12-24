// Tag helpers for the added decoders.
#ifndef FORMAT_TAGS_H__
#define FORMAT_TAGS_H__

#include "decoder.h"

enum { TEXT_LEGACY, TEXT_UTF16, TEXT_UTF16BE, TEXT_UTF8, TEXT_SJIS };

// ID3v2 at the start, then APEv2 and ID3v1 at the end. Returns the offset of
// the first audio byte and stores the offset after the last one. Reads cover
// art locations from both.
long format_tags(decoder_t *d, track_info_t *info, long *audio_end);
// Sets one field: "TITLE", "ARTIST", "ALBUM", "GENRE", "TRACKNUMBER",
// "DISCNUMBER" or "REPLAYGAIN_*". Text ends at n bytes or a terminator. The
// first value of a field wins. TEXT_LEGACY detects UTF-8 and CP949.
void format_tag(track_info_t *info, const char *key, int encoding, const void *text, uint32_t n);
// "KEY=value" in UTF-8, the form of Vorbis comments.
void format_comment(track_info_t *info, const uint8_t *text, uint32_t n);
// Reads a Vorbis comment block of len bytes at the read position.
void format_comments(decoder_t *d, track_info_t *info, uint32_t len);

static inline uint32_t le16(const uint8_t *p) { return p[0] | p[1] << 8; }
static inline uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static inline uint64_t le64(const uint8_t *p) { return le32(p) | (uint64_t)le32(p + 4) << 32; }
static inline uint32_t be16(const uint8_t *p) { return p[0] << 8 | p[1]; }
static inline uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static inline uint64_t be64(const uint8_t *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }

#endif
