// Read-only core for animated memos (.ppm files that start with "PARA").
// The film of up to 999 one-bit frames stays in one heap block with its sound.
#ifndef MUSIC_MEMO_PPM_H
#define MUSIC_MEMO_PPM_H
#include <stdbool.h>
#include <stdint.h>

enum { PPM_WIDTH = 256, PPM_HEIGHT = 192, PPM_STRIDE = 32, PPM_LAYER = 6144, PPM_RATE = 8192,
       PPM_THUMB_W = 64, PPM_THUMB_H = 48 };

typedef struct {
    char author[32], original[32];  // Who saved it last, who drew it first. UTF-8
    uint32_t frames;
    uint32_t speed;                 // Frames in 100 seconds: 50 to 3000
    uint32_t duration;              // Milliseconds
    uint32_t modified;              // Seconds since 2000-01-01
    uint32_t thumbnail;             // The frame of the small picture
    bool loop, locked, sound;
    bool damaged;                   // Only the undamaged start is there
} ppm_info_t;

// Bit 0 of a byte is the left one of 8 pixels, a set bit is ink. layer[0]
// lies on top of layer[1]. Colours are for a 16-bit background, opaque.
typedef struct {
    const uint8_t *layer[2];
    uint16_t paper, pen[2];
    bool visible[2];                // The artist can hide a layer
} ppm_frame_t;

// The extension is shared with netpbm pictures, which start with P3 or P6.
bool ppm_is_memo(const uint8_t head[16]);

bool ppm_open(const char *path, void (*pump)(void));
void ppm_close(void);
const ppm_info_t *ppm_info(void);
// Names, number of frames and small picture of a file, without opening it.
// False if it is no animated memo.
bool ppm_peek(const char *path, ppm_info_t *info, uint16_t thumbnail[PPM_THUMB_W * PPM_THUMB_H]);
bool ppm_is_file(const char *path);
// 64x48 pixels for a 16-bit background.
bool ppm_thumbnail(uint16_t out[PPM_THUMB_W * PPM_THUMB_H]);

// The layers stay valid until the next call. Going forward by one frame costs
// one frame, any other jump starts from the key frame before it.
bool ppm_frame(unsigned index, ppm_frame_t *out);

// Signed 16-bit mono at PPM_RATE: music and effects. Fewer samples than asked
// for only at the end of the last frame.
int ppm_audio(int16_t *out, int frames);
void ppm_audio_seek(unsigned frame);
// The sample ppm_audio() writes next, and the frame that is shown at one.
uint32_t ppm_audio_position(void);
unsigned ppm_frame_at(uint32_t sample);
#endif
