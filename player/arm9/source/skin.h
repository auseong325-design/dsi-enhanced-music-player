// File themes ("skins"): pre-rendered UI images plus a colour palette,
// made on the PC by tools/make_theme.py and installed as
//   <root>_dsimusic/themes/<id>/theme.ini, theme.pak
// A theme is read into RAM once; drawing only copies its pixels.
#ifndef SKIN_H__
#define SKIN_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const uint16_t *px;     // w*h BGR555, bit 15 set
    const uint8_t *alpha;   // w*h coverage, or NULL (opaque)
    int x, y, w, h;         // Default position on screen
} skin_img_t;

// Text colours (BGR555 | 0x8000). shadow == 0: no text shadow.
typedef struct {
    uint16_t bg, panel, button;
    uint16_t text, sub, hilite, bar_text, btn_text, btn_on_text, tab_text, tab_on_text;
    uint16_t sel_text, line, scroll, shadow, lock_text;
    uint16_t scope_bg, scope_bar, scope_peak; // Optional meter palette
    // Cover flow: frame around the covers (0 = line colour), brightness of
    // the side covers (0..31), gloss opacity (0 = none, 1..31).
    uint16_t cover_frame;
    int cover_shade, cover_gloss;
} skin_colors_t;

// Lists the installed themes (folders with a theme.pak). Returns the count.
int skin_scan(const char *root);
int skin_count(void);
const char *skin_id(int i);       // Folder name
const char *skin_name(int i);     // Display name (theme.ini "name")
const char *skin_short_name(int i); // theme.ini "short", else the name
// A chooser only needs three palette colours and one 32x32 thumbnail at a time.
typedef struct { uint16_t bg, text, accent; } skin_preview_t;
const skin_preview_t *skin_preview(int i);
// Blit before requesting another thumbnail. NULL leaves the fallback glyph.
const uint16_t *skin_thumbnail(int i, void (*pump)(void));
int skin_find(const char *id);    // -1 if not installed
// The theme named in <root>_dsimusic/theme.txt (created with the list of
// installed themes if missing). "" if none.
const char *skin_selected(const char *root);

// Loads theme i, calling pump() between reads (audio refill). On failure
// the previous theme stays loaded.
bool skin_load(int i, void (*pump)(void));
bool skin_active(void);
// The theme's anti-aliased font (0 = 12 px, 1 = 16 px), or NULL.
const uint8_t *skin_font(int font);
// Path of a file in the loaded theme's folder.
void skin_path(const char *file, char *out, size_t len);
// Reads a whole file (at most max bytes) into a new 32-byte-aligned buffer
// (free() it), calling pump() between chunks. NULL on failure.
void *skin_read_file(const char *path, uint32_t max, uint32_t *size, void (*pump)(void));
int skin_current(void);           // Index of the loaded theme, -1 = none
const skin_img_t *skin_get(const char *name);
const skin_colors_t *skin_colors(void);

#endif // SKIN_H__
