// The opening picture (opening.h). Two bitmap layers of 8 bits per pixel are
// painted once. A pixel of a line has the frame in which the pen passes as
// its colour number, and every material of the artwork has a number of its
// own. From then on only the palette and the blending of the layers change.

#include <string.h>

#include "opening.h"
#include "opening_data.h"

enum {
    C_LINE = 1,                                 // + the frame of the pen
    C_BOX = C_LINE + LINE_FRAMES,
    C_WORD = C_BOX + 16,
    C_VERSION = C_WORD + 16,
    // Frames
    FILL = 29,                                  // the first material gets its colour
    SHADE = FILL + 13,                          // light and shade
    TOLD = SHADE + 5,                           // the version
    LENGTH = TOLD + 7,
};

// The materials, one after the other: its flat colour first, then its shades.
//                                    .  K  1  2  3  4  V  v  C   c   a   b   d   e   S   s
static const uint8_t box_flat[16] = { 0, 1, 3, 3, 3, 3, 7, 7, 9,  9,  11, 11, 12, 12, 15, 15 };
static const uint8_t box_at[16] =   { 0, 0, 0, 0, 0, 0, 3, 3, 5,  5,  7,  7,  7,  7,  9,  9 };
//                                    .  K  b  w  W  e  d  B  A
static const uint8_t word_flat[9] = { 0, 1, 2, 4, 4, 6, 6, 6, 6 };
static const uint8_t word_at[9] =   { 0, 4, 7, 5, 5, 12, 12, 12, 12 };

static uint16_t mix(uint16_t a, uint16_t b, int t, int all)
{
    if (t <= 0) return a;
    if (t >= all) return b;
    uint16_t out = 0;
    for (int s = 0; s <= 10; s += 5)
    {
        const int x = a >> s & 31, y = b >> s & 31;
        out |= (uint16_t)(x + (y - x) * t / all) << s;
    }
    return out;
}

static uint16_t material(uint16_t flat, uint16_t full, int frame, int at)
{
    if (frame < SHADE) return mix(0, flat, frame - at + 1, 5);
    return mix(flat, full, frame - SHADE + 1, 6);
}

int opening_length(void)
{
    return LENGTH;
}

int opening_palette(int f, uint16_t c[256])
{
    for (int i = 0; i < LINE_FRAMES; i++)       // the ink is brightest at the pen
    {
        const int age = f - i;
        const int v = age < 0 ? 0 : age == 0 ? 20 : age < 3 ? 31 : age < 7 ? 31 - (age - 2) : 26;
        c[C_LINE + i] = v * 0x421;
    }
    for (int i = 1; i < 16; i++)
        c[C_BOX + i] = material(box_colours[box_flat[i]], box_colours[i], f, FILL + box_at[i]);
    for (int i = 1; i < 9; i++)
        c[C_WORD + i] = material(word_colours[word_flat[i]], word_colours[i], f, FILL + word_at[i]);
    c[C_VERSION] = mix(0, 17 * 0x421 + 0x400, f - TOLD + 1, LENGTH - TOLD);
    const int fade = 16 - (f - FILL - 2);
    return fade > 16 ? 16 : fade < 0 ? 0 : fade;
}

static void place(uint8_t *layer, const uint8_t *art, int x, int y, int w, int h, int first)
{
    for (int i = 0; i < w * h; i++)
    {
        const int k = art[i >> 1] >> (i & 1) * 4 & 15;
        if (k) layer[(y + i / w) * OPENING_W + x + i % w] = first + k;
    }
}

static int glyph(char c)
{
    for (unsigned i = 0; i < sizeof(font) / sizeof(*font); i++)
        if (font[i].c == c) return i;
    return 0;
}

void opening_paint(uint8_t *line, uint8_t *art, const char *version)
{
    memset(line, 0, OPENING_W * OPENING_H);
    memset(art, 0, OPENING_W * OPENING_H);
    for (unsigned i = 0; i < sizeof(lines); i += 3)
        line[lines[i + 1] * OPENING_W + lines[i]] = C_LINE + lines[i + 2];
    place(art, box_art, BOX_X, BOX_Y, BOX_SIZE, BOX_SIZE, C_BOX);
    place(art, word_art, (OPENING_W - WORD_WIDTH) / 2, WORD_Y, WORD_WIDTH, WORD_HEIGHT, C_WORD);
    int w = 0;
    for (const char *s = version; *s; s++) w += font[glyph(*s)].wide;
    int x = (OPENING_W - w) / 2;
    const int y = WORD_Y + WORD_HEIGHT + 7;
    for (const char *s = version; *s && x >= 0 && x < OPENING_W - 16; s++)
    {
        const int g = glyph(*s);
        for (int j = 0; j < FONT_HEIGHT; j++)
            for (int i = 0; i < 16; i++)
                if (font[g].rows[j] >> (15 - i) & 1) art[(y + j) * OPENING_W + x + i] = C_VERSION;
        x += font[g].wide;
    }
}

#ifndef OPENING_HOST
#include <nds.h>
#include <stdlib.h>

#include "opening_sound.h"
#include "spu_ipc.h"

// The upper screen belongs to the main engine in DS Fliptune, to the sub
// engine in DSi Fliptune.
#ifdef MUSIC_NTR
#define MODE(m) videoSetMode(m)
#define LAYER bgInit
#define COLOURS BG_PALETTE
#define BLDCNT REG_BLDCNT
#define BLDALPHA REG_BLDALPHA
#else
#define MODE(m) videoSetModeSub(m)
#define LAYER bgInitSub
#define COLOURS BG_PALETTE_SUB
#define BLDCNT REG_BLDCNT_SUB
#define BLDALPHA REG_BLDALPHA_SUB
#endif
#define BOTH 3                                  // screens, for setBrightness()

enum { HOLD = 20, DIM = 8 };                    // frames: the finished picture, a fade
enum { LOUD = 64 };                             // of 128, and each loudspeaker gets half of it

static volatile enum { OFF, SHOWS, FADES, DARK, LIGHTS } state;
static volatile int frame, step;
static volatile uint32_t pressed;
static uint32_t buttons;
static void (*give_back)(void);

static void set(int f)
{
    static uint16_t c[256];                     // not on the interrupt's stack
    const int strength = opening_palette(f, c);
    for (int i = 0; i <= C_VERSION; i++) COLOURS[i] = c[i];
    BLDALPHA = strength | 16 << 8;              // the lines add to what lies below
}

static void upload(uint16_t *to, const uint8_t *from)
{
    const uint32_t *s = (const uint32_t *)from;
    volatile uint32_t *d = (volatile uint32_t *)to;     // no single bytes in video memory
    for (int i = 0; i < OPENING_W * OPENING_H / 4; i++) d[i] = s[i];
}

// One clip in the time of the picture. It plays without the ARM9, whatever
// the card does meanwhile.
static void ring(void)
{
    DC_FlushRange(opening_sound, sizeof(opening_sound));
    spu_cue_t msg = {(uint32_t)(uintptr_t)opening_sound, sizeof(opening_sound) / 4, LOUD};
    fifoSendDatamsg(CUE_FIFO_CHANNEL, sizeof(msg), (u8 *)&msg);
}

// Quieter with every step of a fade, 0..DIM: no crack in the loudspeaker.
static void hush(int at)
{
    spu_cue_t msg = {0, 0, LOUD * (DIM - at) / DIM};
    fifoSendDatamsg(CUE_FIFO_CHANNEL, sizeof(msg), (u8 *)&msg);
}

void opening_begin(const char *version, void (*restore)(void), bool sound)
{
    uint8_t *px = malloc(2 * OPENING_W * OPENING_H);
    give_back = restore;
    frame = step = 0;
    pressed = 0;
    buttons = ~0u;                              // the one that started the program does not count
    setBrightness(BOTH, -16);
    MODE(MODE_5_2D);
    const int line = LAYER(2, BgType_Bmp8, BgSize_B8_256x256, 0, 0);
    const int art = LAYER(3, BgType_Bmp8, BgSize_B8_256x256, 4, 0);
    bgSetPriority(line, 0);
    bgSetPriority(art, 1);
    BLDCNT = BLEND_ALPHA | BLEND_SRC_BG2 | BLEND_DST_BG3 | BLEND_DST_BACKDROP;
    COLOURS[0] = 0;
    set(-1);
    if (px)
    {
        opening_paint(px, px + OPENING_W * OPENING_H, version);
        upload(bgGetGfxPtr(line), px);
        upload(bgGetGfxPtr(art), px + OPENING_W * OPENING_H);
        free(px);
    }
    else
        frame = LENGTH + HOLD;                  // nothing to wait for
    state = SHOWS;
#ifdef MUSIC_NTR
    setBrightness(1, 0);
#else
    setBrightness(2, 0);
#endif
    if (px && sound)
    {
        swiWaitForVBlank();                     // the first line and the first tone together
        ring();
    }
}

void opening_vblank(void)
{
    if (state == OFF || state == DARK) return;
    const uint32_t now = ~REG_KEYINPUT & 0x3ff;
    pressed |= now & ~buttons;
    buttons = now;
    if (state == SHOWS)
    {
        if (frame <= LENGTH) set(frame);
        if (frame < LENGTH + HOLD) frame++;
        return;
    }
    if (step < DIM) step++;
    if (state == FADES)
    {
#ifdef MUSIC_NTR
        setBrightness(1, -16 * step / DIM);
#else
        setBrightness(2, -16 * step / DIM);
#endif
        if (step == DIM) state = DARK;
        return;
    }
    setBrightness(BOTH, 16 * step / DIM - 16);
    if (step == DIM) state = OFF;
}

void opening_end(bool (*work)(void), uint32_t (*presses)(void))
{
    if (state != SHOWS) return;
    uint32_t held = ~0u;
    while (frame < LENGTH + HOLD && !pressed)
    {
        const uint32_t now = presses ? presses() : 0;
        if (now & ~held) break;
        held = now;
        if (!work || !work()) swiWaitForVBlank();
    }
    const bool cut = frame < LENGTH + HOLD;     // left alone, the bells ring on into the player
    int quiet = 0;
    step = 0;
    state = FADES;
    while (state == FADES)
    {
        if (!work || !work()) swiWaitForVBlank();
        if (cut && quiet != step) hush(quiet = step);
    }
    if (cut && quiet != DIM) hush(DIM);
    BLDCNT = 0;
    give_back();
}

void opening_reveal(void)
{
    if (state != DARK) return;
    step = 0;
    state = LIGHTS;
}

void opening_stop(void)
{
    const bool shown = state == SHOWS || state == FADES;
    state = OFF;
    if (shown)
    {
        BLDCNT = 0;
        give_back();
        for (int i = 2; i <= DIM; i += 2)
        {
            hush(i);
            swiWaitForVBlank();
        }
    }
    setBrightness(BOTH, 0);
}
#endif
