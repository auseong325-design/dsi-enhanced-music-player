// Unicode text (Hangul, kana, hanja, Latin) drawn with 12/16 px bitmap fonts
// on a 16-bit bitmap layer (BG2) of each screen.
//
// Two ways to use it:
// - utext_line(): retained slots (redrawn only when their content changes),
//   used by the diagnostics text UI.
// - utext_draw(): immediate drawing for the graphical UI, which manages its
//   own redraws (see gfx.h).
#ifndef UTEXT_H__
#define UTEXT_H__

#include <stdbool.h>
#include <stdint.h>

#define UTEXT_HEIGHT 12
#define UTEXT_SLOTS 24

#define FONT_12 0
#define FONT_16 1

#define UTEXT_WHITE  0xFFFF   // RGB15(31, 31, 31) | alpha
#define UTEXT_YELLOW 0x83FF   // RGB15(31, 31, 0) | alpha
#define UTEXT_CYAN   0xFFE0   // RGB15(0, 31, 31) | alpha

// Sets up the bitmap layers (background ids from bgInit / bgInitSub).
// screen: 0 = top, 1 = bottom.
void utext_init(int top_bg, int bottom_bg);

// Replaces a font (FONT_12 / FONT_16) with font file data (a theme's
// anti-aliased font, tools/gen_aa_font.py); NULL restores the built-in one.
// The data must stay valid and be 4-byte aligned. False if it is not a font.
bool utext_set_font(int font, const uint8_t *data);

// Pseudo screen for drawing text into a 256-pixel-wide buffer (at most
// 16 rows used), e.g. for textures.
#define UTEXT_OFFSCREEN 2
void utext_offscreen(uint16_t *buf);

// The 256x192 16-bit bitmap of a screen (bit 15 = opaque).
uint16_t *utext_fb(int screen);

// Draws a screen's text into another 256x192 buffer instead (an off-screen
// surface, gfx.h); NULL: the screen's own bitmap again.
void utext_redirect(int screen, uint16_t *buf);
// The screen's own LCD bitmap, whatever utext_fb() is redirected to.
uint16_t *utext_own(int screen);

// Text on the screens is clipped to x0 <= x < x1, y0 <= y < y1.
void utext_clip(int x0, int y0, int x1, int y1);

// Clears a screen's bitmap layer (transparent) and forgets its slots.
void utext_clear(int screen);
// Forgets the slots only: the caller repaints every pixel itself.
void utext_forget(int screen);

// Shows UTF-8 text at (x, y), clipped to width w (an ellipsis marks cut
// text). An empty string clears the slot.
void utext_line(int screen, int slot, int x, int y, int w, const char *s, uint16_t color);

// Draws UTF-8 text over what is there (no background), clipped to w with
// ".." when cut. Returns the width drawn.
int utext_draw(int screen, int font, int x, int y, int w, const char *s, uint16_t color);

// Width in pixels of UTF-8 text (12 px font).
int utext_width(const char *s);
int utext_width_font(int font, const char *s);
// Line height of a font in pixels.
int utext_height(int font);
// Rows the glyph cells of the font start above the y passed to utext_draw.
int utext_rise(int font);
// Byte length of the longest prefix of s that fits in w pixels.
int utext_fit(int font, const char *s, int w);

#endif // UTEXT_H__
