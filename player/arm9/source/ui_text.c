// Text UI: an 8x8 console per screen (BG0) plus 12 px Unicode lines (utext,
// BG2) for titles and file names. Draws only from the app model and turns
// touches into actions. Also the diagnostics view for development.

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <nds.h>

#include "ui_text.h"
#include "opening.h"
#ifdef MUSIC_USB
#include "pico.h"
#endif
#include "utext.h"
#include "formats.h"

// File list: 12 px Unicode lines, 14 px apart, below a 14 px header.
#define LIST_ROWS 11
#define LIST_Y0 14
#define LIST_DY 14

enum { SCREEN_TOP, SCREEN_BOTTOM };

static PrintConsole top, bottom;
static int last_mode = -1;

// Seek bar drag state
static bool dragging;
static uint32_t drag_ms;

static const char *headroom_names[] = { "0dB", "-1dB", "-3dB" };

// Per-mille value -> the two arguments of "%lu.%lu".
#define PM(v) (unsigned long)((v) / 10), (unsigned long)((v) % 10)

// ---------------------------------------------------------------------------
// Text output

// Console output is slow (it cost 10-39% of the ARM9 when every row was
// reprinted at 10 Hz), so each screen keeps the last text of every row and
// only rows that changed are printed.
static int cur_screen;
static char row_cache[2][24][128];

static void select_screen(int s)
{
    consoleSelect(s == SCREEN_TOP ? &top : &bottom);
    cur_screen = s;
}

static void clear_screen(int s)
{
    select_screen(s);
    consoleClear();
    memset(row_cache[s], 0, sizeof(row_cache[s]));
    utext_clear(s);
}

// Prints one full row (padded, so no clearing/flicker is needed).
static void row(int y, const char *fmt, ...)
{
    char buf[96], out[128];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    // The last row is 31 wide to avoid scrolling the console.
    int width = y == 23 ? 31 : 32;
    // Copy up to 'width' visible columns; ANSI escapes take no columns.
    int cols = 0, o = 0;
    for (const char *s = buf; *s && o < (int)sizeof(out) - 40; s++)
    {
        if (*s == '\x1b')
        {
            while (*s && o < (int)sizeof(out) - 40)
            {
                out[o++] = *s;
                if ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z'))
                    break;
                s++;
            }
            if (!*s)
                break;
            continue;
        }
        if (cols < width)
        {
            out[o++] = *s;
            cols++;
        }
    }
    while (cols < width)
    {
        out[o++] = ' ';
        cols++;
    }
    out[o] = '\0';
    char *cached = row_cache[cur_screen][y];
    if (strcmp(cached, out) == 0)
        return;
    strcpy(cached, out);
    printf("\x1b[%d;0H%s", y, out);
}

static void fmt_time(char *out, uint32_t ms)
{
    uint32_t s = ms / 1000;
    if (s >= 3600)
        sprintf(out, "%lu:%02lu:%02lu", s / 3600, (s / 60) % 60, s % 60);
    else
        sprintf(out, "%02lu:%02lu", s / 60, s % 60);
}

static void meter(char *out, int width, uint16_t peak)
{
    // -40..0 dBFS over 'width' characters.
    float db = peak ? 20.0f * log10f(peak / 32768.0f) : -99.0f;
    int n = (int)((db + 40.0f) * width / 40.0f + 0.5f);
    if (n < 0)
        n = 0;
    if (n > width)
        n = width;
    for (int i = 0; i < width; i++)
        out[i] = i < n ? (i >= width - 1 && peak >= 32767 ? '!' : '#') : '.';
    out[width] = '\0';
}

// ---------------------------------------------------------------------------
// Setup

static int top_layers(void)
{
    videoSetModeSub(MODE_5_2D);
    consoleInit(&top, 0, BgType_Text4bpp, BgSize_T_256x256, 0, 1, false, true);
    return bgInitSub(2, BgType_Bmp16, BgSize_B16_256x256, 2, 0);
}

void uit_init(void)
{
    // The main engine (the only one with 3D, for the cover flow) drives the
    // bottom screen. Each screen: text console (map at 0 KB, font at 16 KB)
    // over a 16-bit bitmap on BG2 (32..128 KB) for Unicode text. Bottom:
    // 3D on BG0, console on BG1. Top (sub engine): console on BG0.
    videoSetMode(MODE_5_3D);
    lcdMainOnBottom();
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankC(VRAM_C_SUB_BG);
    const int bg_top = top_layers();
    consoleInit(&bottom, 1, BgType_Text4bpp, BgSize_T_256x256, 0, 1, true, true);
    int bg_bottom = bgInit(2, BgType_Bmp16, BgSize_B16_256x256, 2, 0);
    utext_init(bg_top, bg_bottom);
    select_screen(SCREEN_TOP);
}

void uit_top(void)
{
    top_layers();
    clear_screen(SCREEN_TOP);
}

void uit_repaint(bool keep_bottom)
{
    clear_screen(SCREEN_TOP);
    if (keep_bottom)
    {
        // The caller composes the whole bottom bitmap off screen and shows
        // it in one pass. Blanking the LCD bitmap first would be visible
        // until then.
        select_screen(SCREEN_BOTTOM);
        consoleClear();
        memset(row_cache[SCREEN_BOTTOM], 0, sizeof(row_cache[SCREEN_BOTTOM]));
        utext_forget(SCREEN_BOTTOM);
    }
    else
        clear_screen(SCREEN_BOTTOM);
    last_mode = -1;
}

void uit_fatal(const char *msg)
{
    if (isDSiMode()) opening_stop();    // its code is out of reach in DS mode
    clear_screen(SCREEN_TOP);
    printf("DSi Fliptune\n\n\x1b[31mCANNOT START\x1b[39m\n\n%s\n", msg);
    while (1)
        swiWaitForVBlank();
}

bool uit_busy(void)
{
    return dragging;
}

int uit_list_page(void)
{
    return LIST_ROWS;
}

// ---------------------------------------------------------------------------
// Screens

static void draw_top(const app_model_t *m)
{
    const now_playing_t *np = &m->np;
    const audio_status_t *st = &m->st;
    select_screen(SCREEN_TOP);

    char t[64], a[64];
    row(0, "\x1b[36mDSi Fliptune\x1b[39m  v" APP_VERSION);
    row(1, "--------------------------------");
    if (np->valid)
    {
        const char *name = format_label(np->path);
        for (int y = 2; y <= 6; y++)
            row(y, "");
        utext_line(SCREEN_TOP, 0, 0, 16, 256,
                   np->info.tags.title[0] ? np->info.tags.title : name, UTEXT_WHITE);
        utext_line(SCREEN_TOP, 1, 0, 29, 256, np->info.tags.artist, UTEXT_WHITE);
        utext_line(SCREEN_TOP, 2, 0, 42, 256, np->info.tags.album, UTEXT_WHITE);
        row(7, "%s %d.%dkHz %dbit %s %dk%s", np->info.codec, np->info.rate / 1000,
            (np->info.rate % 1000) / 100, np->info.bits,
            np->info.channels == 1 ? "mono" : "st", np->info.kbps, np->info.vbr ? "v" : "");
        row(8, "SRC %d/%d %dtap TPDF %s%s", np->src_L, np->src_M, np->src_taps,
            headroom_names[m->headroom_step], np->info.gapless ? " gapless" : "");
        char pos[16], len[16];
        fmt_time(pos, np->pos_ms);
        fmt_time(len, np->len_ms);
        const char *s = np->state == PS_PLAYING ? "PLAY" : np->state == PS_PAUSED ? "PAUSE" : "STOP";
        row(10, " %s / %s   %-5s  %d/%d", pos, len, s, np->index + 1, np->count);
    }
    else
    {
        for (int y = 2; y <= 10; y++)
            row(y, "");
        for (int i = 0; i < 3; i++)
            utext_line(SCREEN_TOP, i, 0, 16 + 13 * i, 256, "", UTEXT_WHITE);
        row(3, "Select a file on the");
        row(4, "touch screen to play.");
    }
    // CPU figures are per mille of the ARM9 (shown as xx.x %).
    uint32_t dec_sum = 0;
    for (int i = PROF_MP3_HEADER; i <= PROF_IO; i++)
        dec_sum += m->cpu_prof[i];
    uint32_t etc = m->cpu_dec > dec_sum ? m->cpu_dec - dec_sum : 0;
    if (st->backend == AUDIO_BACKEND_SPU)
    {
        row(9, "Out 47.6kHz 16bit SPU x1 (NITRO)");
        // Decode: Huffman, dequant, IMDCT, subband, rest (header, glue, read).
        row(11, "hf%lu.%lu dq%lu.%lu im%lu.%lu sb%lu.%lu etc%lu.%lu",
            PM(m->cpu_prof[PROF_MP3_HUFFMAN]), PM(m->cpu_prof[PROF_MP3_DEQUANT]),
            PM(m->cpu_prof[PROF_MP3_IMDCT]), PM(m->cpu_prof[PROF_MP3_SUBBAND]), PM(etc));
        // Resampling: filter, input packing, FIFO copy; storage reads.
        row(12, "pull%lu.%lu push%lu.%lu fifo%lu.%lu io%lu.%lu",
            PM(m->cpu_prof[PROF_SRC_PULL]), PM(m->cpu_prof[PROF_SRC_PUSH]),
            PM(m->cpu_prof[PROF_FIFO]), PM(m->cpu_prof[PROF_IO]));
        row(13, "Buf %lu.%lus OUT %lums Undr%u Late%u",
            st->fifo_level / 47605, (st->fifo_level % 47605) * 10 / 47605,
            st->out_level * 1000 / 47605, st->underruns, st->late);
    }
    else
    {
        row(9, "Out 47.6kHz 16bit DSP-only I2S");
        row(11, "chk %lu bad %lu dma%u%c %uus", st->chk_count, st->chk_bad, st->dma_chunk,
            st->dma_mode ? 'x' : 'a', st->dma_max_us);
        row(12, "Buf ARM %lu.%lus DSP %lums lp%u",
            st->fifo_level / 47605, (st->fifo_level % 47605) * 10 / 47605,
            st->out_level * 1000 / 47605, st->loop_max_us);
        row(13, "Undr %u idx %u Stall %u", st->underruns, st->idx_err, st->stalls);
    }
    row(14, "Bad%lu Clip%lu Stack%lu IOerr%lu", (unsigned long)m->bad_frames,
        (unsigned long)m->clipped, (unsigned long)m->stack_free, (unsigned long)m->io_errors);
    meter(t, 12, st->peak_l);
    meter(a, 12, st->peak_r);
    row(15, "L %s  R %s", t, a);
    row(16, "CPU dec%lu.%lu src%lu.%lu irq%lu.%lu ui%lu.%lu",
        PM(m->cpu_dec), PM(m->cpu_src), PM(m->cpu_isr), PM(m->cpu_ui));
    const char *rep = m->repeat == REPEAT_ALL ? "all" : m->repeat == REPEAT_ONE ? "one" : "off";
    if (m->vol_db <= -41)
        row(17, "Vol MUTE     Repeat %s", rep);
    else
        row(17, "Vol %ddB RG %s  Repeat %s", m->vol_db,
            m->replaygain == RG_ALBUM ? "alb" : m->replaygain ? "trk" : "off", rep);
#ifdef MUSIC_USB
    row(18, "%.32s", m->np.error ? m->np.error : pico_usb_diagnostics());
#else
    row(18, "%.32s", m->msg ? m->msg : "");
#endif
    if (st->fifo_min != UINT32_MAX)
        row(19, "Min %lums  Queue %luB", st->fifo_min * 1000 / 47605, player_queue_bytes());
    else
        row(19, "Min --  Queue %luB", player_queue_bytes());
    // Round to nearest microsecond. The UI includes any work done by media_update.
    row(20, "Max IO %luus Dec %luus",
        (unsigned long)(((uint64_t)prof_max_io * 1000000 + BUS_CLOCK / 2) / BUS_CLOCK),
        (unsigned long)(((uint64_t)prof_max_decode * 1000000 + BUS_CLOCK / 2) / BUS_CLOCK));
    row(21, "Max UI %luus  FAT %lu/%lu",
        (unsigned long)(((uint64_t)prof_max_ui * 1000000 + BUS_CLOCK / 2) / BUS_CLOCK),
        (unsigned long)decoder_lookup_ok, (unsigned long)decoder_lookup_miss);
    row(22, "X menu > Save diagnostics CSV");
}

// Three 10-column buttons side by side (columns 0, 11, 22) on rows y..y+2.
// 'on' highlights the middle label.
static void draw_buttons(int y, const char *a, const char *b, const char *c, bool on)
{
    const char *edge = "+--------+";
    row(y, "%s %s %s", edge, edge, edge);
    char cell[3][40];
    const char *labels[3] = { a, b, c };
    for (int i = 0; i < 3; i++)
    {
        int len = strlen(labels[i]);
        int pad = (8 - len) / 2;
        snprintf(cell[i], sizeof(cell[i]), "|%*s%s%s%s%*s|", pad, "",
                 (i == 1 && on) ? "\x1b[33m" : "", labels[i],
                 (i == 1 && on) ? "\x1b[39m" : "", 8 - len - pad, "");
    }
    row(y + 1, "%s %s %s", cell[0], cell[1], cell[2]);
    row(y + 2, "%s %s %s", edge, edge, edge);
}

static void draw_player(const app_model_t *m)
{
    const now_playing_t *np = &m->np;
    select_screen(SCREEN_BOTTOM);

    const char *base = np->valid ? format_label(np->path) : "";
    row(0, "Now playing %d/%d", np->valid ? np->index + 1 : 0, np->count);
    row(1, "");
    row(2, "");
    utext_line(SCREEN_BOTTOM, 0, 0, 9, 256, base,
               UTEXT_WHITE);

    uint32_t pos = dragging ? drag_ms : np->pos_ms;
    char bar[33];
    int fill = np->len_ms ? (int)((uint64_t)pos * 30 / np->len_ms) : 0;
    bar[0] = '[';
    for (int i = 0; i < 30; i++)
        bar[1 + i] = i < fill ? '=' : (i == fill ? '|' : '-');
    bar[31] = ']';
    bar[32] = '\0';
    row(3, "");
    row(4, "%s", bar);
    row(5, "");
    char p[16], r[16];
    fmt_time(p, pos);
    fmt_time(r, np->len_ms > pos ? np->len_ms - pos : 0);
    row(6, "%s%s%*s-%s", p, dragging ? " (seek)" : "", dragging ? 17 - (int)strlen(p) : 24 - (int)strlen(p), "", r);
    row(7, "");
    row(8, "");

    draw_buttons(10, "|<<", np->state == PS_PLAYING ? "PAUSE" : "PLAY", ">>|",
                 np->state == PS_PLAYING);
    row(13, "");
    row(14, "");
    draw_buttons(15, "VOL -", "VOL +", "LIST", false);
    row(18, "");
    row(19, "Touch the bar to seek.");
    row(20, "");
    row(21, "");
    row(22, "");
    row(23, "");
}

static void draw_browser(const app_model_t *m)
{
    browser_t *br = m->br;
    select_screen(SCREEN_BOTTOM);
    for (int y = 0; y <= 20; y++)
        row(y, "");
    // Header: the folder, keeping its tail when it is too long.
    const char *cwd = br->cwd[0] ? br->cwd : "[Drives]";
    while (utext_width(cwd) > 256 && *cwd)
    {
        cwd++;
        while ((*cwd & 0xC0) == 0x80)
            cwd++;
    }
    utext_line(SCREEN_BOTTOM, 0, 0, 0, 256, cwd, UTEXT_CYAN);

    if (br->cursor < br->top)
        br->top = br->cursor;
    if (br->cursor >= br->top + LIST_ROWS)
        br->top = br->cursor - LIST_ROWS + 1;

    for (int i = 0; i < LIST_ROWS; i++)
    {
        int idx = br->top + i;
        int y = LIST_Y0 + LIST_DY * i;
        if (idx >= br->count)
        {
            utext_line(SCREEN_BOTTOM, 1 + i, 0, y, 256,
                       i == 0 && br->count == 0 ? "(no folders or music files)" : "",
                       UTEXT_WHITE);
            continue;
        }
        char line[160];
        snprintf(line, sizeof(line), "%s%s%s", idx == br->cursor ? ">" : " ",
                 br->entries[idx].name, br->entries[idx].dir ? "/" : "");
        utext_line(SCREEN_BOTTOM, 1 + i, 0, y, 256, line,
                   idx == br->cursor ? UTEXT_YELLOW : UTEXT_WHITE);
    }
    row(21, "Y on a file: storage read check");
    row(22, "[ UP ] [PgUp] [PgDn] [ PLAYER ]");
    row(23, "");
}

void uit_draw(const app_model_t *m)
{
    if ((int)m->mode != last_mode)
    {
        clear_screen(SCREEN_BOTTOM);
        last_mode = m->mode;
    }
    if (!m->screens_visible)
        return;
    if (m->mode == MODE_PLAYER)
        draw_player(m);
    else
        draw_browser(m);
    draw_top(m);
}

// ---------------------------------------------------------------------------
// Touch

static app_action_t act(action_t a, int32_t arg)
{
    app_action_t r = { a, arg };
    return r;
}

static app_action_t touch_player(const app_model_t *m, uint32_t down, uint32_t held, uint32_t up)
{
    touchPosition tp;
    if (held & KEY_TOUCH)
    {
        touchRead(&tp);
        int y = tp.py / 8;
        if ((down & KEY_TOUCH) && y >= 2 && y <= 7)
            dragging = m->np.len_ms > 0;
        if (dragging)
        {
            int x = tp.px < 8 ? 0 : tp.px > 248 ? 240 : tp.px - 8;
            drag_ms = (uint32_t)((uint64_t)m->np.len_ms * x / 240);
        }
        if (down & KEY_TOUCH)
        {
            int x = tp.px / 8;
            int col = x <= 9 ? 0 : x >= 11 && x <= 20 ? 1 : x >= 22 ? 2 : -1;
            if (y >= 10 && y <= 12)
            {
                if (col == 0) return act(ACT_PREV, 0);
                if (col == 1) return act(ACT_PLAY_PAUSE, 0);
                if (col == 2) return act(ACT_NEXT, 0);
            }
            else if (y >= 15 && y <= 17)
            {
                if (col == 0) return act(ACT_VOLUME, -1);
                if (col == 1) return act(ACT_VOLUME, 1);
                if (col == 2) return act(ACT_SHOW_LIST, 0);
            }
        }
    }
    if ((up & KEY_TOUCH) && dragging)
    {
        dragging = false;
        return act(ACT_SEEK_TO, (int32_t)drag_ms);
    }
    return act(ACT_NONE, 0);
}

static app_action_t touch_browser(const app_model_t *m, uint32_t down)
{
    if (!(down & KEY_TOUCH))
        return act(ACT_NONE, 0);
    touchPosition tp;
    touchRead(&tp);
    int y = tp.py / 8, x = tp.px / 8;
    if (tp.py >= LIST_Y0 && tp.py < LIST_Y0 + LIST_DY * LIST_ROWS)
    {
        int idx = m->br->top + (tp.py - LIST_Y0) / LIST_DY;
        if (idx < m->br->count)
            return act(ACT_LIST_OPEN, idx);
    }
    else if (y >= 21)
    {
        if (x <= 5)
            return act(ACT_LIST_UP, 0);
        if (x <= 12)
            return act(ACT_LIST_MOVE, -LIST_ROWS);
        if (x <= 19)
            return act(ACT_LIST_MOVE, LIST_ROWS);
        return act(ACT_SHOW_PLAYER, 0);
    }
    return act(ACT_NONE, 0);
}

app_action_t uit_touch(const app_model_t *m, uint32_t down, uint32_t held, uint32_t up)
{
    if (m->mode == MODE_PLAYER)
        return touch_player(m, down, held, up);
    return touch_browser(m, down);
}

// ---------------------------------------------------------------------------
// Used by the graphical UI for its diagnostics view.

void uit_draw_top(const app_model_t *m)
{
    draw_top(m);
}

void uit_clear(int screen)
{
    clear_screen(screen);
}
