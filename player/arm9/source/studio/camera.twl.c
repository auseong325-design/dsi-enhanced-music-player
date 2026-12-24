// SPDX-License-Identifier: Zlib
//
// Power, clock and transfers of the cameras (camera.h). The order of the
// power-up and the transfer settings are those of libnds, altered:
// Copyright (C) 2023 Adrian "asie" Siekierka
// (Zlib license, in arm7/source/camera.c)
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "../../../common/camera_ipc.h"
#include "camera.h"

enum { CH = 1, FRAME = CAMERA_W * CAMERA_H * 2 };
enum { S_IDLE, S_OPEN, S_CHIP, S_SELECT, S_MODE, S_VIEW, S_TO_PHOTO, S_PHOTO1, S_PHOTO2, S_TO_VIEW };

static uint16_t *memory;            // two frames
static uint8_t *photo;
static int state, step, which, wanted, error, part, last, tries, known = -1;
static unsigned detail;
static bool powered, fresh, complete;
static uint32_t clock_at, clock_ms, clock_rest, until;

static uint32_t now_ms(void)
{
    const uint32_t t = cpuGetTiming();
    clock_rest += t - clock_at;
    clock_at = t;
    clock_ms += clock_rest / (BUS_CLOCK / 1000);
    clock_rest %= BUS_CLOCK / 1000;
    return clock_ms;
}
static bool late(void) { return (int32_t)(now_ms() - until) > 0; }
static void limit(unsigned ms) { until = now_ms() + ms; }

static void power_off(void);
static void light_off(void);
static void fail(int e, unsigned d)
{
    if (powered) light_off();
    power_off();
    error = e;
    detail = d;
    if (known < 0 && e != CAMERA_NO_MEMORY) known = 0;     // that says nothing about the camera
    state = CAMERA_FAILED;
    step = S_IDLE;
}

#ifndef MUSIC_UI_TEST
#include <nds/arm9/camera.h>

static int number;
static bool on_dsi(void) { return isDSiMode(); }

static bool locked(void)
{
    if (!(REG_SCFG_EXT & SCFG_EXT_SCFG_MBK_REG)) return !(REG_SCFG_EXT & SCFG_EXT_CAMERA) || !(REG_SCFG_EXT & SCFG_EXT_NDMA);
    // Some loaders leave them off although they may be used.
    REG_SCFG_EXT |= SCFG_EXT_CAMERA | SCFG_EXT_NDMA;
    return !(REG_SCFG_EXT & SCFG_EXT_CAMERA);
}

// The transfer is closed at the end of the picture itself, not when the page
// looks after it: the next picture would have begun by then, and what is
// started in the middle of that misses its first lines.
static void transfer_done(void) { REG_CAM_CNT &= ~CAM_CNT_TRANSFER_ENABLE; }

static bool power_on(void)
{
    REG_SCFG_CLK |= SCFG_CLK_CAMERA_IF;
    REG_CAM_MCNT = 0;
    swiDelay(30);
    REG_SCFG_CLK |= SCFG_CLK_CAMERA_EXT;
    swiDelay(30);
    REG_CAM_MCNT = CAM_MCNT_RESET_DISABLE | CAM_MCNT_PWR_18V_IO;
    swiDelay(8200);
    REG_SCFG_CLK &= ~SCFG_CLK_CAMERA_EXT;
    REG_CAM_CNT &= ~CAM_CNT_TRANSFER_ENABLE;
    REG_CAM_CNT |= CAM_CNT_TRANSFER_FLUSH;
    REG_CAM_CNT = (REG_CAM_CNT & ~0x0300) | 0x0600;
    REG_SCFG_CLK |= SCFG_CLK_CAMERA_EXT;
    swiDelay(20);
    powered = true;
    REG_NDMA_CR(CH) = 0;
    irqSet(IRQ_NDMA1, transfer_done);
    irqEnable(IRQ_NDMA1);
    return (REG_SCFG_CLK & (SCFG_CLK_CAMERA_IF | SCFG_CLK_CAMERA_EXT)) == (SCFG_CLK_CAMERA_IF | SCFG_CLK_CAMERA_EXT) &&
           REG_CAM_MCNT & CAM_MCNT_PWR_18V_IO;
}

static void transfer_stop(void)
{
    REG_CAM_CNT &= ~CAM_CNT_TRANSFER_ENABLE;
    REG_NDMA_CR(CH) = 0;
}

static void power_off(void)
{
    if (!powered) return;
    powered = false;
    transfer_stop();
    irqDisable(IRQ_NDMA1);
    irqClear(IRQ_NDMA1);
    REG_CAM_CNT = (REG_CAM_CNT & ~0x8F00) | CAM_CNT_TRANSFER_FLUSH;
    REG_SCFG_CLK &= ~SCFG_CLK_CAMERA_EXT;
    swiDelay(30);
    REG_CAM_MCNT = 0;
    REG_SCFG_CLK &= ~SCFG_CLK_CAMERA_IF;
}

static void order(int what, unsigned value, unsigned ms)
{
    while (fifoCheckValue32(CAMERA_FIFO_CHANNEL)) fifoGetValue32(CAMERA_FIFO_CHANNEL);
    number = number % 254 + 1;
    fifoSendValue32(CAMERA_FIFO_CHANNEL, CAM_WORD(number, what, value));
    limit(ms);
}

static void light_off(void) { fifoSendValue32(CAMERA_FIFO_CHANNEL, CAM_WORD(255, CAM_SELECT, 2)); }

// 1 = answered, 0 = not yet, -1 = failed
static int answered(unsigned *value)
{
    while (fifoCheckValue32(CAMERA_FIFO_CHANNEL))
    {
        const uint32_t w = fifoGetValue32(CAMERA_FIFO_CHANNEL);
        if (w >> 24 != (unsigned)number) continue;      // an old one
        const int code = w >> 16 & 255;
        *value = w & 0xffff;
        if (code == CAM_OK) return 1;
        fail(code == CAM_NO_ANSWER ? CAMERA_BUS : code == CAM_NEVER_READY ? CAMERA_WAITS : CAMERA_LOCKED, *value);
        return -1;
    }
    if (!late()) return 0;
    fail(CAMERA_SILENT, step);
    return -1;
}

static void transfer(void *to, bool big)
{
    transfer_stop();
    DC_FlushRange(to, big ? PICTURE_BYTES : FRAME);
    REG_CAM_CNT = (REG_CAM_CNT & ~0x200F) | CAM_CNT_TRANSFER_FLUSH |
                  (big ? CAM_CNT_FORMAT_YUV | CAM_CNT_SCANLINES(1) : CAM_CNT_FORMAT_RGB | CAM_CNT_SCANLINES(4));
    REG_CAM_CNT |= CAM_CNT_TRANSFER_ENABLE;
    REG_NDMA_SRC(CH) = (uint32_t)&REG_CAM_DATA;
    REG_NDMA_DEST(CH) = (uint32_t)to;
    REG_NDMA_LENGTH(CH) = (big ? PICTURE_BYTES : FRAME) / 4;
    REG_NDMA_BLENGTH(CH) = big ? PICTURE_W / 2 : 512;
    REG_NDMA_BDELAY(CH) = 2;
    REG_NDMA_CR(CH) = NDMA_SRC_FIX | NDMA_BLOCK_SCALER(4) | NDMA_START_CAMERA | NDMA_IRQ_REQ | NDMA_ENABLE;
    limit(1000);
}

// 1 = the picture is there, 0 = not yet, -1 = it did not come
static int arrived(void *to, bool big)
{
    if (REG_NDMA_CR(CH) & NDMA_BUSY) return late() || REG_CAM_CNT & CAM_CNT_TRANSFER_ERROR ? -1 : 0;
    transfer_stop();
    DC_InvalidateRange(to, big ? PICTURE_BYTES : FRAME);
    return 1;
}

#else
// On the host: a scene that moves a little with each frame.
int ui_test_camera_powered;
static int asked;
void ui_test_scene(uint8_t *rgb, int x, int y, int w, int h, unsigned frame, int which) __attribute__((weak));
static unsigned fake_frame;
// The start fails with this CAMERA_*, or -1: no picture ever comes.
static int fake_error(void) { const char *e = getenv("CAMERA_ERROR"); return e ? atoi(e) : 0; }
// A dark room: so much noise in the large picture.
static int fake_noise(void) { const char *e = getenv("CAMERA_NOISE"); return e ? atoi(e) : 0; }
static bool on_dsi(void) { return fake_error() != CAMERA_NO_DSI; }
static bool locked(void) { return fake_error() == CAMERA_LOCKED; }
static bool power_on(void) { powered = true; ui_test_camera_powered++; return true; }
static void transfer_stop(void) {}
static void light_off(void) {}
static void power_off(void) { if (powered) ui_test_camera_powered--; powered = false; }
static void order(int what, unsigned value, unsigned ms) { (void)value; asked = what; limit(ms); }
static int answered(unsigned *value)
{
    if (asked == CAM_OPEN && fake_error() > CAMERA_LOCKED) { fail(fake_error(), 0x8007); return -1; }
    *value = CAM_CHIP;
    return late() ? 0 : 1;
}
static void transfer(void *to, bool big) { (void)to; (void)big; limit(big ? 100 : 60); }
static int arrived(void *to, bool big)
{
    if (fake_error() < 0) return -1;
    if (!late()) return 0;
    const int w = big ? PICTURE_W : CAMERA_W, h = big ? PICTURE_H : CAMERA_H;
    fake_frame += !big;
    const int noise = big ? fake_noise() : 0;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
    {
        uint8_t c[3] = {x * 255 / w, y * 255 / h, 128};
        if (ui_test_scene) ui_test_scene(c, x, y, w, h, fake_frame, which);
        if (!big) { ((uint16_t *)to)[y * w + x] = 0x8000 | c[2] >> 3 << 10 | c[1] >> 3 << 5 | c[0] >> 3; continue; }
        uint8_t *p = (uint8_t *)to + (y * w + x) * 2;
        p[0] = (77 * c[0] + 150 * c[1] + 29 * c[2]) >> 8;
        int v = x & 1 ? (128 * c[0] - 107 * c[1] - 21 * c[2]) >> 8 : (-43 * c[0] - 85 * c[1] + 128 * c[2]) >> 8;
        p[1] = v + 128 > 255 ? 255 : v + 128;
        for (int i = 0; noise && i < 2; i++)
        {
            const int k = p[i] + rand() % (2 * noise + 1) - noise;
            p[i] = k < 0 ? 0 : k > 255 ? 255 : k;
        }
    }
    return 1;
}
#endif

// ---------------------------------------------------------------------------

static uint16_t *frame(int i) { return memory + i * CAMERA_W * CAMERA_H; }

bool camera_start(int cam)
{
    wanted = cam & 1;
    fresh = false;
    if (state == CAMERA_LIVE || state == CAMERA_STARTS)
    {
        // Changes over at the next step that can.
        if (step == S_VIEW && wanted != which) { transfer_stop(); step = S_SELECT; which = wanted; order(CAM_SELECT, which, 3000); state = CAMERA_STARTS; }
        return true;
    }
    if (state == CAMERA_SHOOTS) return false;
    error = CAMERA_FINE;
    tries = 0;
    clock_at = cpuGetTiming();
    if (!on_dsi()) { fail(CAMERA_NO_DSI, 0); return false; }
    if (locked()) { fail(CAMERA_LOCKED, 0); return false; }
    if (!memory) memory = memalign(32, 2 * FRAME);
    if (!memory) { fail(CAMERA_NO_MEMORY, 0); return false; }
    if (!power_on()) { fail(CAMERA_LOCKED, 1); return false; }
    state = CAMERA_STARTS;
    step = S_OPEN;
    order(CAM_OPEN, 0, 4000);
    return true;
}

static void view_next(void)
{
    part ^= 1;
    transfer(frame(part), false);
}

int camera_tick(void)
{
    unsigned value = 0;
    int r;
    if (state == CAMERA_OFF || state == CAMERA_FAILED) return state;
    now_ms();
    switch (step)
    {
    case S_OPEN: case S_CHIP: case S_SELECT: case S_MODE: case S_TO_PHOTO: case S_TO_VIEW:
        if ((r = answered(&value)) <= 0) break;
        if (step == S_OPEN) { step = S_CHIP; order(CAM_PEEK, 0, 1000); break; }
        if (step == S_CHIP)
        {
            if (value != CAM_CHIP) { fail(CAMERA_CHIP, value); break; }
            step = S_SELECT;
            which = wanted;
            order(CAM_SELECT, which, 3000);
            break;
        }
        if (step == S_SELECT)
        {
            step = wanted == which ? S_MODE : S_SELECT;
            if (step == S_SELECT) which = wanted;
            order(step == S_SELECT ? CAM_SELECT : CAM_MODE, step == S_SELECT ? which : 1, 3000);
            break;
        }
        if (step == S_TO_PHOTO) { step = S_PHOTO1; transfer(photo, true); break; }
        step = S_VIEW;
        state = CAMERA_LIVE;
        view_next();
        break;
    case S_VIEW:
        r = arrived(frame(part), false);
        if (r > 0) { fresh = true; tries = 0; last = part; known = 1; view_next(); }
        else if (r < 0) { if (++tries > 3) fail(CAMERA_NO_PICTURE, step); else view_next(); }
        break;
    case S_PHOTO1: case S_PHOTO2:
        // The first one still holds lines of the view.
        r = arrived(photo, true);
        if (!r) break;
        if (r < 0 && ++tries > 3) { fail(CAMERA_NO_PICTURE, step); break; }
        if (r > 0 && step == S_PHOTO2)
        {
            complete = true;
            photo = NULL;
            step = S_TO_VIEW;
            order(CAM_MODE, 1, 3000);
            break;
        }
        if (r > 0) step = S_PHOTO2;
        transfer(photo, true);
        break;
    }
    return state;
}

const uint16_t *camera_view(void)
{
    if (!fresh || !memory) return NULL;
    fresh = false;
    return frame(last);
}

bool camera_shoot(void *yuv)
{
    if (state != CAMERA_LIVE || step != S_VIEW) return false;
    transfer_stop();
    photo = yuv;
    complete = false;
    tries = 0;
    state = CAMERA_SHOOTS;
    step = S_TO_PHOTO;
    order(CAM_MODE, 2, 3000);
    return true;
}

bool camera_shot(void) { return complete; }
int camera_state(void) { return state; }
int camera_which(void) { return which; }
int camera_error(unsigned *d) { if (d) *d = detail; return state == CAMERA_FAILED ? error : CAMERA_FINE; }

void camera_stop(void)
{
    if (powered)
    {
        transfer_stop();
        // The light goes out and the camera sleeps before the power goes.
        order(CAM_SELECT, 2, 300);
        unsigned value;
        while (powered && !answered(&value)) swiWaitForVBlank();
        power_off();
    }
    free(memory);
    memory = NULL;
    photo = NULL;
    if (state != CAMERA_FAILED) state = CAMERA_OFF;
    step = S_IDLE;
}

int camera_known(void) { return known; }

bool camera_there(void (*pump)(void))
{
    if (known >= 0) return known;
    if (state == CAMERA_LIVE || state == CAMERA_SHOOTS) return true;
    if (camera_start(0))
        for (int i = 0; i < 240 && camera_tick() == CAMERA_STARTS; i++) { if (pump) pump(); swiWaitForVBlank(); }
    const bool live = state == CAMERA_LIVE;
    if (live || error != CAMERA_NO_MEMORY) known = live;
    camera_stop();
    return live;
}
