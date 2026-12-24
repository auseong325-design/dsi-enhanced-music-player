// DSi Fliptune: MP3/FLAC -> ARM9 decode + 47.605 kHz resample -> NITRO
// SPU (or Teak DSP) -> I2S. DSi (TWL) mode only.
//
// main.c: boot, the main loop and the key mapping. Keys and touches become
// actions (app.h); the UI (ui.h) draws from the app model.

#include <stdio.h>
#include <stdlib.h>

#include <fat.h>
#include <nds.h>

#include "app.h"
#include "studio/studio.h"
#ifdef MUSIC_WIFI
#include "pc_link.h"
#endif
#include "movie.h"
#include "opening.h"
#include "ui_text.h"
#include "effects.h"
#include "audio_out.h"
#include "player.h"
#include "presses.h"
#include "ui.h"
#ifdef MUSIC_USB
#include "pico.h"
#endif
#ifdef MUSIC_TEAK
#include "scope.h"
#endif

// The main stack stays in DTCM. v0.5.0 moved it to main RAM (to free DTCM
// for decoder buffers) and got data aborts and MP3 clicks on hardware: the
// storage path writes main RAM behind the data cache (see the read check), so
// stack buffers there are not safe. DTCM is out of reach of DMA and the ARM7.
//
// High-water mark: painted at startup, scanned for the deepest overwrite. An
// overflow would silently corrupt memory below DTCM.
#define STACK_PAINT 0x5AA55AA5u
extern uint32_t __sbss_end[];
static uint32_t painted_words;

static void stack_paint(void)
{
    volatile uint32_t *p = __sbss_end;
    uint32_t *sp = __builtin_frame_address(0);
    while ((uintptr_t)p + 256 < (uintptr_t)sp)
    {
        *p++ = STACK_PAINT;
        painted_words++;
    }
}

uint32_t main_stack_free(void)
{
    const volatile uint32_t *p = __sbss_end;
    uint32_t n = 0;
    while (n < painted_words && p[n] == STACK_PAINT)
        n++;
    return n * 4;
}

static volatile bool vblank_flag;
static volatile bool scan_movie, movie_scanned;
static volatile uint32_t movie_buttons;

// Wakes the drawer's toys right after each position of the stylus, which the
// ARM7 takes at 30, 96, 162 and 228 (pen.c), and after the VBlank.
static void on_line(void)
{
    static const uint8_t lines[5] = {34, 100, 166, 196, 232};
    static unsigned step;
    step = (step + 1) % 5;
    SetYtrigger(lines[step]);
}

static void on_vblank(void)
{
    vblank_flag = true;
    opening_vblank();
    if (!scan_movie) return;
    // A busy video frame may span several refreshes. Keep physical
    // transport presses until the foreground can act on them. The SDK's
    // scan is a snapshot only. No file, decoder or UI work runs here.
    scanKeys();
    if (keysHeld() & (KEY_LID | KEY_SELECT))
        movie_buttons = 0;
    else
        movie_buttons |= keysDown() & (KEY_A | KEY_B | KEY_X | KEY_Y | KEY_L | KEY_R |
                                        KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT);
    movie_scanned = true;
}

// The SDK prints the registers of a crash on the top screen. Behind dark
// screens nobody would see them: switch the 2D engines on first. The ARM7
// brings back the light (watch.h).
static VoidFn crash_report;
static void on_crash(void)
{
    REG_POWERCNT |= (POWER_ALL_2D) & 0xFFFF;
    REG_MASTER_BRIGHT = REG_MASTER_BRIGHT_SUB = 0;      // the opening picture may be on
    REG_BLDCNT_SUB = 0;
    crash_report();
}

// Keep boot-only error strings off the live frame for the whole player.
static __attribute__((noinline)) void start_audio(void)
{
    char err[320];
    if (!audio_init(err, sizeof(err))) ui_fatal(err);
}

int main(int argc, char **argv)
{
    static const char source_notice[] =
        "Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved. "
        "RPSL 1.0 source: Source.zip in DSi Fliptune " APP_VERSION ", see LICENSE.txt";
    __asm__ volatile ("" : : "r"(source_notice));
    pack_rom = argc > 0 ? argv[0] : NULL;       // the toys lie inside this file
    // Full register dump on a crash (the release handler shows only a title).
    stack_paint();
    defaultExceptionHandler();
    crash_report = exceptionC;
    setExceptionHandler(on_crash);
    ui_init();

    // Must precede every access to DSi-only hardware.
    if (!isDSiMode())
        ui_fatal("DS / DS Lite or DS mode.\nRun this in DSi (TWL) mode.");
    setCpuClock(true);
    // Some loaders (homebrew menus on the internal SD) select the clock and
    // then hide SCFG: the register reads zero whatever the speed. Refuse
    // only when it is readable and says the fast clock is off.
    if ((REG_SCFG_EXT & SCFG_EXT_SCFG_MBK_REG) && !(REG_SCFG_CLK & SCFG_CLK_ARM9_TWL))
        ui_fatal("134 MHz ARM9 clock\nunavailable.");

    // No USB question at launch. A DSpico is only addressed from the PC
    // panel (X, then Y), and never unless the user starts a USB session.
    irqSet(IRQ_VBLANK, opening_vblank);
    irqEnable(IRQ_VBLANK);
    audio_power();
    bool fat_ok = fatInitDefault();
    app_launch_drive = fatGetDefaultDrive();
    opening_begin(APP_VERSION, uit_top, app_start_sound());

    // The bus cycle counter (timers 0 + 1) runs from here on: the SPU
    // output counts its play position with it.
    cpuStartTiming(0);
    start_audio();

    player_init();
    disableSleep();   // Keep playing with the lid closed (screens go dark)

    if (!app_init(fat_ok))
        ui_fatal("No storage found\n(fat:/ or sd:/).");
    static app_model_t m;
    app_restore();
    app_model(&m, false);
    ui_startup(&m);
    opening_end(player_pump, presses_now);
    scanKeys();       // a press that ended the picture is not for the player
    ui_repaint();
    player_waiting = ui_seek_wait;

    keysSetRepeat(20, 5);
    irqSet(IRQ_VBLANK, on_vblank);
    irqEnable(IRQ_VBLANK);
    irqSet(IRQ_VCOUNT, on_line);
    uint32_t window_start = cpuGetTiming();
    uint32_t time_ui = 0;
    uint32_t frame = 0;
    int prev_mode = -1;

    while (1)
    {
        // Decode until the next frame, or until the buffers are full. While
        // playing with a low buffer (a heavy UI frame took the time),
        // decoding goes on for up to one more frame: the UI skips a frame,
        // the sound does not.
        bool playing = player_playing();
        bool low = playing && player_audio_low();
        uint32_t t_pump = cpuGetTiming();
        const bool quick = app_mode() == MODE_STUDIO && studio_quick();
        static bool lines_on;
        if (quick != lines_on)
        {
            lines_on = quick;
            if (quick) { SetYtrigger(34); irqEnable(IRQ_VCOUNT); }
            else irqDisable(IRQ_VCOUNT);
        }
        while ((!vblank_flag || (low && cpuGetTiming() - t_pump < BUS_CLOCK / 60)) && player_pump())
            if (quick) studio_quick();
#ifdef MUSIC_USB
        // PC audio arrives every millisecond. Move it on at the 200 Hz of
        // the output interrupt for the rest of this frame, not once a frame.
        if (pico_usb_speaker())
            while (!vblank_flag)
            {
                swiIntrWait(INTRWAIT_KEEP_FLAGS, IRQ_TIMER2 | IRQ_VBLANK | (quick ? IRQ_VCOUNT : 0));
                pico_usb_pump();
                if (quick) studio_quick();
            }
#endif
#ifdef MUSIC_WIFI
        if (pc_waiting())
        {
            if (vblank_flag) cothread_yield();
            else if (!quick) cothread_yield_irq(IRQ_VBLANK);
            else
                while (!vblank_flag)
                {
                    cothread_yield_irq(IRQ_VCOUNT);
                    studio_quick();
                }
        }
        else
#endif
        if (quick)
            while (!vblank_flag)
            {
                swiIntrWait(INTRWAIT_KEEP_FLAGS, IRQ_VCOUNT | IRQ_VBLANK);
                studio_quick();
            }
        if (!vblank_flag)
            swiWaitForVBlank();
        vblank_flag = false;
        frame++;

        uint32_t now = cpuGetTiming();
        if (now - window_start >= BUS_CLOCK)
        {
            app_stats(now - window_start, time_ui);
            time_ui = 0;
            window_start = now;
        }

        // Only one context scans keys at a time. Freeze the last snapshot
        // while the foreground is handling touch coordinates and chords.
        scan_movie = false;
        uint32_t brief = 0, ended = 0;      // presses that came and went during a long turn
        if (!movie_scanned)
        {
            static app_mode_t looked;
            scanKeys();
            if (app_mode() != looked) presses_forget();
            looked = app_mode();
            brief = presses_down();
            ended = presses_up();
        }
        uint32_t down = keysDown() | movie_buttons | brief, held = keysHeld(), up = keysUp() | ended;
        uint32_t rep = keysDownRepeat() | movie_buttons | brief;
        movie_buttons = 0;
        movie_scanned = false;
        app_lid(held & KEY_LID);
        if ((held & ~KEY_LID) || down || up) app_activity();
        // No input or power transition: the model is only needed at draw
        // time. In particular, don't poll metadata or the clock at 60 Hz.
        if (down || up || rep || (held & ~KEY_LID) || app_screens_visible() != m.screens_visible)
        {
            app_model(&m, false);
            app_controls(&m, down, held, up, rep);
        }

#ifdef MUSIC_WIFI
        pc_tick();
#endif
        if (app_exit_requested()) break;
        player_tick();
        if (app_mode() == MODE_MOVIE)
        {
            scan_movie = true;
            movie_tick();
        }
        bool reader_dirty = app_mode()==MODE_READER && app_reader_tick();
        if (app_mode() == MODE_STUDIO)
        {
            reader_dirty = studio_tick();
            if (studio_done()) app_do(ACT_STUDIO_CLOSE, 0);
        }
        else studio_frame();
#ifdef MUSIC_USB
        pico_usb_poll();
#endif
#ifdef MUSIC_TEAK
        scope_tick(cpuGetTiming(), app_screens_visible() && player_playing() && !player_audio_low() &&
                   !m.economy && !m.saver && m.top_view == 3 && app_mode() != MODE_LIBRARY &&
                   app_mode() != MODE_SETTINGS &&
                   (app_mode() != MODE_BROWSER || !m.br->count));
#endif
        if (!audio_alive())
            ui_fatal(audio_get_backend() == AUDIO_BACKEND_SPU ?
                     "Audio IRQ stopped." : "DSP stopped responding.");

        // Redraw at 10 Hz, or right away after a mode change or input.
        // A busy UI (dragging) redraws every frame, but only every other one
        // while the audio buffer is low.
        if (!app_screens_visible()) continue;
        if (!down && !rep && !(held & KEY_TOUCH) && !ui_busy())
#ifdef MUSIC_WIFI
            if (!pc_visible())
#endif
            app_background();
        bool busy = ui_busy() && !(playing && player_audio_low() && (frame & 1));
        int interval = app_mode() == MODE_MOVIE ? 1 : m.saver ? 30 : m.economy || low ? 12 :
                       m.top_view == 3 && m.mode == MODE_PLAYER && playing ? 3 : 6;
#ifdef MUSIC_USB
        if (interval == 6 && pico_usb_meter()) interval = 3;
#endif
        static bool fresh;                  // a cover has come
        if ((int)app_mode() != prev_mode || reader_dirty || down || up || rep || busy || fresh || frame % interval == 0)
        {
            prev_mode = app_mode();
            uint32_t t0 = cpuGetTiming();
            app_model(&m, true);
            ui_draw(&m);
            app_drawn(&m);
            opening_reveal();
#ifdef MUSIC_USB
            pico_usb_pump();
#endif
            uint32_t elapsed = cpuGetTiming() - t0;
            time_ui += elapsed;
            prof_peak(&prof_max_ui, elapsed);
            prof_peak(&prof_window_ui, elapsed);
        }
        const uint32_t t_rest = cpuGetTiming();
        fresh = ui_rest(&m);
        time_ui += cpuGetTiming() - t_rest;
        if (app_mode()==MODE_MOVIE) movie_prepare();
    }

#ifdef MUSIC_TEAK
    scope_tick(cpuGetTiming(), false);
#endif
#ifdef MUSIC_USB
    pico_usb_stop();
#endif
#ifdef MUSIC_WIFI
    pc_shutdown();
#endif
    effects_stop();
    app_save(true);
    audio_shutdown();
    library_free();
    return 0;
}
