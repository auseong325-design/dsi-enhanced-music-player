// MPEG-4 Part 2 (Simple and Advanced Simple Profile: DivX, Xvid, 3ivx ...),
// H.263, and MS-MPEG4 v3 (DivX 3, movie_div3.twl.c).
#ifndef MUSIC_MOVIE_M4V_H
#define MUSIC_MOVIE_M4V_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { M4V_PAD=32 };
typedef struct m4v m4v_t;
typedef enum { M4V_MPEG4, M4V_H263, M4V_DIV3 } m4v_kind_t;
typedef struct { const uint8_t *planes[3]; unsigned stride; } m4v_image_t;
// M4V_MORE: the packet is used up. M4V_PICTURE: the next picture in
// display order. Its planes are NULL when it was passed over or lost.
// M4V_BAD: this stream needs something the decoder does not have.
typedef enum { M4V_BAD = -1, M4V_MORE, M4V_PICTURE } m4v_step_t;

// The size is the one of the container. extra may hold the stream header.
m4v_t *movie_m4v_open(m4v_kind_t kind, uint32_t fourcc, const uint8_t *extra, unsigned bytes,
                      unsigned w, unsigned h);
void movie_m4v_close(m4v_t *v);
// Forget the reference pictures before a jump to a key picture.
void movie_m4v_reset(m4v_t *v);
// data needs M4V_PAD writable bytes after len and must stay in place until
// movie_m4v_step returned M4V_MORE.
void movie_m4v_feed(m4v_t *v, uint8_t *data, unsigned len);
// Decode at most one picture. pass_b leaves out B pictures, which no other
// picture needs.
m4v_step_t movie_m4v_step(m4v_t *v, bool pass_b, m4v_image_t *out);
// The end of the film: the last reference picture is still to be shown.
bool movie_m4v_last(m4v_t *v, m4v_image_t *out);
// Pictures in the order of the stream seen before the next one is shown.
unsigned movie_m4v_delay(const m4v_t *v);
// Picture size on the 256x192 screen, and a picture scaled to it in RGB555
bool movie_m4v_fit(unsigned w, unsigned h, unsigned *ow, unsigned *oh);
void movie_m4v_show(uint16_t *dst, const uint8_t *const *planes, unsigned w, unsigned h, unsigned stride);
// Can playback start with the packet that begins with these bytes?
bool movie_m4v_key(m4v_kind_t kind, const uint8_t *data, unsigned len);
#endif
