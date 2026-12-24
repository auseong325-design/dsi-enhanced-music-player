// Graphical UI. Top screen: now playing with cover art, lyrics, or a preview
// of the entry under the list cursor. Bottom screen: tabs for play, list
// (3D cover flow or rows), queue and settings. Everything is drawn into
// each screen's 16-bit bitmap (BG2); each screen region is redrawn only
// when the values it shows change. The cover flow is 3D (flow.c) in front
// of the bottom bitmap. The text UI (ui_text.c) supplies boot/error pages
// and the diagnostics view.
//
// Looks: a file theme (skin.c: pre-rendered backgrounds, buttons, fills)
// when one is installed, else the built-in flat bright/dark themes.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include <nds.h>

#include "art.h"
#include "cover_cache.h"
#ifdef MUSIC_WIFI
#include "pc_link.h"
#include "link.h"
#endif
#ifdef MUSIC_USB
#include "pc_desk.h"
#include "pico.h"
#include "song.h"
#endif
#include "decoder.h"
#include "flow.h"
#include "formats.h"
#include "gfx.h"
#include "lyrics.h"
#include "media.h"
#include "memo_ppm.h"
#include "skin.h"
#include "session.h"
#include "ui.h"
#include "ui_text.h"
#include "eq.h"
#include "tone.h"
#include "utext.h"
#include "reader.h"
#include "movie.h"
#include "film_text.h"
#include "ui_kit.h"
#include "studio/studio.h"
#include "studio/wall.h"

// ---------------------------------------------------------------------------
// Theme

static const theme_t bright = {
    .bg = RGB(240, 246, 250),
    .panel = RGB(255, 255, 255),
    .accent = RGB(24, 160, 228),
    .accent_light = RGB(212, 238, 252),
    .accent_dark = RGB(12, 104, 164),
    .text = RGB(44, 48, 56),
    .sub = RGB(118, 126, 138),
    .line = RGB(200, 212, 222),
    .button = RGB(226, 234, 241),
    .on_accent = RGB(255, 255, 255),
    .bar_text = RGB(255, 255, 255),
    .btn_text = RGB(44, 48, 56),
    .btn_on_text = RGB(255, 255, 255),
    .tab_text = RGB(44, 48, 56),
    .tab_on_text = RGB(255, 255, 255),
    .sel_text = RGB(44, 48, 56),
    .scroll = RGB(24, 160, 228),
    .lock_text = RGB(240, 246, 250),
};

static const theme_t dark = {
    .bg = RGB(22, 26, 32),
    .panel = RGB(34, 40, 48),
    .accent = RGB(36, 140, 210),
    .accent_light = RGB(36, 58, 78),
    .accent_dark = RGB(120, 200, 255),
    .text = RGB(226, 230, 236),
    .sub = RGB(140, 150, 162),
    .line = RGB(62, 70, 82),
    .button = RGB(46, 54, 64),
    .on_accent = RGB(255, 255, 255),
    .bar_text = RGB(255, 255, 255),
    .btn_text = RGB(226, 230, 236),
    .btn_on_text = RGB(255, 255, 255),
    .tab_text = RGB(226, 230, 236),
    .tab_on_text = RGB(255, 255, 255),
    .sel_text = RGB(226, 230, 236),
    .scroll = RGB(36, 140, 210),
    .lock_text = RGB(22, 26, 32),
};

static theme_t skinned;             // Built from the loaded file theme
static const theme_t *T = &bright;
static bool use_skin;               // T == &skinned and the skin images are there
static int cur_theme = -1;
static bool click_wheel, wheel_seek;
static struct { int button, angle, carry, seconds; bool turned; } wheel;



// ---------------------------------------------------------------------------
// Drawing

// Background image of each screen (file theme), NULL = flat colours.
static const char *chrome_name[2];

// Selects the background image for a screen. True if it changed (the
// caller repaints the whole screen).
static bool use_chrome(int s, const char *name)
{
    if (chrome_name[s] == name)
        return false;
    chrome_name[s] = name;
    // "wall_...": the same picture of the theme with one's own behind it.
    const bool wall = !strncmp(name, "wall_", 5);
    const bool words = wall && !strcmp(name + 5, "lyrics");
    const skin_img_t *im = use_skin ? skin_get(words ? "top_lyrics" : wall ? "top_now" : name) : NULL;
    const uint16_t *px = im && im->w == 256 && im->h == 192 ? im->px : NULL;
    gfx_set_chrome(s, wall ? wall_over(px, words) : px);
    return true;
}

static void str(int s, int font, int x, int y, int w, const char *t, uint16_t c, int align, bool shadow)
{
    gfx_text(s, font, x, y, w, t, c, align, shadow ? T->shadow : 0);
}

static void text(int s, int font, int x, int y, int w, const char *t, uint16_t c)
{
    str(s, font, x, y, w, t, c, LEFT, false);
}

static void text_center(int s, int font, int x, int y, int w, const char *t, uint16_t c)
{
    str(s, font, x, y, w, t, c, CENTER, false);
}

static void text_right(int s, int font, int x, int y, int w, const char *t, uint16_t c)
{
    str(s, font, x, y, w, t, c, RIGHT, false);
}

// Text with the theme's emboss shadow (on panels and plain buttons).
static void stext(int s, int font, int x, int y, int w, const char *t, uint16_t c)
{
    str(s, font, x, y, w, t, c, LEFT, true);
}

// Filled triangle pointing right (dir 1) or left (dir -1) in a w x h box.
static void triangle(int s, int x, int y, int w, int h, int dir, uint16_t c)
{
    int half = h / 2;
    for (int r = 0; r < h; r++)
    {
        int d = r <= half ? r : h - 1 - r;
        int len = half ? d * w / half : w;
        if (len < 1)
            len = 1;
        rect(s, dir > 0 ? x : x + w - len, y + r, len, 1, c);
    }
}

static void icon_play(int s, int cx, int cy, uint16_t c)
{
    triangle(s, cx - 7, cy - 10, 18, 21, 1, c);
}

static void icon_pause(int s, int cx, int cy, uint16_t c)
{
    rect(s, cx - 8, cy - 10, 6, 20, c);
    rect(s, cx + 2, cy - 10, 6, 20, c);
}

static void icon_skip(int s, int cx, int cy, int dir, uint16_t c)
{
    if (dir > 0)
    {
        triangle(s, cx - 10, cy - 8, 10, 17, 1, c);
        triangle(s, cx, cy - 8, 10, 17, 1, c);
        rect(s, cx + 10, cy - 8, 3, 17, c);
    }
    else
    {
        rect(s, cx - 13, cy - 8, 3, 17, c);
        triangle(s, cx - 10, cy - 8, 10, 17, -1, c);
        triangle(s, cx, cy - 8, 10, 17, -1, c);
    }
}

static void icon_folder(int s, int x, int y, int size, uint16_t c)
{
    int tab = size / 3;
    rect(s, x, y + size / 8, tab, size / 6 + 1, c);
    rect(s, x, y + size / 4, size, size * 5 / 8, c);
}

// A button: the theme's image base_on / base_off (w x h), else a flat
// rounded rectangle. Label centred.
static void button(int s, const char *base, int x, int y, int w, int h, bool on, const char *label)
{
    char name[24];
    snprintf(name, sizeof(name), "%s_%s", base, on ? "on" : "off");
    if (!put(s, name, x, y))
        rrect(s, x, y, w, h, on ? T->accent : T->button);
    int ty = y + (h - 12) / 2 - (use_skin ? 1 : 0);
    str(s, FONT_12, x, ty, w, label, on ? T->btn_on_text : T->btn_text, CENTER, !on);
}

// A row of buttons (segmented control); sel highlights one (-1 = none).
static void segments(int s, int x, int y, int w, int h, const char *const *labels, int n, int sel)
{
    char base[8];
    snprintf(base, sizeof(base), "seg%d", w);
    for (int i = 0; i < n; i++)
        button(s, base, x + i * (w + 2), y, w, h, i == sel, labels[i]);
}

static int segment_hit(int px, int x, int w, int n)
{
    if (px < x)
        return -1;
    int i = (px - x) / (w + 2);
    return i < n ? i : -1;
}

static const char *tone_name(unsigned tone)
{
    const char *names[TONE_COUNT] = { TX("음장 끔","Sound off"), TX("라디오","Radio"), TX("카세트","Cassette"),
                                      TX("8비트","8-bit"), TX("노래방","Karaoke") };
    return names[tone < TONE_COUNT ? tone : TONE_OFF];
}

// ---------------------------------------------------------------------------
// Cover art and list preview

#define ART 96

static bool flow_on;            // The 3D cover flow is on screen
static bool page_shown;         // The read check covers the bottom screen

// The tabs, lists, settings, menus and panels of the bottom screen are
// composed off screen and shown in one pass (gfx.h). They are redrawn on
// touch, in place they blinked whenever the LCD scanned a region between its
// clear and its redraw. The reader and the movie view keep drawing to the
// LCD bitmap: they present whole pages and frames themselves.
static bool bottom_buffered;    // The bottom screen has a back buffer
static bool bottom_wipe;        // ui_repaint(): blank the LCD bitmap before a direct page

static unsigned key_redraw;

static void bottom_begin(void)
{
    gfx_compose(BOT, true);
}

static void bottom_end(void)
{
    key_redraw = 0;
    if (gfx_present(BOT))
        bottom_wipe = false;    // Every pixel was replaced
    gfx_compose(BOT, false);
}

// Before a page that draws on the bottom LCD bitmap itself.
static void bottom_direct(void)
{
    if (!bottom_wipe) return;
    bottom_wipe = false;
    utext_clear(BOT);
}

// ---------------------------------------------------------------------------
// Top screen

static bool diag_top;

// A failed clock read must not turn into a null dereference or an
// out-of-range seven-segment digit. Keep playing with a blank time.
static const struct tm *ui_clock(time_t now)
{
    const struct tm *t = now == (time_t)-1 ? NULL : localtime(&now);
    if (!t || (unsigned)t->tm_hour > 23 || (unsigned)t->tm_min > 59) return NULL;
    return t;
}

static void draw_status(const app_model_t *m)
{
    const struct tm *tm = ui_clock(time(NULL));
    const now_playing_t *np = &m->np;
    int sleep_min = m->sleep_left_s ? (m->sleep_left_s + 59) / 60 : 0;
    uint32_t key = hi(hi(hi(hi(hi(hi(hi(hi(hi(1, tm ? tm->tm_hour * 60 + tm->tm_min : -1), np->state), m->battery),
                          m->charging), np->valid ? np->index * 1000 + np->count : 0), m->shuffle),
                          m->repeat), sleep_min), m->locked);
    key = hi(hi(hi(key, m->eq_running), m->tone), m->pc);
#ifdef MUSIC_USB
    if (pico_usb_reserved()) key=hi(key,pico_usb_state());
#endif
    if (np->error && m->mode == MODE_BROWSER)
        key = hs(key, np->error);
    if (!changed(TOP, 0, key))
        return;
    fill(TOP, 0, 0, 256, 16, T->accent);
    if (np->error && m->mode == MODE_BROWSER)
    {
        text(TOP, FONT_12, 5, 2, 246, decoder_reason(np->error, language_en), T->bar_text);
        return;
    }
    char buf[64];
    if (tm) snprintf(buf, sizeof(buf), "%d:%02d", tm->tm_hour, tm->tm_min);
    text(TOP, FONT_12, 5, 2, 40, tm ? buf : "--:--", T->bar_text);

    const char *st = np->state == PS_PLAYING ? "▶" : np->state == PS_PAUSED ? "Ⅱ" : "■";
    if (m->pc)
        snprintf(buf, sizeof(buf), "%s PC", st);
    else if (np->valid)
        snprintf(buf, sizeof(buf), "%s %d/%d", st, np->index + 1, np->count);
    else
        snprintf(buf, sizeof(buf), "%s", st);
    text(TOP, FONT_12, 44, 2, 60, buf, T->bar_text);

    // Modes, right-aligned before the battery.
    char ind[80] = "";
    const char *rep[] = { "", TX("반복 ","All "), TX("한곡 ","One ") };
    snprintf(ind, sizeof(ind), "%s%s%s%s", m->tone ? tone_name(m->tone) : m->eq_running ? "EQ" : "",
             m->tone || m->eq_running ? " " : "", m->shuffle ? TX("셔플 ","Mix ") : "",
             rep[m->repeat % 3]);
    if (sleep_min)
        snprintf(ind + strlen(ind), sizeof(ind) - strlen(ind), TX("수면%d ","Z%d "), sleep_min);
    if (m->locked)
        strncat(ind, TX("잠금","Lock"), sizeof(ind) - strlen(ind) - 1);
#ifdef MUSIC_USB
    if (pico_usb_reserved())
    {
        const char *usb="USB...";
        switch (pico_usb_state())
        {
            case USB_STREAM: usb="USB 48k"; break;
            case USB_READY: usb="USB PC"; break;
            case USB_SLEEP: usb="USB Zz"; break;
            case USB_LOST: case USB_END: usb="USB !"; break;
        }
        text(TOP,FONT_12,106,2,49,usb,T->bar_text);
        text_right(TOP,FONT_12,155,2,63,ind,T->bar_text);
    }
    else
#endif
    if (click_wheel && !ind[0] && m->mode==MODE_PLAYER && !m->pod_home)
        text_center(TOP,FONT_12,96,2,110,TX("지금 재생 중","Now Playing"),T->bar_text);
    else
        text_right(TOP, FONT_12, 96, 2, 122, ind, T->bar_text);

    // Battery: outline (part of the theme image) plus up to 4 bars (DSi
    // level 0..15).
    int x = 222, y = 4;
    if (gfx_chrome(TOP) == NULL)
    {
        rect(TOP, x, y, 24, 9, T->bar_text);
        rect(TOP, x + 1, y + 1, 22, 7, T->accent);
        rect(TOP, x + 24, y + 3, 2, 3, T->bar_text);
    }
    int bars = m->battery < 0 ? 0 : (m->battery + 3) / 4;
    for (int i = 0; i < bars && i < 4; i++)
        rect(TOP, x + 2 + i * 5, y + 2, 4, 5, m->charging ? RGB(255, 236, 120) : T->bar_text);
}

static void draw_art(const uint16_t *px, bool ok, bool folder)
{
    uint16_t *fb = utext_fb(TOP);
    int x = 8, y = 24;
    if (gfx_chrome(TOP) == NULL)
        rect(TOP, x - 1, y - 1, ART + 2, ART + 2, T->line);
    if (ok)
    {
        for (int j = 0; j < ART; j++)
            memcpy(fb + (y + j) * 256 + x, px + j * ART, ART * 2);
    }
    else if (!put(TOP, folder ? "art_folder" : "art_note", x, y))
    {
        rect(TOP, x, y, ART, ART, T->accent_light);
        if (folder)
            icon_folder(TOP, x + 24, y + 26, 48, T->accent);
        else
            text_center(TOP, FONT_16, x, y + 40, ART, "♪", T->accent);
    }
    put(TOP, "art_gloss", x, y);
}

// Title in up to two 16 px lines.
static void draw_title(int x, int y, int w, const char *title)
{
    int n = utext_fit(FONT_16, title, w);
    if (title[n] == '\0')
    {
        stext(TOP, FONT_16, x, y, w, title, T->text);
        return;
    }
    // Keep the last word intact if the second line still fits in full.
    // Without spaces, utext_fit already ends at a character boundary.
    int second = n;
    if (title[n] != ' ')
    {
        int start = n;
        while (start > 0 && title[start - 1] != ' ') --start;
        if (start > 1 && title[start + utext_fit(FONT_16, title + start, w)] == 0)
            n = second = start;
    }
    while (n > 0 && title[n - 1] == ' ') --n;
    while (title[second] == ' ') ++second;
    char first[160];
    snprintf(first, sizeof(first), "%.*s", n, title);
    stext(TOP, FONT_16, x, y, w, first, T->text);
    stext(TOP, FONT_16, x, y + 18, w, title + second, T->text);
}

static void format_lines(const track_info_t *info, const app_model_t *m, char *l1, char *l2, size_t len)
{
    int n = snprintf(l1, len, "%s  %dbit  %d.%dkHz", info->codec, info->bits, info->rate / 1000, info->rate % 1000 / 100);
    // Sequenced music has next to no bit rate.
    if (info->kbps > 5 && (size_t)n < len) snprintf(l1 + n, len - n, "  %dk%s", info->kbps, info->vbr ? " VBR" : "");
    static const char *hr[] = { "0dB", "-1dB", "-3dB" };
    snprintf(l2, len, TX("→ 47.6kHz  TPDF  헤드룸 %s%s","→ 47.6kHz  TPDF  Peak %s%s"), hr[m->headroom_step],
             info->gapless ? TX("  갭리스","  Gapless") : "");
}

// Title panel right of the art.
static void clear_title_panel(void)
{
    fill(TOP, 108, 19, 148, 104, T->bg);
}

static void draw_info_panel(const char *l1, const char *l2)
{
    fill(TOP, 0, 154, 256, 38, T->bg);
    if (gfx_chrome(TOP) == NULL)
        rrect(TOP, 6, 156, 244, 32, T->panel);
    stext(TOP, FONT_12, 12, 158, 232, l1, T->text);
    stext(TOP, FONT_12, 12, 173, 232, l2, T->sub);
}

#include "ui_motion.inc"
#ifdef MUSIC_USB
static void usb_lines(const app_model_t *m, char *l1, char *l2, size_t len);
#endif

static void draw_top_now(const app_model_t *m)
{
    const now_playing_t *np = &m->np;
    const char *name = np->valid ? format_label(np->path) : NULL;
    const char *title = !np->valid ? TX("재생 중인 곡이 없어요","No track playing") :
                        np->info.tags.title[0] ? np->info.tags.title : name;

    if (changed(TOP, 1, hi(hs(hs(1, media_np_key), np->valid ? "v" : ""), media_np_ok)))
        draw_art(media_np_art, media_np_ok, false);

    if (changed(TOP, 2, hs(hs(hs(2, title), np->info.tags.artist), np->info.tags.album)))
    {
        clear_title_panel();
        region_set(TOP, 5, false);
        draw_title(116, 26, 132, title);
        if (np->valid)
        {
            stext(TOP, FONT_12, 116, 66, 132, np->info.tags.artist, T->text);
            stext(TOP, FONT_12, 116, 82, 132, np->info.tags.album, T->sub);
        }
        else
            stext(TOP, FONT_12, 116, 66, 132, TX("목록에서 곡을 고르세요","Choose a track in Files"), T->sub);
    }

    animate_now(m);
    uint32_t pos = np->pos_ms / 1000, len = np->len_ms / 1000;
    if (changed(TOP, 3, hi(hi(3, pos), len)))
    {
        fill(TOP, 0, 124, 256, 30, T->bg);
        int fill_w = len ? (int)((uint64_t)pos * 240 / len) : 0;
        if (!put_bar(TOP, "prog_fill", 8, 128, fill_w))
        {
            rrect(TOP, 8, 128, 240, 6, T->line);
            if (fill_w > 3)
                rrect(TOP, 8, 128, fill_w, 6, T->accent);
        }
        char a[16], b[16];
        fmt_time(a, sizeof(a), np->pos_ms);
        if (click_wheel)
        {
            b[0]='-';
            fmt_time(b+1,sizeof(b)-1,np->len_ms > np->pos_ms ? np->len_ms-np->pos_ms : 0);
        }
        else fmt_time(b, sizeof(b), np->len_ms);
        stext(TOP, FONT_12, 8, 138, 80, a, T->sub);
        str(TOP, FONT_12, 168, 138, 80, b, T->sub, RIGHT, true);
    }

    char l1[160] = "", l2[160] = "";
#ifdef MUSIC_USB
    if (m->pc) usb_lines(m, l1, l2, sizeof(l1));
    else
#endif
    if (np->valid)
        format_lines(&np->info, m, l1, l2, sizeof(l1));
    if (changed(TOP, 4, hs(hs(4, l1), l2)))
        draw_info_panel(l1, l2);
}

static void draw_file_art(unsigned kind)
{
    const int x=8, y=24;
    rect(TOP,x,y,ART,ART,T->panel);
    for (int r=0; r<ART; r++)
        rect(TOP,x,y+r,ART,1,blend(T->panel,T->accent,40 + 85*r/ART));
    if (kind==FILE_PICTURE || kind==FILE_PHOTO_PC)
    {
        rrect(TOP,x+11,y+20,74,56,T->text);
        rect(TOP,x+14,y+23,68,50,T->panel);
        rrect(TOP,x+59,y+29,12,12,T->accent);
        for (int i=0;i<28;i++) rect(TOP,x+37-i*4/5,y+42+i,1+2*(i*4/5),1,T->sub);
        for (int i=0;i<19;i++) rect(TOP,x+61-i,y+51+i,1+2*i,1,T->accent);
    }
    else if (kind == FILE_AVI || kind == FILE_VIDEO || kind == FILE_MOVIE)
    {
        rrect(TOP,x+12,y+23,72,50,T->text);
        rect(TOP,x+15,y+31,66,34,T->panel);
        for (int i=0; i<8; ++i)
        {
            rect(TOP,x+17+8*i,y+26,5,3,T->panel);
            rect(TOP,x+17+8*i,y+67,5,3,T->panel);
        }
        triangle(TOP,x+41,y+37,17,22,1,T->accent);
    }
    else
    {
        rrect(TOP,x+22,y+14,52,68,T->text);
        rrect(TOP,x+24,y+16,48,64,T->panel);
        for (int i=0; i<4; ++i) rect(TOP,x+30,y+24+6*i,i==3 ? 24 : 36,2,T->sub);
        rect(TOP,x+18,y+51,60,20,T->accent);
        text_center(TOP,FONT_12,x+18,y+55,60,kind == FILE_MD || kind == FILE_DOCUMENT ? "MD" :
                    kind==FILE_BOOK ? "BOOK" : kind==FILE_COMIC ? "COMIC" : kind==FILE_PAGES ? "DSPG" :
                    kind == FILE_TEXT ? "TXT" : "PDF",T->on_accent);
    }
    put(TOP,"art_gloss",x,y);
}

static void draw_top_preview(const app_model_t *m)
{
    browser_t *br = m->br;
    const entry_t *e = &br->entries[br->cursor];
    bool loaded = media_pv_loaded && media_pv_index == br->cursor;

    if (changed(TOP, 1, hi(hi(hs(hs(5, br->cwd), e->name), loaded), media_pv_ok)))
    {
        unsigned kind=e->dir ? 0 : music_view_kind(e->name);
        if (kind && !(loaded && media_pv_ok)) draw_file_art(kind);
        else draw_art(media_pv_art, loaded && media_pv_ok, e->dir);
    }

    const char *title = loaded && media_pv_info.tags.title[0] ? media_pv_info.tags.title : e->name;
    if (changed(TOP, 2, hi(hs(hs(6, br->cwd), e->name), loaded)))
    {
        clear_title_panel();
        draw_title(116, 26, 132, title);
        if (e->dir)
            stext(TOP, FONT_12, 116, 66, 132, TX("폴더","Folder"), T->sub);
        else if (loaded)
        {
            stext(TOP, FONT_12, 116, 66, 132, media_pv_info.tags.artist, T->text);
            stext(TOP, FONT_12, 116, 82, 132, media_pv_info.tags.album, T->sub);
        }
    }

    // Hancom asks readers of its published format to say this in the product.
    const char *ext = loaded ? strrchr(e->name, '.') : NULL;
    const bool hangul = ext && (!strcasecmp(ext, ".hwp") || !strcasecmp(ext, ".hwt"));
    if (changed(TOP, 3, hi(hi(hs(7, e->name), loaded), e->dir)))
    {
        fill(TOP, 0, 124, 256, 30, T->bg);
        const char *hint = !e->dir && !music_view_kind(e->name) ? TX("A 또는 한 번 더 누르면 재생","A or tap again to play") : TX("A 또는 한 번 더 누르면 열기","A or tap again to open");
        char b[40];
        if (loaded && media_pv_info.rate)
        {
            char a[16];
            fmt_time(a, sizeof(a), (uint32_t)(media_pv_info.total_frames * 1000 / media_pv_info.rate));
            snprintf(b, sizeof(b), TX("길이 %s","Time %s"), a);
            hint = b;
        }
        if (hangul) hint = TX("본 제품은 한글과컴퓨터의 한글 문서 파일", "This product was developed with");
        stext(TOP, FONT_12, 8, 136, 240, hint, T->sub);
    }

    char l1[160] = "", l2[160] = "";
    if (loaded && media_pv_info.rate)
        format_lines(&media_pv_info, m, l1, l2, sizeof(l1));
    if (hangul)
    {
        strcpy(l1, TX("(.hwp) 공개 문서를 참고하여", "reference to Hancom's published"));
        strcpy(l2, TX("개발하였습니다.", "HWP document format."));
    }
    else if (m->np.valid)
    {
        const char *name = format_label(m->np.path);
        snprintf(l2, sizeof(l2), TX("재생 중: %s","Playing  %s"), m->np.info.tags.title[0] ? m->np.info.tags.title : name);
    }
    if (changed(TOP, 4, hs(hs(8, l1), l2)))
        draw_info_panel(l1, l2);
}

// Lyrics view: the current line large in the middle, three lines before and
// after it in the small font.
static void draw_top_lyrics(const app_model_t *m)
{
    const now_playing_t *np = &m->np;
    const char *name = np->valid ? format_label(np->path) : NULL;
    const char *title = !np->valid ? "" : np->info.tags.title[0] ? np->info.tags.title : name;
    if (changed(TOP, 1, hs(hs(21, title), np->info.tags.artist)))
    {
        fill(TOP, 0, 16, 256, 20, T->bg);
        char h[200];
        if (np->info.tags.artist[0])
            snprintf(h, sizeof(h), "%s · %s", title, np->info.tags.artist);
        else
            snprintf(h, sizeof(h), "%s", title);
        str(TOP, FONT_12, 4, 20, 248, h, T->sub, CENTER, true);
        if (gfx_chrome(TOP) == NULL)
            rect(TOP, 8, 35, 240, 1, T->line);
    }

    int cur = media_lyr_ok ? lyrics_find(&media_lyr, np->source_ms) : -1;
    if (!changed(TOP, 2, hi(hi(hi(hs(22, media_lyr_key), cur), media_lyr_ok), media_lyr_pending)))
        return;
    fill(TOP, 0, 36, 256, 156, T->bg);
    if (!media_lyr_ok)
    {
        str(TOP, FONT_16, 0, 90, 256, media_lyr_pending ? TX("가사를 읽는 중","Loading lyrics") : TX("가사 없음","No lyrics"), T->sub, CENTER, true);
        if (!media_lyr_pending && !m->pc)
            str(TOP, FONT_12, 0, 114, 256, TX("곡과 같은 이름의 .lrc 파일을 넣으세요","Use an .lrc file with the same name."), T->sub, CENTER, true);
        return;
    }
    // Current line (wrapped to two 16 px lines if needed).
    const char *s = cur >= 0 ? media_lyr.lines[cur].text : "";
    int n = utext_fit(FONT_16, s, 236);
    int h = s[n] ? 36 : 18;
    int top = 112 - h / 2;
    if (s[n])
    {
        char first[200];
        snprintf(first, sizeof(first), "%.*s", n, s);
        str(TOP, FONT_16, 10, top, 236, first, T->accent_dark, CENTER, true);
        str(TOP, FONT_16, 10, top + 18, 236, s + n, T->accent_dark, CENTER, true);
    }
    else
        str(TOP, FONT_16, 10, top, 236, s, T->accent_dark, CENTER, true);
    for (int k = 1; k <= 3; k++)
    {
        if (cur - k >= 0)
            str(TOP, FONT_12, 10, top - 4 - 16 * k, 236, media_lyr.lines[cur - k].text, T->sub, CENTER, true);
        if (cur + k < media_lyr.count)
            str(TOP, FONT_12, 10, top + h + 4 + 16 * (k - 1), 236, media_lyr.lines[cur + k].text,
                k == 1 ? T->text : T->sub, CENTER, true);
    }
}

// Keyboard, rotated reader and video bar never use this scratch line together.
static uint16_t strip[16*256] __attribute__((aligned(4)));

#include "ui_library.inc"
#include "analyzer.h"
#include "ui_analysis.inc"
#include "ui_diagnostics.inc"
#include "ui_prefs.inc"
#include "ui_saver.inc"
#include "ui_view.inc"

// Leave the keyboard, X context actions and queue editing on their native pages.
static bool pod_list(const app_model_t *m)
{
    if (!click_wheel) return false;
    if (m->menu_count) return m->pod_home;
    return m->mode == MODE_BROWSER || (m->mode == MODE_QUEUE && !m->queue_edit) ||
           (m->mode == MODE_LIBRARY && m->library->page != LIB_KEYBOARD);
}

static void draw_pod_list(const app_model_t *m)
{
    int count, cursor;
    const char *title;
    uint32_t key = hi(hi(763,m->mode),language_en);
    if (m->pod_home)
    {
        title="Wheel";
        cursor=m->menu_cursor; count=m->menu_count;
    }
    else if (m->mode==MODE_LIBRARY)
    {
        title=library_heading();
        cursor=m->library->cursor; count=m->library->count;
        key=hi(hi(key,m->library->revision),m->library->page);
    }
    else if (m->mode==MODE_QUEUE)
    {
        title=TX("재생 대기열","Up Next");
        cursor=m->queue_cursor; count=player_queue_len();
        key=hi(hi(key,player_queue_revision()),player_queue_pos());
    }
    else
    {
        title=*m->br->cwd ? m->br->cwd : TX("저장장치","Storage");
        cursor=m->br->cursor; count=m->br->count;
    }
    if (!changed(TOP,1,hi(hi(hs(key,title),cursor),count))) return;
    rect(TOP,0,16,256,176,RGB(255,255,255));
    rect(TOP,0,16,256,16,RGB(225,232,239));
    rect(TOP,0,31,256,1,RGB(151,163,178));
    text(TOP,FONT_12,7,17,185,title,T->text);
    char pos[32];
    snprintf(pos,sizeof(pos),"%d / %d",count ? cursor+1 : 0,count);
    text_right(TOP,FONT_12,185,17,66,pos,T->sub);
    if (!count) text_center(TOP,FONT_12,0,95,256,TX("목록이 비어 있어요","No items"),T->sub);
    int first=cursor-4;
    if (first>count-8) first=count-8;
    if (first<0) first=0;
    for (int i=0; i<8 && first+i<count; ++i)
    {
        int index=first+i, y=32+i*20, n=-1;
        bool selected=index==cursor, arrow=m->pod_home, now=false;
        const char *name;
        if (m->pod_home) name=m->menu[index].name;
        else if (m->mode==MODE_QUEUE)
        {
            name=player_queue_name(index);
            now=index==player_queue_pos();
        }
        else if (m->mode==MODE_LIBRARY)
        {
            name=library_row(index,&n);
            arrow=m->library->page==LIB_HOME || m->library->page==LIB_GROUPS;
        }
        else
        {
            const entry_t *e=&m->br->entries[index];
            name=e->name; arrow=e->dir;
        }
        if (selected)
            for (int j=0;j<20;j++) rect(TOP,0,y+j,251,1,RGB(87-j*4,174-j*3,248-j*2));
        uint16_t ink=selected ? RGB(255,255,255) : T->text;
        text(TOP,FONT_12,8,y+4,arrow || now ? 220 : 237,name ? name : "",ink);
        if (arrow || now) text(TOP,FONT_12,234,y+4,15,now ? "▶" : ">",ink);
    }
    if (count>8)
    {
        int h=1280/count;
        if (h<9) h=9;
        rect(TOP,251,32,5,160,RGB(230,234,242));
        rect(TOP,251,32+(160-h)*first/(count-8),5,h,RGB(97,138,185));
    }
}

static void draw_top(const app_model_t *m)
{
    if (!pod_list(m) && m->top_view == 2 && m->diagnostics_detail && m->mode != MODE_LIBRARY && m->mode != MODE_SETTINGS)
    {
        if (!diag_top)
        {
            uit_clear(TOP);
            diag_top = true;
        }
        uit_draw_top(m);
        return;
    }
    if (diag_top)
    {
        uit_clear(TOP);
        diag_top = false;
        invalidate(TOP);
    }
    bool preview = m->mode == MODE_BROWSER && m->br->count > 0;
    int view = pod_list(m) ? 7 : m->mode == MODE_SETTINGS ? 6 : m->mode == MODE_LIBRARY ? 3 : m->top_view == 2 ? 5 : preview ? 1 :
               m->top_view == 3 ? 4 : m->top_view == 1 ? 2 : 0;
    bool find = view == 3 && (m->library->naming ||
                ((m->library->page == LIB_KEYBOARD && m->library->matches != 1) ||
                 (m->library->page == LIB_RESULTS && !m->library->count)));
    const bool wall = wall_on() && view != 7;
    if (use_chrome(TOP, view == 2 || find ? (wall ? "wall_lyrics" : "top_lyrics") : wall ? "wall_now" : "top_now"))
        invalidate(TOP);
    static int was_view = -1;
    if (view != was_view)
    {
        was_view = view;
        invalidate(TOP);
    }
    bool entering = !region_ok(TOP, 7);
    if (entering)
    {
        // Other views cover the entire area below the status bar, and
        // the player redraws the time and format panels independently.
        if (view <= 1 || view == 6) fill(TOP, 0, 16, 256, 108, T->bg);
        invalidate(TOP);
        region_set(TOP, 7, true);
    }
    draw_status(m);
    if (view == 7)
        draw_pod_list(m);
    else if (view == 6)
        draw_pref_help(m);
    else if (view == 5)
        draw_diagnostics(m, entering);
    else if (view == 4)
        draw_analysis(m, entering);
    else if (view == 3)
        draw_library_top(m);
    else if (view == 1)
        draw_top_preview(m);
    else if (view == 2)
        draw_top_lyrics(m);
    else
        draw_top_now(m);
}

// ---------------------------------------------------------------------------
// Bottom screen

#define TAB_H 22
#define LIST_Y 40
#define FLOW_TEXT_Y 140     // Cover flow: title and position below the covers
#define FLOW_PX 26          // Stylus travel per cover when dragging

static bool seek_drag;
static int eq_drag = -1;         // Equalizer slider being dragged
static uint32_t seek_ms;
static int pressed;             // Transport button held down: 1 prev, 2 play, 3 next
static bool list_touch, list_drag, sb_drag;
static int touch_y0, top0, touch_idx;
static bool flow_touch, flow_dragging;
static int flow_x0, flow_pos0, flow_last_x, flow_vel;
static int list_rows = 10, list_h = 14;
static int last_cursor = -1;

static const app_mode_t tab_modes[] = { MODE_PLAYER, MODE_BROWSER, MODE_QUEUE, MODE_SETTINGS };

#ifdef MUSIC_USB
static void usb_tabs(const char **names, bool *shut);
#endif

static void draw_tabs(const app_model_t *m)
{
    int flash = tab_flash(m);
    // The four highlight phases last several VBlanks each. Cache a phase
    // like the rest of the strip, including the return to an unlit tab.
    uint32_t tab = hi(hi(hi(hi(10, m->mode), m->locked), flash + 1), m->pc);
    bool keys=m->mode==MODE_LIBRARY && m->library->page==LIB_KEYBOARD;
    if (keys)
        tab=hi(hi(hi(tab,m->library->keyboard),m->library->shifted),m->library->naming);
    if (!changed(BOT, 0, hs(tab, m->notice ? m->notice : "")))
        return;
    fill(BOT, 0, 0, 256, TAB_H, T->button);
    if (m->locked)
    {
        if (!put(BOT, "lock_banner", 0, 0))
            rect(BOT, 0, 0, 256, TAB_H, T->accent_dark);
        text_center(BOT, FONT_12, 0, 5, 256, TX("잠김 · SELECT를 1초 누르면 풀려요","Locked  ·  Hold SELECT 1s to unlock"), T->lock_text);
        return;
    }
    if (m->notice)
    {
        // On the keyboard the Back area remains live, even after a refused
        // file name. Never cover that target with the error message.
        int x=0;
        if (keys) { type_banner(m); x=CAP_BACK_WIDTH; }
        rect(BOT, x, 0, 256-x, TAB_H, T->accent_dark);
        text_center(BOT, FONT_12, x+2, 5, 252-x, m->notice,
                    keys ? type_ink(T->accent_dark) : T->on_accent);
        return;
    }
    if (keys) { type_banner(m); return; }
    const char *names[] = { TX("재생","Player"), TX("목록","Files"), TX("대기열","Queue"), TX("설정","Settings") };
    bool shut[4] = {false};
#ifdef MUSIC_USB
    if (m->pc) usb_tabs(names, shut);       // the drawer next to the PC's sound
#endif
    for (int i = 0; i < 4; i++)
    {
        int x = i * 64, w = 63;
        bool on = m->mode == tab_modes[i] || (i == 1 && m->mode == MODE_LIBRARY);
        if (on && !put(BOT, "tab_on", x, 0))
            rect(BOT, x, 0, w, TAB_H, T->accent);
        if (on && flash >= 0) tab_mark(x, flash);
        if (gfx_chrome(BOT) == NULL)
            rect(BOT, x + w, 0, 1, TAB_H, T->line);
        str(BOT, FONT_12, x, 5, w, i == 1 && m->mode == MODE_LIBRARY ? TX("보관함","Library") : names[i], on ? T->tab_on_text : shut[i] ? blend(T->tab_text, T->button, 150) : T->tab_text, CENTER, !on);
    }
}

static void draw_wheel(const app_model_t *m)
{
    int active = wheel.turned ? 0 : wheel.button;
    uint32_t key = hi(hi(hi(hi(hi(hi(57, active), m->vol_db), wheel_seek), wheel.seconds),
                         m->favorite), m->np.loop_phase);
    if (!changed(BOT,1,hi(hi(key,m->repeat),m->shuffle))) return;
    fill(BOT,0,TAB_H,256,192-TAB_H,T->bg);
    text_center(BOT,FONT_12,2,40,46,m->favorite ? "★" : "☆",T->accent);
    text_center(BOT,FONT_12,206,40,48,"A-B",m->np.loop_phase ? T->accent : T->sub);
    text_center(BOT,FONT_12,2,161,50,m->repeat==2?"1":TX("반복","Loop"),m->repeat ? T->accent : T->sub);
    text_center(BOT,FONT_12,204,161,50,TX("셔플","Mix"),m->shuffle ? T->accent : T->sub);
    char value[20];
    if (pod_list(m)) snprintf(value,sizeof(value),"%s",TX("선택","Select"));
    else if (wheel_seek && wheel.seconds) snprintf(value,sizeof(value),"%+ds",wheel.seconds);
    else if (wheel_seek) snprintf(value,sizeof(value),"%s",TX("탐색","Seek"));
    else if (m->vol_db <= -41) snprintf(value,sizeof(value),"%s",TX("무음","Mute"));
    else snprintf(value,sizeof(value),"%ddB",m->vol_db);
    text_center(BOT,FONT_12,103,102,50,value,active==5 || wheel_seek ? T->accent : T->sub);
    if (active>0 && active<5)
    {
        static const int x[]={0,72,128,184,128}, y[]={0,119,175,119,61};
        rect(BOT,x[active]-5,y[active],10,2,T->accent);
    }
}

// The seek bar of the play page, y 39..56.
static void draw_seek_bar(uint32_t pos, uint32_t len, bool flat, bool knob)
{
    int fw = len ? (int)((uint64_t)pos * 232 / len) : 0;
    if (!flat && use_skin && skin_get("seek_fill"))
    {
        put_bar(BOT, "seek_fill", 12, 44, fw);
        if (knob)
            put(BOT, "seek_knob", 12 + fw - 6, 39);
        return;
    }
    rrect(BOT, 12, 44, 232, 8, T->line);
    if (fw > 3)
        rrect(BOT, 12, 44, fw, 8, T->accent);
    if (knob)
        rrect(BOT, 12 + fw - 3, 40, 7, 16, seek_drag ? T->accent_dark : T->accent);
}

// Its three large keys, y 74..137. flat: the background has none of them.
static void draw_transport(bool playing, bool flat)
{
    fill(BOT, 0, 74, 256, 64, T->bg);
    if (!flat && use_skin && skin_get("icon_play"))
    {
        // Buttons are part of the background image; pressed ones on top.
        if (pressed == 1)
            put(BOT, "prev_dn", AT_OWN, 0);
        if (pressed == 3)
            put(BOT, "next_dn", AT_OWN, 0);
        if (pressed == 2)
            put(BOT, "play_dn", AT_OWN, 0);
        put(BOT, playing ? "icon_pause" : "icon_play", 116, 94 + (pressed == 2));
        return;
    }
    rrect(BOT, 12, 78, 64, 56, pressed == 1 ? T->line : T->button);
    icon_skip(BOT, 44, 106, -1, T->text);
    rrect(BOT, 92, 78, 72, 56, pressed == 2 ? T->accent_dark : T->accent);
    if (playing)
        icon_pause(BOT, 128, 106, T->on_accent);
    else
        icon_play(BOT, 128, 106, T->on_accent);
    rrect(BOT, 180, 78, 64, 56, pressed == 3 ? T->line : T->button);
    icon_skip(BOT, 212, 106, 1, T->text);
}

static void draw_play(const app_model_t *m)
{
    if (click_wheel) { draw_wheel(m); return; }
    const now_playing_t *np = &m->np;
    uint32_t pos = seek_drag ? seek_ms : np->pos_ms;
    const char *name = np->valid ? format_label(np->path) : NULL;
    const char *title = !np->valid ? "" : np->info.tags.title[0] ? np->info.tags.title : name;

    uint32_t seek_key = hi(hi(hi(hs(11, title), pos / (seek_drag ? 100 : 1000)), np->len_ms / 1000), seek_drag);
    const bool noted = studio_song_notes() > 0;
    seek_key = hi(seek_key, noted);
    if (changed(BOT, 1, hi(hi(hi(hi(hi(seek_key, m->favorite), np->loop_phase), np->loop_a), np->loop_b), np->approximate)))
    {
        fill(BOT, 0, TAB_H, 256, 52, T->bg);
        text_center(BOT, FONT_12, 2, 26, 24, m->favorite ? "★" : "☆", m->favorite ? T->accent : T->sub);
        stext(BOT, FONT_12, 28, 26, 148, title, T->text);
        if (np->valid)
        {
            lcd_icon(183, 26, IC_WRITE, noted ? T->accent : T->sub);
            if (noted) rect(BOT, 183, 37, 11, 1, T->accent);
        }
        button(BOT, "pill48", 202, 24, 48, 14, false, binding_action(&m->prefs, BIND_X) == FN_MENU ?
               TX("메뉴 X","Menu X") : TX("메뉴","Menu"));
        draw_seek_bar(pos, np->len_ms, false, np->len_ms != 0);
        if (np->loop_phase && np->len_ms)
        {
            int left = 12 + (uint64_t)np->loop_a * 232 / np->len_ms;
            int end = 12 + (uint64_t)np->loop_b * 232 / np->len_ms;
            rect(BOT, left, 40, 2, 16, T->accent_dark);
            if (np->loop_phase == 2)
            {
                rect(BOT, end, 40, 2, 16, T->accent_dark);
                rect(BOT, left, 54, end > left ? end - left : 1, 2, T->accent_dark);
            }
        }
        if (np->valid)
            button(BOT, "pill76", 90, 57, 76, 14, np->loop_phase != 0,
                   np->loop_phase == 2 ? TX("A-B 해제","Stop A-B") : np->loop_phase ? TX("B 설정","Set B") : TX("A-B 반복","A-B loop"));
        char a[16], b[16];
        fmt_time(a, sizeof(a), pos);
        fmt_time(b, sizeof(b), np->len_ms > pos ? np->len_ms - pos : 0);
        str(BOT, FONT_12, 12, 58, 76, a, seek_drag ? T->accent_dark : T->sub, LEFT, true);
        if (np->approximate) text(BOT, FONT_12, 3, 58, 9, "~", T->sub);
        char nb[20];
        snprintf(nb, sizeof(nb), "-%s", b);
        str(BOT, FONT_12, 144, 58, 100, nb, T->sub, RIGHT, true);
    }

    if (changed(BOT, 2, hi(hi(12, np->state), pressed)))
    {
        draw_transport(np->state == PS_PLAYING, false);
    }

    if (changed(BOT, 3, hi(hi(hi(hi(13, m->vol_db), m->repeat), m->shuffle), m->replaygain)))
    {
        fill(BOT, 0, 138, 256, 54, T->bg);
        char v[40];
        if (m->vol_db <= -41)
            snprintf(v, sizeof(v), TX("음량 음소거","Muted"));
        else if (m->vol_db == 0)
            snprintf(v, sizeof(v), TX("음량 0dB","Volume 0dB"));
        else
            snprintf(v, sizeof(v), TX("음량 %ddB","Volume %ddB"), m->vol_db);
        if (m->replaygain)
            strncat(v, m->replaygain == RG_ALBUM ? TX(" · 앨범 RG"," · Album RG") : TX(" · 곡 RG"," · Track RG"), sizeof(v) - strlen(v) - 1);
        str(BOT, FONT_12, 0, 139, 256, v, T->sub, CENTER, true);
        const char *rep[] = { TX("반복 끔","No loop"), TX("전체 반복","Loop all"), TX("한 곡 반복","Loop one") };
        const char *labels[4] = { rep[m->repeat % 3], m->shuffle ? TX("셔플 켬","Mix on") : TX("셔플 끔","Mix off"), TX("음량 -","Vol -"), TX("음량 +","Vol +") };
        for (int i = 0; i < 4; i++)
        {
            bool on = (i == 0 && m->repeat != REPEAT_OFF) || (i == 1 && m->shuffle);
            button(BOT, "btn4", 8 + i * 61, 154, 58, 32, on, labels[i]);
        }
    }
}

static void list_geometry(const app_model_t *m)
{
    list_h = m->list_big ? 20 : 14;
    list_rows = (192 - LIST_Y) / list_h;
}

static void clamp_top(browser_t *br)
{
    int max_top = br->count > list_rows ? br->count - list_rows : 0;
    if (br->top > max_top)
        br->top = max_top;
    if (br->top < 0)
        br->top = 0;
}

static void scroll_thumb(int y, int h)
{
    rrect(BOT, 248, y, 6, h, T->scroll);
    if (use_skin)
        rect(BOT, 249, y + 1, 1, h - 2, blend(T->scroll, 0xFFFF, 110));
}

static void draw_row_sel(int y)
{
    char name[16];
    snprintf(name, sizeof(name), "row_sel%d", list_h);
    if (!put(BOT, name, 0, y))
        rect(BOT, 0, y, 244, list_h, T->accent_light);
}

// Header of the list: parent button, folder path, view switch.
static void draw_list_header(const app_model_t *m)
{
    browser_t *br = m->br;
    if (!changed(BOT, 1, hi(hs(14, br->cwd), m->list_flow)))
        return;
    fill(BOT, 0, TAB_H, 256, LIST_Y - TAB_H, T->bg);
    button(BOT, "pill46", 2, 24, 46, 14, false, TX("▲ 상위","▲ Up"));
    button(BOT, "pill48", 206, 24, 48, 14, false, m->list_flow ? TX("≡ 목록","≡ List") : TX("▣ 커버","▣ Art"));
    const char *cwd = br->cwd[0] ? br->cwd : TX("저장장치","Storage");
    while (utext_width(cwd) > 90 && *cwd)
    {
        cwd++;
        while ((*cwd & 0xC0) == 0x80)
            cwd++;
    }
    stext(BOT, FONT_12, 52, 25, 94, cwd, T->sub);
    button(BOT, "pill48", 152, 24, 48, 14, false, TX("메뉴 X","Menu X"));
}

static void draw_list(const app_model_t *m)
{
    browser_t *br = m->br;
    list_geometry(m);
    // Keep the cursor in view when it moved (keys), not while scrolling.
    if (br->cursor != last_cursor)
    {
        last_cursor = br->cursor;
        if (br->cursor < br->top)
            br->top = br->cursor;
        if (br->cursor >= br->top + list_rows)
            br->top = br->cursor - list_rows + 1;
    }
    clamp_top(br);
    draw_list_header(m);

    const char *playing = m->np.valid ? m->np.path : "";
    uint32_t key = hi(hi(hi(hi(hs(hs(15, br->cwd), playing), br->top), br->cursor), br->count), list_h);
    if (!changed(BOT, 2, key))
        return;
    fill(BOT, 0, LIST_Y, 256, 192 - LIST_Y, T->panel);
    int ty = (list_h - 12) / 2;
    for (int i = 0; i < list_rows; i++)
    {
        int idx = br->top + i;
        int y = LIST_Y + i * list_h;
        if (idx >= br->count)
        {
            if (i == 0 && br->count == 0)
                text(BOT, FONT_12, 8, y + ty, 230, TX("표시할 파일이 없어요","No supported files"), T->sub);
            break;
        }
        const entry_t *e = &br->entries[idx];
        bool sel = idx == br->cursor;
        if (sel)
            draw_row_sel(y);
        else if (i > 0)
            rect(BOT, 4, y, 236, 1, use_skin ? T->line : T->bg);
        bool now = !e->dir && strcmp(browser_path(br, idx), playing) == 0;
        // Current and selected can be the same row. Always pair a
        // selection bitmap with its own ink. The triangle marks playback.
        uint16_t c = sel ? T->sel_text : T->text;
        if (e->dir)
            icon_folder(BOT, 5, y + ty, 11, sel ? T->sel_text : T->accent);
        else
        {
            unsigned kind = music_view_kind(e->name);
            const char *glyph = kind==FILE_PICTURE || kind==FILE_PHOTO_PC ? "I" :
                                kind==FILE_BOOK ? "B" : kind==FILE_COMIC ? "C" : kind == FILE_DOCUMENT ? "M" : kind >= FILE_AVI ? "▶" : kind >= FILE_PAGES ? "P" :
                                kind == FILE_MD ? "M" : kind ? "T" : now ? "▶" : "♪";
            text(BOT, FONT_12, 5, y + ty, 12, glyph, sel || now ? c : T->sub);
        }
        text(BOT, FONT_12, 19, y + ty, 221, e->name, c);
    }
    // Scroll bar
    if (gfx_chrome(BOT) == NULL)
        rect(BOT, 246, LIST_Y, 10, 192 - LIST_Y, T->bg);
    if (br->count > list_rows)
    {
        int track = 192 - LIST_Y - 4;
        int th = track * list_rows / br->count;
        if (th < 12)
            th = 12;
        scroll_thumb(LIST_Y + 2 + (track - th) * br->top / (br->count - list_rows), th);
    }
}

// Cover flow: the covers are 3D (flow.c); the bitmap has the stage, the
// header and the name of the centre entry below the covers.
static void draw_flow(const app_model_t *m)
{
    browser_t *br = m->br;
    draw_list_header(m);
    const entry_t *e = br->count ? &br->entries[br->cursor] : NULL;
    bool loaded = e && media_pv_loaded && media_pv_index == br->cursor && !e->dir;
    const char *playing = m->np.valid ? m->np.path : "";
    bool now = e && !e->dir && strcmp(browser_path(br, br->cursor), playing) == 0;
    uint32_t key = hi(hi(hi(hi(hs(hs(16, br->cwd), e ? e->name : ""), br->count), loaded), now), br->cursor);
    if (!changed(BOT, 2, key))
        return;
    fill(BOT, 0, FLOW_TEXT_Y, 256, 192 - FLOW_TEXT_Y, T->bg);
    if (e == NULL)
    {
        str(BOT, FONT_12, 0, 150, 256, TX("표시할 파일이 없어요","No supported files"), T->sub, CENTER, true);
        return;
    }
    const char *title = loaded && media_pv_info.tags.title[0] ? media_pv_info.tags.title : e->name;
    char t[200];
    snprintf(t, sizeof(t), "%s%s", now ? "▶ " : "", title);
    str(BOT, FONT_16, 8, 150, 240, t, now ? T->accent_dark : T->text, CENTER, true);
    char sub[200];
    const char *what = e->dir ? TX("폴더","Folder") : loaded && media_pv_info.tags.artist[0] ? media_pv_info.tags.artist : "";
    if (what[0])
        snprintf(sub, sizeof(sub), "%s  ·  %d / %d", what, br->cursor + 1, br->count);
    else
        snprintf(sub, sizeof(sub), "%d / %d", br->cursor + 1, br->count);
    str(BOT, FONT_12, 8, 172, 240, sub, T->sub, CENTER, true);
}

// Queue (play order): tap a row to play it; drag to scroll.
static int q_top, q_seen_top = -1, q_seen_cursor = -1;
static bool q_touch, q_drag;
static int q_y0, q_top0;

static void draw_queue(const app_model_t *m)
{
    list_geometry(m);
    int n = player_queue_len();
    if (m->queue_top != q_seen_top)
    {
        q_seen_top = m->queue_top;
        q_top = m->queue_top;
    }
    if (m->queue_cursor != q_seen_cursor && !q_drag)
    {
        q_seen_cursor = m->queue_cursor;
        if (m->queue_cursor < q_top)
            q_top = m->queue_cursor;
        if (m->queue_cursor >= q_top + list_rows)
            q_top = m->queue_cursor - list_rows + 1;
    }
    int max_top = n > list_rows ? n - list_rows : 0;
    if (q_top > max_top) q_top = max_top;
    if (q_top < 0) q_top = 0;

    if (changed(BOT, 1, hi(hi(hi(31, n), m->shuffle), m->queue_edit)))
    {
        fill(BOT, 0, TAB_H, 256, LIST_Y - TAB_H, T->bg);
        char h[40];
        snprintf(h, sizeof(h), TX("대기열 %d곡","Queue  %d"), n);
        stext(BOT, FONT_12, 6, 25, 110, m->queue_edit ? TX("순서 바꾸는 중","Reordering") : h, T->sub);
        button(BOT, "pill48", 120, 24, 48, 14, m->queue_edit, m->queue_edit ? TX("완료","Done") : TX("편집 X","Edit X"));
        button(BOT, "pill76", 176, 24, 76, 14, m->shuffle, m->shuffle ? TX("셔플 켬","Mix on") : TX("셔플 끔","Mix off"));
    }
    int playing = player_queue_pos();
    if (!changed(BOT, 2, hi(hi(hi(hi(hi(hi(hi(32, player_queue_revision()), m->shuffle), q_top), m->queue_cursor), playing), n), list_h)))
        return;
    fill(BOT, 0, LIST_Y, 256, 192 - LIST_Y, T->panel);
    int ty = (list_h - 12) / 2;
    if (n == 0)
        text(BOT, FONT_12, 8, LIST_Y + ty, 230, TX("목록에서 곡을 고르면 여기에 나와요","Choose a track to build a queue."), T->sub);
    for (int i = 0; i < list_rows && q_top + i < n; i++)
    {
        int k = q_top + i;
        int y = LIST_Y + i * list_h;
        bool sel = k == m->queue_cursor;
        if (sel)
            draw_row_sel(y);
        else if (i > 0)
            rect(BOT, 4, y, 236, 1, use_skin ? T->line : T->bg);
        const char *name = player_queue_name(k);
        bool now = k == playing;
        char num[16];
        snprintf(num, sizeof(num), "%d", k + 1);
        uint16_t ink = sel ? T->sel_text : T->text;
        text_right(BOT, FONT_12, 0, y + ty, 22, now ? "▶" : num, sel || now ? ink : T->sub);
        text(BOT, FONT_12, 26, y + ty, 216, name, ink);
    }
    if (gfx_chrome(BOT) == NULL)
        rect(BOT, 246, LIST_Y, 10, 192 - LIST_Y, T->bg);
    if (n > list_rows)
    {
        int track = 192 - LIST_Y - 4;
        int th = track * list_rows / n;
        if (th < 12)
            th = 12;
        scroll_thumb(LIST_Y + 2 + (track - th) * q_top / (n - list_rows), th);
    }
}

static app_action_t touch_queue(const app_model_t *m, uint32_t down, uint32_t held, uint32_t up,
                                int px, int py);

#include "ui_themes.inc"

// Equalizer page: header (back, selected band, on/off), preset and sound
// mode, and ten vertical sliders from -12 to +12 dB.
#define EQ_HDR_Y 24
#define EQ_PRE_Y 46
#define EQ_COL_X 8          // Slider columns: 24 px wide from here
#define EQ_COL_W 24
#define EQ_TOP 74           // +12 dB
#define EQ_MID 118          // 0 dB
#define EQ_BOT 162          // -12 dB
#define EQ_LABEL_Y 172
#define EQ_ONOFF_X 170
#define EQ_TONE_X 170

static int eq_y(int db)
{
    return EQ_MID - (db * (EQ_MID - EQ_TOP) + (db >= 0 ? 6 : -6)) / 12;
}

static void draw_eq(const app_model_t *m)
{
    int g = m->eq_gain[m->eq_sel];
    uint32_t key = hi(hi(hi(hi(17, m->eq_on), m->eq_sel), g), m->eq_running);
    if (changed(BOT, 1, key))
    {
        fill(BOT, 0, EQ_HDR_Y, 256, 20, T->bg);
        button(BOT, "seg54", 4, EQ_HDR_Y, 54, SET_H, false, TX("◀ 뒤로","◀ Back"));
        char t[40];
        snprintf(t, sizeof(t), "%s Hz  %+d dB", eq_band_label[m->eq_sel], g);
        str(BOT, FONT_12, 62, EQ_HDR_Y + 4, EQ_ONOFF_X - 66, t, T->text, CENTER, true);
        const char *eq_onoff_labels[] = {TX("끔","Off"), TX("켬","On")};
        segments(BOT, EQ_ONOFF_X, EQ_HDR_Y, 40, SET_H, eq_onoff_labels, 2, m->eq_on);
    }
    if (changed(BOT, 2, hi(hi(hi(18, m->eq_preset), m->eq_on), m->tone)))
    {
        fill(BOT, 0, EQ_PRE_Y, 256, 20, T->bg);
        button(BOT, "seg32", 4, EQ_PRE_Y, 32, SET_H, false, "◀");
        button(BOT, "seg32", 122, EQ_PRE_Y, 32, SET_H, false, "▶");
        str(BOT, FONT_12, 37, EQ_PRE_Y + 4, 84, eq_preset_name(m->eq_preset), m->eq_on ? T->text : T->sub, CENTER, true);
        pref_button(EQ_TONE_X, EQ_PRE_Y, 82, m->tone != TONE_OFF, tone_name(m->tone));
    }
    uint32_t k = hi(hi(19, m->eq_sel), m->eq_on);
    for (int b = 0; b < EQ_BANDS; b++)
        k = hi(k, (uint32_t)(m->eq_gain[b] + 64));
    if (!changed(BOT, 3, k))
        return;
    fill(BOT, 0, EQ_TOP - 6, 256, 192 - (EQ_TOP - 6), T->bg);
    bool chrome = gfx_chrome(BOT) != NULL;
    if (!chrome)
        rect(BOT, EQ_COL_X, EQ_MID, EQ_BANDS * EQ_COL_W, 1, T->line);
    uint16_t on_c = m->eq_on ? T->accent : T->sub;
    for (int b = 0; b < EQ_BANDS; b++)
    {
        int cx = EQ_COL_X + b * EQ_COL_W + EQ_COL_W / 2;
        if (!chrome)
            rrect(BOT, cx - 3, EQ_TOP - 3, 6, EQ_BOT - EQ_TOP + 6, T->line);
        int y = eq_y(m->eq_gain[b]);
        // Fill from 0 dB to the knob.
        int y0 = y < EQ_MID ? y : EQ_MID, y1 = y < EQ_MID ? EQ_MID : y;
        if (y1 > y0)
            rect(BOT, cx - 1, y0, 3, y1 - y0 + 1, on_c);
        if (!put(BOT, b == m->eq_sel ? "eq_knob_on" : "eq_knob", cx - 8, y - 4))
            rrect(BOT, cx - 8, y - 4, 16, 9, b == m->eq_sel ? T->accent_dark : T->button);
        str(BOT, FONT_12, cx - EQ_COL_W / 2, EQ_LABEL_Y, EQ_COL_W, eq_band_label[b],
            b == m->eq_sel ? T->accent : T->sub, CENTER, true);
    }
}

static void draw_settings(const app_model_t *m)
{
    if (m->eq_page) draw_eq(m);
    else draw_prefs(m);
}

static const char *bottom_chrome(const app_model_t *m)
{
    switch (m->mode)
    {
    case MODE_PLAYER: return "bot_play";
    case MODE_BROWSER: return m->list_flow ? "bot_flow" : "bot_list";
    case MODE_LIBRARY:
    case MODE_QUEUE: return "bot_list";
    default: return m->eq_page && skin_get("bot_eq") ? "bot_eq" : "bot_settings";
    }
}

#ifdef MUSIC_WIFI
#include "pc_ui.inc"
#endif

static int menu_icon(const menu_item_t *item)
{
    switch (item->act)
    {
    case ACT_SHOW_LIST: case ACT_LIST_OPEN: return IC_DIR;
    case ACT_SHOW_QUEUE: return IC_LIST;
    case ACT_LIBRARY: case ACT_LIBRARY_HOME: return IC_DISC;
    case ACT_SEARCH: return IC_FIND;
    case ACT_SCAN: case ACT_READ_CHECK: case ACT_PREPARE_SEEK: return IC_SCAN;
    case ACT_FAVORITE: return IC_STAR;
    case ACT_LOG_WRITE: case ACT_QUEUE_EXPORT: return IC_SAVE;
    case ACT_QUEUE_ADD: return item->arg ? IC_NEXT : IC_PLUS;
    case ACT_QUEUE_EDIT: return IC_MOVE;
    case ACT_QUEUE_NEXT: return IC_NEXT;
    case ACT_QUEUE_REMOVE: case ACT_LOOP_CLEAR: return IC_REMOVE;
    case ACT_MUTE_TOGGLE: return IC_MUTE;
    case ACT_STOP: return IC_REWIND;
    case ACT_LOOP: return IC_LOOP;
    case ACT_LOG_DETAIL: case ACT_SHOW_SETTINGS: return IC_METER;
    case ACT_DRIVES: return IC_DRIVE;
    case ACT_STUDIO: case ACT_STUDIO_FILE:
        switch (item->arg)
        {
        case STUDIO_HOME: return IC_DRAWER;
        case STUDIO_DESK: return IC_CLOCK;
        case STUDIO_TAPE: case STUDIO_SYNC: return IC_SONG;
        case STUDIO_STICKY: return IC_STICKY;
        case STUDIO_PAINT: return IC_PALETTE;
        case STUDIO_MEMO: return item->act == ACT_STUDIO ? IC_MEMO : IC_WRITE;
        default: return IC_WRITE;
        }
    case ACT_TRASH: return IC_BIN;
    case ACT_SCREENSHOT: return IC_SAVE;
    case ACT_WALL: case ACT_WALL_OFF: return IC_PALETTE;
    default: return IC_PLAY;
    }
}

// Two pages: a filled square for the one that is shown, and the way over.
static void menu_dots(int x, int page)
{
    for (int i = 0; i < 2; i++)
    {
        rect(BOT, x + i * 9, 8, 6, 6, T->tab_on_text);
        if (i != page) rect(BOT, x + i * 9 + 1, 9, 4, 4, blend(T->tab_on_text, T->accent, 170));
    }
}

static void draw_menu(const app_model_t *m)
{
    // Keep the same two-column hit targets. Repaint the two affected
    // buttons on cursor moves, restoring the skin behind alpha corners.
    const int page = m->menu_cursor / 8, pages = (m->menu_count + 7) / 8;
    uint32_t header = hi(hi(hi(hi(403, page), m->mode), m->menu_count), language_en);
    if (changed(BOT, 0, header))
    {
        fill(BOT, 0, 0, 256, 192, T->bg);
        if (!put_wide(BOT, "tab_on", 0, 0, 191))
            rect(BOT, 0, 0, 191, TAB_H, T->accent);
        const char *title = m->mode == MODE_QUEUE ? TX("대기열 편집","Edit queue") :
                            m->mode == MODE_LIBRARY ? TX("보관함 메뉴","Library menu") :
                            m->mode == MODE_BROWSER ? TX("목록 메뉴","Files menu") : TX("재생 메뉴","Player menu");
#ifdef MUSIC_WIFI
        skin_stamp(BOT,7,5,T->tab_on_text);
        str(BOT, FONT_12, 21, 5, pages > 1 ? 74 : 94, title, T->tab_on_text, pages > 1 ? LEFT : CENTER, false);
        if (pages > 1) menu_dots(98, page);
        pref_button(117, 1, 74, false, TX("Y PC 연결","Y PC Link"));
#else
        skin_stamp(BOT,10,5,T->tab_on_text);
        str(BOT, FONT_12, 24, 5, 160, title, T->tab_on_text, CENTER, false);
        if (pages > 1) menu_dots(168, page);
#endif
        pref_button(194, 1, 60, false, TX("B 닫기","B Close"));
        for (int i = 0; i < 8; ++i) region_set(BOT, 8+i, false);
    }
    for (int i = 0; i < 8 && page * 8 + i < m->menu_count; i++)
    {
        const menu_item_t *item = &m->menu[page * 8 + i];
        if (!item->name) continue;
        bool sel = m->menu_cursor == page * 8 + i;
        int icon=menu_icon(item);
        if (!changed(BOT, 8+i, hs(hi(hi(404, sel),icon), item->name))) continue;
        int x = 6 + 125 * (i % 2), y = 30 + 40 * (i / 2);
        fill(BOT, x, y, 119, 32, T->bg);
        if (!put_wide(BOT, sel ? "btn4_on" : "btn4_off", x, y, 119))
            rrect(BOT, x, y, 119, 32, sel ? T->accent : T->button);
        uint16_t ink=sel ? T->btn_on_text : T->btn_text;
        const char *label=item->name;
        bool compact=utext_width_font(FONT_12,label)>91;
        if (!compact) lcd_icon(x+8,y+10,icon,ink);
        str(BOT,FONT_12,x+(compact ? 3 : 24),y+(use_skin ? 9 : 10),
            compact ? 113 : 91,label,ink,compact ? CENTER : LEFT,!sel);
    }
}

static void draw_bottom(const app_model_t *m)
{
    static int last_mode = -1;
    int mode = m->mode * 4 + (m->list_flow != 0) + (m->eq_page ? 2 : 0);
    if (m->menu_count) mode += 100;
    if (m->theme_cursor >= 0) mode += 200;
    // The keyboard replaces the tab strip and uses its own row cache.
    if (m->mode==MODE_LIBRARY && m->library->page==LIB_KEYBOARD) mode+=400;
    if (pod_list(m)) mode+=800;
    bool repaint = use_chrome(BOT, pod_list(m) ? "bot_play" : m->menu_count ? "bot_settings" : bottom_chrome(m));
    if (mode != last_mode || repaint || !region_ok(BOT, 7))
    {
        last_mode = mode;
        invalidate(BOT);
        // Invalidating all regions below already restores their chrome.
        // Only the 3D stage and gaps around the EQ header need a base.
        if (!m->menu_count && m->mode == MODE_BROWSER && m->list_flow)
            fill(BOT, 0, LIST_Y, 256, FLOW_TEXT_Y - LIST_Y, T->bg);
        if (m->mode == MODE_SETTINGS && m->eq_page)
            fill(BOT, 0, TAB_H, 256, EQ_TOP - 6 - TAB_H, T->bg);
        region_set(BOT, 7, true);
    }
    if (pod_list(m)) { draw_tabs(m); draw_wheel(m); return; }
    if (m->menu_count) { draw_menu(m); return; }
    draw_tabs(m);
    if (m->theme_cursor >= 0)
        draw_theme_grid(m);
    else if (m->mode == MODE_PLAYER)
        draw_play(m);
    else if (m->mode == MODE_BROWSER)
    {
        if (m->list_flow)
            draw_flow(m);
        else
            draw_list(m);
    }
    else if (m->mode == MODE_QUEUE)
        draw_queue(m);
    else if (m->mode == MODE_LIBRARY)
        draw_library(m);
    else
        draw_settings(m);
}

// ---------------------------------------------------------------------------
// Themes

// Built-in cover placeholders for the flow (no file theme).
static void make_placeholder(uint16_t *buf, bool folder)
{
    for (int i = 0; i < 64 * 64; i++)
        buf[i] = T->accent_light;
#define PH(x0, y0, w, h) \
    for (int y = y0; y < (y0) + (h); y++) \
        for (int x = x0; x < (x0) + (w); x++) \
            buf[y * 64 + x] = T->accent
    if (folder)
    {
        PH(14, 20, 16, 8);
        PH(14, 24, 36, 24);
    }
    else
    {
        PH(20, 38, 12, 10);
        PH(29, 16, 3, 28);
        PH(29, 16, 12, 5);
    }
#undef PH
}

static uint16_t ph_note[64 * 64], ph_folder[64 * 64];

static void apply_theme(int i)
{
    cur_theme = i;
    use_skin = false;
    T = i == 1 ? &dark : &bright;
    if (skin_count() > 0 && skin_load(i, media_pump_audio))
    {
        const skin_colors_t *c = skin_colors();
        bool light_text = (c->text & 31) + ((c->text >> 5) & 31) * 2 + ((c->text >> 10) & 31) > 62;
        skinned = *(light_text ? &dark : &bright);
        if (c->bg) skinned.bg = c->bg;
        if (c->panel) skinned.panel = c->panel;
        if (c->button) skinned.button = c->button;
        skinned.on_accent = c->btn_on_text;
        skinned.text = c->text;
        skinned.sub = c->sub;
        skinned.accent = c->hilite;
        skinned.accent_dark = c->hilite;
        skinned.accent_light = c->line;
        skinned.line = c->line;
        skinned.bar_text = c->bar_text;
        skinned.btn_text = c->btn_text;
        skinned.btn_on_text = c->btn_on_text;
        skinned.tab_text = c->tab_text;
        skinned.tab_on_text = c->tab_on_text;
        skinned.sel_text = c->sel_text;
        skinned.scroll = c->scroll;
        skinned.shadow = c->shadow;
        skinned.lock_text = c->lock_text;
        T = &skinned;
        use_skin = true;
    }
    click_wheel = use_skin && !strcmp(skin_id(i),"ipod");
    wheel_seek = false;
    wheel.button=wheel.seconds=0;
    set_motif(use_skin ? skin_id(i) : i ? "matte" : "crystal");
    gfx_use_images(use_skin);
    media_set_art(ART, T->accent_light);
    utext_set_font(FONT_12, use_skin ? skin_font(0) : NULL);
    utext_set_font(FONT_16, use_skin ? skin_font(1) : NULL);
    // Everything is repainted; art is decoded again on the new background.
    chrome_name[TOP] = chrome_name[BOT] = NULL;
    invalidate(TOP);
    invalidate(BOT);

    const skin_img_t *note = use_skin ? skin_get("cover_note") : NULL;
    const skin_img_t *folder = use_skin ? skin_get("cover_folder") : NULL;
    if (note == NULL || folder == NULL || note->w != 64 || note->h != 64 || folder->w != 64 || folder->h != 64)
    {
        make_placeholder(ph_note, false);
        make_placeholder(ph_folder, true);
        flow_set_style(ph_note, ph_folder, T->line, 22, 0);
    }
    else
    {
        const skin_colors_t *c = skin_colors();
        flow_set_style(note->px, folder->px, c->cover_frame ? c->cover_frame : c->line,
                       c->cover_shade, c->cover_gloss);
    }
}

// ---------------------------------------------------------------------------
// ui.h

void ui_init(void)
{
    media_init();
    uit_init();
    flow_init();
    // One allocation for the whole run, before anything can fragment the
    // heap. Without it the bottom screen is drawn in place as before.
    gfx_set_buffer(BOT, aligned_alloc(32, 256 * 192 * sizeof(uint16_t)));
    bottom_buffered = gfx_compose(BOT, false);
}

bool ui_pick_theme(int i)
{
    if (skin_count() && !skin_load(i, media_pump_audio)) return false;
    // Switch all font, texture and chrome pointers in the same input event.
    apply_theme(i);
    return true;
}

void ui_cancel_touch(void)
{
    theme_tiles_pending = false;
    wheel.button = wheel.seconds = 0;
    if (flow_dragging) flow_drag(FLOW_NO_DRAG);
    flow_dragging = flow_touch = seek_drag = false;
    list_touch = list_drag = sb_drag = false;
    q_touch = q_drag = library_touch = library_drag = false;
    view_pressed = false;
    eq_drag = -1;
    pressed = 0;
}

void ui_wall_changed(void) { chrome_name[TOP] = NULL; invalidate(TOP); }

void ui_repaint(void)
{
    ui_cancel_touch();
    key_redraw = 0;
    // A composed bottom screen is replaced in one pass by the next draw.
    // Blanking it here showed a black frame on every wake, panel and
    // language change.
    uit_repaint(bottom_buffered);
    gfx_wipe(BOT);
    bottom_wipe = bottom_buffered;
    diag_top = false;
    page_shown = false;
    invalidate(TOP);
    invalidate(BOT);
}

void ui_fatal(const char *msg)
{
    // The message may come while the screens are off.
    powerOn(POWER_2D_A | POWER_2D_B);
    powerOn(PM_BACKLIGHT_BOTTOM | PM_BACKLIGHT_TOP);
    flow_show(false);
    uit_fatal(msg);
}

bool ui_busy(void)
{
    return studio_busy() || key_redraw || (theme_tiles_pending && !player_loading() && player_background_ready()) ||
           wheel.button || library_touch || seek_drag || list_touch || sb_drag || q_touch || flow_touch || pressed || (flow_on && flow_moving()) ||
           eq_drag >= 0;
}

bool ui_eq_available(void)
{
    return true;  // The built-in layout also draws sliders and knobs.
}

int ui_list_page(void)
{
    return flow_on ? 5 : list_rows;
}

void ui_draw(const app_model_t *m)
{
    if (!m->screens_visible || page_shown)
        return;
    if (m->theme != cur_theme)
        apply_theme(m->theme);
    bool want_flow = !click_wheel && !m->saver && !m->menu_count && m->mode == MODE_BROWSER && m->list_flow;
#ifdef MUSIC_WIFI
    if (pc_visible()) want_flow=false;
#endif
    if (want_flow != flow_on)
    {
        flow_on = want_flow;
        flow_show(want_flow);
    }
    if (m->saver) { bottom_direct(); draw_saver(m); return; }
    if (m->mode == MODE_STUDIO)
    {
        if (diag_top) { uit_clear(TOP); diag_top = false; }
        studio_draw(m);
        bottom_wipe = false;
        return;
    }
    if (m->mode == MODE_READER || m->mode == MODE_MOVIE)
    {
        if (diag_top) { uit_clear(TOP); diag_top = false; }
        bottom_direct();
        if (m->mode == MODE_READER) draw_reader(m);
        else draw_movie(m);
        return;
    }
#ifdef MUSIC_WIFI
    if (pc_visible())
    {
        // Reopening the lid repaints both displays. Leave time to drain
        // the live input between displays, before its 32 ms burst limit.
#ifdef MUSIC_USB
        if (usb_waits()) return;
        if (pico_usb_speaker()) pico_usb_pump();
        use_chrome(BOT,usb_chrome(m));
        media_update(m,true);
        usb_top(m);
#else
        use_chrome(BOT,"bot_settings");
        media_update(m,true);
        draw_top(m);
#endif
#ifdef MUSIC_USB
        if (pico_usb_speaker()) pico_usb_pump();
#endif
        bottom_begin();
        draw_pc(m);
        bottom_end();
        theme_tiles_pending=false;
        return;
    }
#endif
    media_update(m, true);
    if (flow_on) flow_frame(m->br);
    motion_clock(m);
    draw_top(m);
    theme_tiles_pending = false;
    bottom_begin();
    draw_bottom(m);
#ifdef REG_VCOUNT
    // Even when composition began in VBlank, the LCD can be reading a
    // key by the time the copy starts. Keep the previous complete frame.
    // Keep input and decoding running and bound the delay under heavy load.
    if (key_redraw < 3 && m->mode==MODE_LIBRARY && m->library->page==LIB_KEYBOARD &&
        !m->menu_count && REG_VCOUNT < 192 && gfx_defer(BOT))
    {
        ++key_redraw;
        return;
    }
#endif
    bottom_end();
}

bool ui_rest(const app_model_t *m)
{
    enum { CALM = 6 };                  // turns without a touch or a movement
    static int calm, mode = -1;
    const bool still = mode == (int)app_mode() && !(keysHeld() & ~KEY_LID) && !m->menu_count && !ui_busy();
    mode = app_mode();
    calm = still ? calm + (calm < CALM) : 0;
    if (mode == MODE_STUDIO) return false;      // the toys ask for themselves
    if (mode == MODE_READER || mode == MODE_MOVIE || page_shown)
    {
        cover_drop();
        return false;
    }
#ifdef MUSIC_WIFI
    if (pc_visible()) { cover_drop(); return false; }
#endif
    if (calm < CALM || m->saver || m->pc || pod_list(m)) return false;
    const bool np = media_np_ok, pv = media_pv_ok, words = media_pv_loaded;
    const bool more = media_update(m, false);
    if (!more && flow_on && media_can_slow(m) && !media_enough() &&
        (media_pv_loaded || !m->br->count || m->br->entries[m->br->cursor].dir))
        flow_work(m->br, !m->economy);
    return np != media_np_ok || pv != media_pv_ok || words != media_pv_loaded;
}

void ui_startup(const app_model_t *m)
{
    if (m->theme != cur_theme)
        apply_theme(m->theme);
}

static app_action_t act(action_t a, int32_t arg)
{
    app_action_t r = { a, arg };
    return r;
}

static bool in(int px, int py, int x, int y, int w, int h)
{
    return px >= x && px < x + w && py >= y && py < y + h;
}

// 128 angular units per revolution. Interpolate within octants without
// floating point or division by zero. A turn must never release as a tap.
static int wheel_angle(int x,int y)
{
    int ax=abs(x), ay=abs(y);
    if (!ax && !ay) return 0;
    int a=ax>=ay ? (ay*16+ax/2)/ax : 32-(ax*16+ay/2)/ay;
    if (x<0) a=64-a;
    return y<0 ? 128-a : a;
}

static app_action_t touch_wheel(const app_model_t *m,uint32_t down,uint32_t held,uint32_t up,int px,int py)
{
    int x=px-128, y=py-108, rr=x*x+y*y;
    if (down & KEY_TOUCH)
    {
        wheel.turned=false;
        wheel.button=wheel.carry=wheel.seconds=0;
        if (rr>78*78)
        {
            if (px<52 && py<71) return act(ACT_FAVORITE,0);
            if (px>=204 && py<71 && m->np.valid) return act(ACT_LOOP,0);
            if (px<52 && py>=144) return act(ACT_REPEAT_SET,(m->repeat+1)%REPEAT_COUNT);
            if (px>=204 && py>=144) return act(ACT_SHUFFLE_SET,!m->shuffle);
            return act(ACT_NONE,0);
        }
        wheel.button=rr<=29*29 ? 5 : abs(x)>abs(y) ? (x<0 ? 1 : 3) : (y<0 ? 4 : 2);
        if (wheel.button!=5) wheel.angle=wheel_angle(x,y);
    }
    else if ((held & KEY_TOUCH) && wheel.button)
    {
        if (rr>86*86 || (wheel.button==5 ? rr>35*35 : rr<22*22))
        {
            wheel.button=wheel.seconds=0;
            return act(ACT_NONE,0);
        }
        if (wheel.button==5) return act(ACT_NONE,0);
        int angle=wheel_angle(x,y);
        int delta=((angle-wheel.angle+192)%128)-64;
        wheel.angle=angle;
        if (abs(delta)>32) { wheel.button=wheel.seconds=0; return act(ACT_NONE,0); }
        wheel.carry+=delta;
        int steps=wheel.carry/6;
        if (steps)
        {
            wheel.turned=true;
            wheel.carry-=6*steps;
            if (pod_list(m))
                return act(m->pod_home ? ACT_MENU_MOVE : m->mode==MODE_LIBRARY ? ACT_LIBRARY_Y :
                           m->mode==MODE_QUEUE ? ACT_QUEUE_MOVE : ACT_LIST_MOVE,steps);
            if (!wheel_seek) return act(ACT_VOLUME,steps);
            int target=wheel.seconds+steps*5;
            wheel.seconds=target < -3600 ? -3600 : target > 3600 ? 3600 : target;
        }
    }
    if ((up & KEY_TOUCH) && wheel.button)
    {
        int button=wheel.button, seconds=wheel.seconds;
        wheel.button=wheel.seconds=0;
        if (wheel.turned) return seconds ? act(ACT_SEEK_REL,seconds) : act(ACT_NONE,0);
        if (button==4 || (pod_list(m) && button==5))
        {
            wheel_seek=false;
            if (button==5)
                return act(m->pod_home ? ACT_MENU_GO : m->mode==MODE_LIBRARY ? ACT_LIBRARY_SELECT :
                           m->mode==MODE_QUEUE ? ACT_POD_PLAY : ACT_LIST_OPEN,-1);
            if (m->pod_home) return act(ACT_MENU,0);
            if (m->mode==MODE_LIBRARY && m->library->page!=LIB_HOME) return act(ACT_LIBRARY_BACK,0);
            if (m->mode==MODE_BROWSER && *m->br->cwd)
                return act(ACT_LIST_UP,0);
            return act(ACT_POD_HOME,m->mode==MODE_BROWSER ? 2 : m->mode==MODE_QUEUE ? 1 : 0);
        }
        if (button==5) wheel_seek=!wheel_seek;
        else
        {
            wheel_seek=false;
            return act(button==1 ? ACT_PREV : button==3 ? ACT_NEXT :
                       ACT_PLAY_PAUSE,0);
        }
    }
    return act(ACT_NONE,0);
}

static app_action_t touch_play(const app_model_t *m, uint32_t down, uint32_t held, uint32_t up,
                               int px, int py)
{
    const now_playing_t *np = &m->np;
    if (up & KEY_TOUCH)
        pressed = 0;
    if ((down & KEY_TOUCH) && px < 28 && py < 40) return act(ACT_FAVORITE, 0);
    if ((down & KEY_TOUCH) && px >= 199 && py < 40) return act(ACT_MENU, 1);
    if ((down & KEY_TOUCH) && px >= 177 && py < 40 && np->valid) return act(ACT_STUDIO, STUDIO_STICKY);
    if ((down & KEY_TOUCH) && in(px, py, 86, 56, 84, 19) && np->valid) return act(ACT_LOOP, 0);
    if ((down & KEY_TOUCH) && in(px, py, 0, 38, 256, 18) && np->len_ms)
        seek_drag = true;
    if (seek_drag && (held & KEY_TOUCH))
    {
        int x = px < 12 ? 0 : px > 244 ? 232 : px - 12;
        seek_ms = (uint32_t)((uint64_t)np->len_ms * x / 232);
    }
    if (seek_drag && (up & KEY_TOUCH))
    {
        seek_drag = false;
        return act(ACT_SEEK_TO, (int32_t)seek_ms);
    }
    if (!(down & KEY_TOUCH) || seek_drag)
        return act(ACT_NONE, 0);
    if (in(px, py, 12, 78, 64, 56))
    {
        pressed = 1;
        return act(ACT_PREV, 0);
    }
    if (in(px, py, 92, 78, 72, 56))
    {
        pressed = 2;
        return act(ACT_PLAY_PAUSE, 0);
    }
    if (in(px, py, 180, 78, 64, 56))
    {
        pressed = 3;
        return act(ACT_NEXT, 0);
    }
    if (py >= 154 && py < 186)
    {
        int i = (px - 8) / 61;
        if (i == 0) return act(ACT_REPEAT_SET, (m->repeat + 1) % REPEAT_COUNT);
        if (i == 1) return act(ACT_SHUFFLE_SET, !m->shuffle);
        if (i == 2) return act(ACT_VOLUME, -1);
        if (i == 3) return act(ACT_VOLUME, 1);
    }
    return act(ACT_NONE, 0);
}

// Header buttons shared by both list views.
static bool touch_list_header(const app_model_t *m, int px, int py, app_action_t *out)
{
    if (py < TAB_H || py >= LIST_Y)
        return false;
    if (px < 60)
        *out = act(ACT_LIST_UP, 0);
    else if (px >= 204)
        *out = act(ACT_LIST_VIEW, !m->list_flow);
    else if (px >= 148)
        *out = act(ACT_MENU, 1);
    else
        *out = act(ACT_NONE, 0);
    return true;
}

static app_action_t touch_flow(const app_model_t *m, uint32_t down, uint32_t held, uint32_t up,
                               int px, int py)
{
    browser_t *br = m->br;
    if (down & KEY_TOUCH)
    {
        app_action_t a;
        if (touch_list_header(m, px, py, &a))
            return a;
        if (py >= FLOW_TEXT_Y)
            return br->count ? act(ACT_LIST_OPEN, br->cursor) : act(ACT_NONE, 0);
        flow_touch = true;
        flow_dragging = false;
        flow_x0 = flow_last_x = px;
        flow_pos0 = flow_pos();
        flow_vel = 0;
        return act(ACT_NONE, 0);
    }
    if (!flow_touch)
        return act(ACT_NONE, 0);
    int max = br->count > 0 ? (br->count - 1) * 256 : 0;
    if (up & KEY_TOUCH)
    {
        flow_touch = false;
        if (flow_dragging)
        {
            flow_drag(FLOW_NO_DRAG);
            // A flick carries on a few covers.
            int extra = abs(flow_vel) >= 4 ? -flow_vel * 5 / FLOW_PX : 0;
            int e = ((flow_pos() + 128) >> 8) + extra;
            e = e < 0 ? 0 : e >= br->count ? br->count - 1 : e;
            return e != br->cursor ? act(ACT_LIST_SELECT, e) : act(ACT_NONE, 0);
        }
        int e = flow_hit(br, px, py);
        if (e < 0)
            return act(ACT_NONE, 0);
        return e == br->cursor ? act(ACT_LIST_OPEN, e) : act(ACT_LIST_SELECT, e);
    }
    if (held & KEY_TOUCH)
    {
        int dx = px - flow_x0;
        flow_vel = px - flow_last_x;
        flow_last_x = px;
        if (!flow_dragging && (dx > 6 || dx < -6))
            flow_dragging = true;
        if (flow_dragging)
        {
            int p = flow_pos0 - dx * 256 / FLOW_PX;
            p = p < 0 ? 0 : p > max ? max : p;
            flow_drag(p);
            int e = (p + 128) >> 8;
            if (e != br->cursor)
                return act(ACT_LIST_SELECT, e);
        }
    }
    return act(ACT_NONE, 0);
}

static app_action_t touch_list(const app_model_t *m, uint32_t down, uint32_t held, uint32_t up,
                               int px, int py)
{
    if (m->list_flow)
        return touch_flow(m, down, held, up, px, py);
    browser_t *br = m->br;
    list_geometry(m);
    if (down & KEY_TOUCH)
    {
        app_action_t a;
        if (touch_list_header(m, px, py, &a))
            return a;
        if (px >= 240 && py >= LIST_Y)
            sb_drag = true;
        else if (py >= LIST_Y)
        {
            list_touch = true;
            list_drag = false;
            touch_y0 = py;
            top0 = br->top;
            touch_idx = br->top + (py - LIST_Y) / list_h;
        }
    }
    if (sb_drag)
    {
        if (up & KEY_TOUCH)
        {
            sb_drag = false;
            return act(ACT_NONE, 0);
        }
        if (br->count > list_rows)
        {
            int t = (py - LIST_Y) * br->count / (192 - LIST_Y) - list_rows / 2;
            if (t != br->top)
                return act(ACT_LIST_TOP, t);
        }
        return act(ACT_NONE, 0);
    }
    if (!list_touch)
        return act(ACT_NONE, 0);
    if (up & KEY_TOUCH)
    {
        list_touch = false;
        if (list_drag || touch_idx >= br->count)
            return act(ACT_NONE, 0);
        return touch_idx == br->cursor ? act(ACT_LIST_OPEN, touch_idx) : act(ACT_LIST_SELECT, touch_idx);
    }
    if (held & KEY_TOUCH)
    {
        int dy = py - touch_y0;
        if (!list_drag && (dy > 6 || dy < -6))
            list_drag = true;
        if (list_drag)
        {
            int t = top0 - dy / list_h;
            if (t != br->top)
                return act(ACT_LIST_TOP, t);
        }
    }
    return act(ACT_NONE, 0);
}

static int eq_db_at(int py)
{
    int d = EQ_MID - py;
    int db = (d * 12 + (d >= 0 ? 1 : -1) * (EQ_MID - EQ_TOP) / 2) / (EQ_MID - EQ_TOP);
    return db < EQ_MIN_DB ? EQ_MIN_DB : db > EQ_MAX_DB ? EQ_MAX_DB : db;
}

static app_action_t touch_eq(const app_model_t *m, uint32_t down, uint32_t held, uint32_t up, int px, int py)
{
    if (up & KEY_TOUCH)
    {
        eq_drag = -1;
        return act(ACT_NONE, 0);
    }
    if (down & KEY_TOUCH)
    {
        int i;
        if (py >= EQ_HDR_Y && py < EQ_HDR_Y + SET_H)
        {
            if (px < 58)
                return act(ACT_EQ_PAGE, 0);
            if ((i = segment_hit(px, EQ_ONOFF_X, 40, 2)) >= 0)
                return act(ACT_EQ_ON, i);
            return act(ACT_NONE, 0);
        }
        if (py >= EQ_PRE_Y && py < EQ_PRE_Y + SET_H)
            return px < 162 ? act(ACT_EQ_PRESET_STEP, px < 40 ? -1 : 1) : act(ACT_TONE_STEP, 1);
        if (py >= EQ_TOP - 10 && py < EQ_LABEL_Y + 14 && px >= EQ_COL_X && px < EQ_COL_X + EQ_BANDS * EQ_COL_W)
        {
            eq_drag = (px - EQ_COL_X) / EQ_COL_W;
            // The labels only select the band.
            if (py >= EQ_LABEL_Y)
            {
                int b = eq_drag;
                eq_drag = -1;
                return act(ACT_EQ_SELECT, b);
            }
        }
    }
    if (eq_drag >= 0 && (held & KEY_TOUCH))
    {
        int db = eq_db_at(py);
        if (db != m->eq_gain[eq_drag] || m->eq_sel != eq_drag || !m->eq_on)
            return act(ACT_EQ_BAND, eq_drag * 256 + (db - EQ_MIN_DB));
    }
    return act(ACT_NONE, 0);
}

static app_action_t touch_settings(const app_model_t *m, int px, int py)
{
    if (m->theme_cursor >= 0)
    {
        if (in(px, py, 2, 163, 58, 28)) return act(ACT_THEME_PICKER, 0);
        if (in(px, py, 60, 163, skin_count() > 9 ? 125 : 192, 28))
            return act(ACT_THEME, m->theme_cursor);
        if (skin_count() > 9 && in(px, py, 185, 163, 69, 28))
            return act(ACT_THEME_MOVE, px < 219 ? -9 : 9);
        int x = px - PICK_X, y = py - PICK_Y;
        if (x >= 0 && y >= 0 && x < PICK_DX * 3 && y < PICK_DY * 3 &&
            x % PICK_DX < PICK_W && y % PICK_DY < PICK_H)
        {
            int item = m->theme_cursor / 9 * 9 + y / PICK_DY * 3 + x / PICK_DX;
            if (item < skin_count()) return act(ACT_THEME, item);
        }
        return act(ACT_NONE, 0);
    }
    return touch_prefs(m, px, py);
}

static app_action_t touch_queue(const app_model_t *m, uint32_t down, uint32_t held, uint32_t up,
                                int px, int py)
{
    list_geometry(m);
    int n = player_queue_len();
    if (down & KEY_TOUCH)
    {
        if (in(px, py, 110, TAB_H, 64, LIST_Y - TAB_H))
            return m->queue_edit ? act(ACT_QUEUE_EDIT, 0) : act(ACT_MENU, 1);
        if (in(px, py, 176, TAB_H, 80, LIST_Y - TAB_H))
            return act(ACT_SHUFFLE_SET, !m->shuffle);
        if (py >= LIST_Y)
        {
            q_touch = true;
            q_drag = false;
            q_y0 = py;
            q_top0 = q_top;
        }
    }
    if (!q_touch)
        return act(ACT_NONE, 0);
    if (up & KEY_TOUCH)
    {
        q_touch = false;
        bool was_drag = q_drag;
        q_drag = false;
        int k = q_top + (q_y0 - LIST_Y) / list_h;
        if (was_drag || k >= n)
            return act(ACT_NONE, 0);
        return act(ACT_QUEUE_PLAY, k);
    }
    if (held & KEY_TOUCH)
    {
        int dy = py - q_y0;
        if (!q_drag && (dy > 6 || dy < -6))
            q_drag = true;
        if (q_drag)
            q_top = q_top0 - dy / list_h;
    }
    return act(ACT_NONE, 0);
}

app_action_t ui_touch(const app_model_t *m, uint32_t down, uint32_t held, uint32_t up)
{
    touchPosition tp = { 0 };
    if (held & KEY_TOUCH)
        touchRead(&tp);
    static int px, py;
    if (held & KEY_TOUCH)
    {
        px = tp.px;
        py = tp.py;
    }

    if (click_wheel && (down & KEY_TOUCH)) wheel.button=wheel.seconds=0;
    if ((down & KEY_TOUCH) && (px >= 256 || py >= 192 || px < 0 || py < 0)) return act(ACT_NONE, 0);
    if (m->mode == MODE_READER || m->mode == MODE_MOVIE)
        return view_touch(m, px, py, down, up);
    if (m->pod_home)
    {
        if ((down & KEY_TOUCH) && py<TAB_H) return act(ACT_MENU,0);
        return touch_wheel(m,down,held,up,px,py);
    }
    if (m->menu_count)
    {
        if (!(down & KEY_TOUCH)) return act(ACT_NONE, 0);
#ifdef MUSIC_WIFI
        if (py < 29 && px >= 116 && px < 192) return act(ACT_WIFI,0);
#endif
        // The name of the menu turns its page, like the edge of the D-pad.
        if (py < 29 && px < 192 && m->menu_count > 8) return act(ACT_MENU_MOVE, m->menu_cursor < 8 ? 8 : -8);
        if (py < 29) return act(ACT_MENU, 0);
        int item = ((py - 29) / 40) * 2 + (px >= 128) + m->menu_cursor / 8 * 8;
        return item < m->menu_count ? act(ACT_MENU_GO, item) : act(ACT_MENU, 0);
    }
    // The stylus keyboard replaces the tab strip and takes every touch.
    if (m->mode == MODE_LIBRARY && m->library->page == LIB_KEYBOARD)
        return touch_library(m, down, held, up, px, py);
    // Tabs
    if ((down & KEY_TOUCH) && py < TAB_H)
    {
        int i = px / 64;
        if (i == 0) return act(ACT_SHOW_PLAYER, 0);
        if (i == 1) return m->mode == MODE_BROWSER ? act(ACT_LIBRARY, 1) : act(ACT_SHOW_LIST, 0);
        if (i == 2) return act(ACT_SHOW_QUEUE, 0);
        return act(ACT_SHOW_SETTINGS, 1);
    }
    if (pod_list(m) || (m->mode == MODE_PLAYER && click_wheel))
        return touch_wheel(m,down,held,up,px,py);
    if (m->mode == MODE_LIBRARY)
        return touch_library(m, down, held, up, px, py);
    if (m->mode == MODE_PLAYER)
        return touch_play(m, down, held, up, px, py);
    if (m->mode == MODE_BROWSER)
        return touch_list(m, down, held, up, px, py);
    if (m->mode == MODE_QUEUE)
        return touch_queue(m, down, held, up, px, py);
    if (m->eq_page)
        return touch_eq(m, down, held, up, px, py);
    if (down & KEY_TOUCH)
        return touch_settings(m, px, py);
    return act(ACT_NONE, 0);
}

#include "ui_kit.inc"
