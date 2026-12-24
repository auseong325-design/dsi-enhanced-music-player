// SPDX-License-Identifier: Zlib
//
// The cameras' registers, written a few at a time from the main loop so that
// input, storage and sound go on, and with a limit on every wait
// (camera_ipc.h).
//
// The sequences and the I2C transfer are those of libnds, altered:
// Copyright (C) 2023 Adrian "asie" Siekierka
// Copyright (C) 2023 Epicpkmn11
// Copyright (C) 2011 Dave Murphy (WinterMute)
//
// This software is provided 'as-is', without any express or implied
// warranty. In no event will the authors be held liable for any damages
// arising from the use of this software. Permission is granted to anyone to
// use this software for any purpose, including commercial applications, and
// to alter it and redistribute it freely, subject to the following
// restrictions: the origin of this software must not be misrepresented; you
// must not claim that you wrote the original software. Altered source
// versions must be plainly marked as such, and must not be misrepresented as
// being the original software. This notice may not be removed or altered from
// any source distribution.
#include <nds.h>
#include <nds/arm7/camera.h>
#include "camera_ipc.h"
#include "camera.h"

enum { PUT, SET, CLR, IS0, IS1,             // registers: write, set or clear bits, wait for bits to be 0 or 1
       MPUT, MSET, MIS0,                    // the same for the variables of the camera's own processor
       LIGHT, END, IN = 0x40, OUT = 0x80 }; // only the inner or the outer one
typedef struct { uint8_t op; uint16_t reg, value; } step_t;

static const step_t setup[] = {
    {PUT, I2CREG_APT_RESET_MISC_CNT, I2CREG_APT_MIPI_TX_RESET | I2CREG_APT_I2C_RESET},
    {PUT, I2CREG_APT_RESET_MISC_CNT, 0},
    {PUT, I2CREG_APT_STANDBY_CNT, I2CREG_APT_STANDBY_STATUS | I2CREG_APT_STANDBY_IRQ_ENABLE | 1 << 5},
    {PUT, I2CREG_APT_PAD_SLEW, I2CREG_APT_PARALLEL_OUT_SLEW_RATE(1) | I2CREG_APT_PCLK_SLEW_RATE(2)},
    {PUT, I2CREG_APT_CLOCKS_CNT, I2CREG_APT_CLKIN_ENABLE | 0x40DF},
    {IS0, I2CREG_APT_STANDBY_CNT, I2CREG_APT_STANDBY_STATUS},
    {IS1, 0x301A, 0x0004},
    {MPUT, 0x02F0, 0x0000}, {MPUT, 0x02F2, 0x0210}, {MPUT, 0x02F4, 0x001A}, {MPUT, 0x2145, 0x02F4},
    {MPUT, MCUREG_APT_8BIT | 0x2134, 0x01},
    {MSET, MCUREG_APT_SEQ_CAP_MODE, MCUREG_APT_SEQ_CAP_MODE_VIDEO_ENABLE},
    {MPUT, MCUREG_APT_MODE_A_OUTPUT_FORMAT, MCUREG_APT_MODE_OUTPUT_FORMAT_YUV | MCUREG_APT_MODE_OUTPUT_FORMAT_SWAP_LUMA_CHROMA},
    {MPUT, MCUREG_APT_MODE_B_OUTPUT_FORMAT, MCUREG_APT_MODE_OUTPUT_FORMAT_YUV | MCUREG_APT_MODE_OUTPUT_FORMAT_SWAP_LUMA_CHROMA},
    // The clock that fits the console's.
    {PUT, I2CREG_APT_PLL_CNT, 0x2044 | I2CREG_APT_PLL_RESET_CNTR | I2CREG_APT_PLL_BYPASS},
    {PUT, I2CREG_APT_PLL_DIVS, I2CREG_APT_PLL_M(17) | I2CREG_APT_PLL_N(1)},
    {PUT, I2CREG_APT_PLL_P_DIVS, I2CREG_APT_PLL_P1(0) | I2CREG_APT_PLL_P3(0)},
    {PUT, I2CREG_APT_PLL_CNT, 0x2448 | I2CREG_APT_PLL_ENABLE | I2CREG_APT_PLL_BYPASS},
    {PUT, I2CREG_APT_PLL_CNT, 0x3048 | I2CREG_APT_PLL_ENABLE | I2CREG_APT_PLL_BYPASS},
    {IS1, I2CREG_APT_PLL_CNT, I2CREG_APT_PLL_LOCK},
    {CLR, I2CREG_APT_PLL_CNT, I2CREG_APT_PLL_BYPASS},
    // Sizes: A is the view, B the picture.
    {MPUT, MCUREG_APT_MODE_A_OUTPUT_WIDTH, 256}, {MPUT, MCUREG_APT_MODE_A_OUTPUT_HEIGHT, 192},
    {MPUT, MCUREG_APT_MODE_B_OUTPUT_WIDTH, 640}, {MPUT, MCUREG_APT_MODE_B_OUTPUT_HEIGHT, 480},
    {MPUT, MCUREG_APT_MODE_A_SENSOR_ROW_SPEED, 1}, {MPUT, MCUREG_APT_MODE_A_SENSOR_FINE_CORRECTION, 26},
    {MPUT, MCUREG_APT_MODE_A_SENSOR_FINE_IT_MIN, 107}, {MPUT, MCUREG_APT_MODE_A_SENSOR_FINE_IT_MAX_MARGIN, 107},
    {MPUT, MCUREG_APT_MODE_A_SENSOR_FRAME_LENGTH, 704}, {MPUT, MCUREG_APT_MODE_A_SENSOR_LINE_LENGTH_PCK, 843},
    {MPUT, MCUREG_APT_AE_MIN_INDEX, 0}, {MPUT, MCUREG_APT_AE_MAX_INDEX, 6},
    {MPUT, MCUREG_APT_MODE_B_SENSOR_ROW_SPEED, 1}, {MPUT, MCUREG_APT_MODE_B_SENSOR_FINE_CORRECTION, 26},
    {MPUT, MCUREG_APT_MODE_B_SENSOR_FINE_IT_MIN, 107}, {MPUT, MCUREG_APT_MODE_B_SENSOR_FINE_IT_MAX_MARGIN, 107},
    {MPUT, MCUREG_APT_MODE_B_SENSOR_FRAME_LENGTH, 704}, {MPUT, MCUREG_APT_MODE_B_SENSOR_LINE_LENGTH_PCK, 843},
    {SET, I2CREG_APT_COLOR_PIPELINE_CNT, I2CREG_APT_PGA_PIXEL_SHADING_CORRECT_ENABLE},
    {MPUT, MCUREG_APT_8BIT | 0x2208, 0x00},
    {MPUT, MCUREG_APT_AE_TARGET_BUFFER_SPEED, 32}, {MPUT, MCUREG_APT_AE_TARGET_BASE, 112},
#define READ_MODE (MCUREG_APT_READ_X_ODD_INC(1) | MCUREG_APT_READ_Y_ODD_INC(1))
    {MPUT | IN, MCUREG_APT_MODE_A_SENSOR_READ_MODE, READ_MODE}, {MPUT | IN, MCUREG_APT_MODE_B_SENSOR_READ_MODE, READ_MODE},
    {MPUT | OUT, MCUREG_APT_MODE_A_SENSOR_READ_MODE, READ_MODE | MCUREG_APT_READ_X_MIRROR},
    {MPUT | OUT, MCUREG_APT_MODE_B_SENSOR_READ_MODE, READ_MODE | MCUREG_APT_READ_X_MIRROR},
    {MPUT | IN, MCUREG_APT_AE_WINDOW_POS, MCUREG_APT_AE_WINDOW_X0(2) | MCUREG_APT_AE_WINDOW_Y0(2)},
    {MPUT | IN, MCUREG_APT_AE_WINDOW_SIZE, MCUREG_APT_AE_WINDOW_WIDTH(11) | MCUREG_APT_AE_WINDOW_HEIGHT(11)},
    {MPUT | OUT, MCUREG_APT_AE_WINDOW_POS, MCUREG_APT_AE_WINDOW_X0(0) | MCUREG_APT_AE_WINDOW_Y0(0)},
    {MPUT | OUT, MCUREG_APT_AE_WINDOW_SIZE, MCUREG_APT_AE_WINDOW_WIDTH(15) | MCUREG_APT_AE_WINDOW_HEIGHT(15)},
    {SET, I2CREG_APT_CLOCKS_CNT, 1 << 5},
    {MPUT, MCUREG_APT_SEQ_CAP_MODE, 0x40 | MCUREG_APT_SEQ_CAP_MODE_VIDEO_HG_ENABLE |
                                    MCUREG_APT_SEQ_CAP_MODE_VIDEO_AWB_ENABLE | MCUREG_APT_SEQ_CAP_MODE_VIDEO_ENABLE},
    {MPUT, MCUREG_APT_SEQ_PREVIEW1_AWB, 0x01},
    {PUT | IN, I2CREG_APT_APERTURE_PARAMS, I2CREG_APT_APERTURE_GAIN(1) | I2CREG_APT_APERTURE_GAIN_EXP(1)},
    {MPUT | IN, MCUREG_APT_HG_LL_AP_CORR1, 1},
    {PUT | OUT, I2CREG_APT_APERTURE_PARAMS, I2CREG_APT_APERTURE_GAIN(0) | I2CREG_APT_APERTURE_GAIN_EXP(2)},
    {MPUT | OUT, MCUREG_APT_HG_LL_AP_CORR1, 2},
    {MPUT, MCUREG_APT_SEQ_CMD, MCUREG_APT_SEQ_CMD_REFRESH_MODE}, {MIS0, MCUREG_APT_SEQ_CMD, MCUREG_APT_SEQ_CMD_MASK},
    {MPUT, MCUREG_APT_SEQ_CMD, MCUREG_APT_SEQ_CMD_REFRESH}, {MIS0, MCUREG_APT_SEQ_CMD, MCUREG_APT_SEQ_CMD_MASK},
    {END, 0, 0}
};
static const step_t wake[] = {
    {CLR, I2CREG_APT_STANDBY_CNT, I2CREG_APT_STANDBY_ENABLE},
    {IS0, I2CREG_APT_STANDBY_CNT, I2CREG_APT_STANDBY_STATUS}, {IS1, 0x301A, 0x0004},
    {SET, I2CREG_APT_RESET_MISC_CNT, I2CREG_APT_PARALLEL_ENABLE}, {LIGHT | OUT, 0, 1}, {END, 0, 0}
};
static const step_t rest[] = {
    {LIGHT | OUT, 0, 0}, {CLR, I2CREG_APT_RESET_MISC_CNT, I2CREG_APT_PARALLEL_ENABLE},
    {SET, I2CREG_APT_STANDBY_CNT, I2CREG_APT_STANDBY_ENABLE},
    {IS1, I2CREG_APT_STANDBY_CNT, I2CREG_APT_STANDBY_STATUS}, {IS0, 0x301A, 0x0004}, {END, 0, 0}
};
static step_t mode[] = {
    {MPUT, MCUREG_APT_SEQ_CMD, 0}, {MIS0, MCUREG_APT_SEQ_CMD, MCUREG_APT_SEQ_CMD_MASK}, {END, 0, 0}
};

typedef struct { const step_t *steps; uint8_t cam; } job_t;
static job_t jobs[4];
static int job, job_count, at, selected = 2;
static volatile uint32_t order, frames;
static uint32_t doing, since;

// ---- One transfer on the bus. Other devices are read in interrupts, so
// none may come in between: 0.2 ms at most.

enum { ON = I2CCNT_ENABLE | I2CCNT_ENABLE_IRQ };

static bool quiet(void)
{
    for (int i = 0; i < 20000; i++) if (!(REG_I2CCNT & I2CCNT_BUSY)) return true;
    return false;
}

static bool put_byte(int data, unsigned flags)
{
    if (!quiet()) return false;
    REG_I2CDATA = data;
    REG_I2CCNT = ON | flags;
    return quiet() && (REG_I2CCNT & 0x10);
}

static bool put(int cam, uint16_t reg, uint16_t value)
{
    const int device = cam ? I2C_CAM1 : I2C_CAM0;
    for (int i = 0; i < 4; i++)
    {
        const int old = enterCriticalSection();
        const bool ok = put_byte(device, I2CCNT_START) && put_byte(reg >> 8, 0) && put_byte(reg & 255, 0) &&
                        put_byte(value >> 8, 0) && put_byte(value & 255, I2CCNT_STOP);
        if (!ok) { REG_I2CCNT = ON | I2CCNT_ERROR | I2CCNT_STOP; quiet(); }
        leaveCriticalSection(old);
        if (ok) return true;
    }
    return false;
}

static bool get(int cam, uint16_t reg, uint16_t *value)
{
    const int device = cam ? I2C_CAM1 : I2C_CAM0;
    for (int i = 0; i < 4; i++)
    {
        const int old = enterCriticalSection();
        bool ok = put_byte(device, I2CCNT_START) && put_byte(reg >> 8, 0) && put_byte(reg & 255, I2CCNT_STOP) &&
                  put_byte(device | 1, I2CCNT_START);
        if (ok)
        {
            REG_I2CCNT = ON | I2CCNT_READ | 0x10;       // more follows
            ok = quiet();
            const int high = REG_I2CDATA;
            REG_I2CCNT = ON | I2CCNT_READ | I2CCNT_STOP;
            ok &= quiet();
            *value = high << 8 | REG_I2CDATA;
        }
        if (!ok) { REG_I2CCNT = ON | I2CCNT_ERROR | I2CCNT_STOP; quiet(); }
        leaveCriticalSection(old);
        if (ok) return true;
    }
    return false;
}

static bool light(int on)
{
    const int old = enterCriticalSection();
    i2cWriteRegister(I2C_PM, I2CREGPM_CAMLED, on);
    leaveCriticalSection(old);
    return true;
}

// 1 = done, 0 = not yet, -1 = no answer
static int run(const step_t *s, int cam)
{
    uint16_t v = 0;
    switch (s->op & 15)
    {
    case PUT: return put(cam, s->reg, s->value) ? 1 : -1;
    case SET: return get(cam, s->reg, &v) && put(cam, s->reg, v | s->value) ? 1 : -1;
    case CLR: return get(cam, s->reg, &v) && put(cam, s->reg, v & ~s->value) ? 1 : -1;
    case IS0: return !get(cam, s->reg, &v) ? -1 : !(v & s->value);
    case IS1: return !get(cam, s->reg, &v) ? -1 : (v & s->value) == s->value;
    case MPUT: return put(cam, I2CREG_APT_MCU_ADDRESS, s->reg) && put(cam, I2CREG_APT_MCU_DATA0, s->value) ? 1 : -1;
    case MSET: return put(cam, I2CREG_APT_MCU_ADDRESS, s->reg) && get(cam, I2CREG_APT_MCU_DATA0, &v) &&
                      put(cam, I2CREG_APT_MCU_ADDRESS, s->reg) && put(cam, I2CREG_APT_MCU_DATA0, v | s->value) ? 1 : -1;
    case MIS0: return !(put(cam, I2CREG_APT_MCU_ADDRESS, s->reg) && get(cam, I2CREG_APT_MCU_DATA0, &v)) ? -1 : !(v & s->value);
    case LIGHT: return light(s->value);
    }
    return -1;
}

static void answer(int code, unsigned value)
{
    fifoSendValue32(CAMERA_FIFO_CHANNEL, CAM_WORD(doing >> 24, code, value));
    doing = 0;
}

static void add(const step_t *steps, int cam) { jobs[job_count++] = (job_t){steps, cam}; }

static void begin(uint32_t what)
{
    const unsigned value = what & 0xffff;
    uint16_t v = 0;
    doing = what;
    job = job_count = at = 0;
    since = frames;
    if (!isDSiMode() || !(REG_SCFG_EXT & BIT(22))) { answer(CAM_LOCKED, REG_SCFG_EXT >> 16); return; }
    switch (what >> 16 & 255)
    {
    case CAM_OPEN:
        add(setup, 0); add(setup, 1); add(rest, 0); add(rest, 1);
        selected = 2;
        return;
    case CAM_SELECT:
        if (selected < 2) add(rest, selected);
        selected = value < 2 ? value : 2;
        if (selected < 2) add(wake, selected);
        if (job_count) return;
        break;
    case CAM_MODE:
        if (selected > 1) { answer(CAM_UNKNOWN, 0); return; }
        mode[0].value = value & 15;
        add(mode, selected);
        return;
    case CAM_PEEK:
        if (get(value >> 15, value & 0x7fff, &v)) answer(CAM_OK, v); else answer(CAM_NO_ANSWER, value & 0x8000);
        return;
    default: answer(CAM_UNKNOWN, 0); return;
    }
    answer(CAM_OK, 0);
}

void camera_step(void)
{
    // A new order replaces the one that hangs.
    if (order)
    {
        const int old = enterCriticalSection();
        const uint32_t what = order;
        order = 0;
        leaveCriticalSection(old);
        begin(what);
    }
    const int line = REG_VCOUNT;
    while (doing)
    {
        const job_t *j = &jobs[job];
        const step_t *s = &j->steps[at];
        if (s->op == END)
        {
            at = 0;
            since = frames;
            if (++job < job_count) continue;
            answer(CAM_OK, 0);
            return;
        }
        const int only = s->op & (IN | OUT);
        const int done = only == (j->cam ? IN : OUT) ? 1 : run(s, j->cam);
        const unsigned place = j->cam << 15 | (unsigned)(j->steps == setup ? 0 : j->steps == wake ? 256 : j->steps == rest ? 512 : 768) | at;
        if (done < 0) { answer(CAM_NO_ANSWER, place); return; }
        if (!done)
        {
            if (frames - since > 90) answer(CAM_NEVER_READY, place);
            return;
        }
        at++;
        since = frames;
        if ((unsigned)(REG_VCOUNT + 263 - line) % 263 > 30) return;     // 2 ms
    }
}

void camera_frame(void) { frames++; }

void camera_halt(void)
{
    if (selected == 1) light(0);
    if (selected < 2) put(selected, I2CREG_APT_RESET_MISC_CNT, 0);
    selected = 2;
    order = doing = 0;
}

static void message(u32 value, void *userdata) { (void)userdata; order = value; }
void camera_init(void) { fifoSetValue32Handler(CAMERA_FIFO_CHANNEL, message, NULL); }
