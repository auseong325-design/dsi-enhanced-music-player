// ARM7 core for the DSi player: the BlocksDS default core (input, sound,
// system/storage FIFO) plus stereo SPU streaming.
//
// Based on the BlocksDS default ARM7 core (Zlib; Michael Noland, Jason
// Rogers, Dave Murphy, Antonio Nino Diaz).


#include <nds.h>

#include "spu_ipc.h"
#ifdef MUSIC_WIFI
#include <dswifi7.h>
#endif
#ifdef MUSIC_USB
#include "pico.h"
#endif

volatile bool exit_loop = false;

static void power_button_callback(void)
{
    exit_loop = true;
}

static void vblank_handler(void)
{
    inputGetAndSend();
#ifdef MUSIC_WIFI
    Wifi_Update();
#endif
#ifdef MUSIC_USB
    pico_usb_vblank();
#endif
}

static void spu_stop(void)
{
#ifdef MUSIC_USB
    pico_usb_clock(NULL);
#endif
    SCHANNEL_CR(SPU_CH_LEFT) = 0;
    SCHANNEL_CR(SPU_CH_RIGHT) = 0;
}

// Volume 127 and full-left/right panning are both N=128 in the SPU (GBATEK:
// "127 is interpreted as 128"), i.e. exactly x1.0: 16-bit samples pass the
// channel stage unchanged.
static void spu_start(const spu_msg_t *m)
{
    spu_stop();

    SCHANNEL_SOURCE(SPU_CH_LEFT) = m->left;
    SCHANNEL_SOURCE(SPU_CH_RIGHT) = m->right;
    SCHANNEL_TIMER(SPU_CH_LEFT) = (u16)(-(int)m->timer);
    SCHANNEL_TIMER(SPU_CH_RIGHT) = (u16)(-(int)m->timer);
    SCHANNEL_REPEAT_POINT(SPU_CH_LEFT) = 0;
    SCHANNEL_REPEAT_POINT(SPU_CH_RIGHT) = 0;
    SCHANNEL_LENGTH(SPU_CH_LEFT) = m->words;
    SCHANNEL_LENGTH(SPU_CH_RIGHT) = m->words;

    u32 base = SOUNDXCNT_ENABLE | SOUNDXCNT_REPEAT | SOUNDXCNT_FORMAT_16BIT |
               SOUNDXCNT_VOL_MUL(127) | SOUNDXCNT_VOL_DIV_1;
    REG_SOUNDCNT = SOUNDCNT_ENABLE | SOUNDCNT_VOL(127);
    int old = enterCriticalSection();
    SCHANNEL_CR(SPU_CH_LEFT) = base | SOUNDXCNT_PAN(0);
    SCHANNEL_CR(SPU_CH_RIGHT) = base | SOUNDXCNT_PAN(127);
#ifdef MUSIC_USB
    pico_usb_clock(m);
#endif
    leaveCriticalSection(old);
}

static void cue_handler(int bytes, void *userdata)
{
    (void)userdata;
    spu_cue_t cue;
    // BlocksDS discards an unread message on callback return. A partial
    // transfer must never become a channel address or a volume command.
    if (bytes != sizeof(cue) || fifoGetDatamsg(CUE_FIFO_CHANNEL, bytes, (u8 *)&cue) != bytes)
        return;
    if (!spu_cue_valid(&cue)) return;
    if (!cue.volume)
    {
        SCHANNEL_CR(SPU_CH_CUE) = 0;
        return;
    }
    // Keep the current decay intact during fast key repeat. Never queue
    // a stale sound, read beyond main RAM or interrupt the music channels.
    if (SCHANNEL_CR(SPU_CH_CUE) & SOUNDXCNT_ENABLE) return;
    SCHANNEL_SOURCE(SPU_CH_CUE) = cue.source;
    SCHANNEL_TIMER(SPU_CH_CUE) = (u16)(-SPU_TIMER_CUE);
    SCHANNEL_REPEAT_POINT(SPU_CH_CUE) = 0;
    SCHANNEL_LENGTH(SPU_CH_CUE) = cue.words;
    SCHANNEL_CR(SPU_CH_CUE) = SOUNDXCNT_ENABLE | SOUNDXCNT_FORMAT_ADPCM | SOUNDXCNT_ONE_SHOT |
                               SOUNDXCNT_VOL_MUL(cue.volume) | SOUNDXCNT_VOL_DIV_1 | SOUNDXCNT_PAN(64);
}

static void spu_fifo_handler(int bytes, void *userdata)
{
    (void)userdata;
    spu_msg_t m;
    if (bytes != sizeof(m) || fifoGetDatamsg(SPU_FIFO_CHANNEL, bytes, (u8 *)&m) != bytes)
        return;
    switch (m.cmd)
    {
    case SPU_CMD_START:
        if (!spu_stream_valid(&m)) return;
        spu_start(&m);
        break;
    case SPU_CMD_I2S_STOP:
        REG_SNDEXTCNT &= ~SNDEXTCNT_ENABLE;
        break;
    case SPU_CMD_I2S_START:
        REG_SNDEXTCNT |= SNDEXTCNT_ENABLE;
        break;
    case SPU_CMD_GET_BACKLIGHT:
        fifoSendValue32(SPU_FIFO_CHANNEL,
                        m.cmd | (u32)(i2cReadRegister(I2C_PM, I2CREGPM_BACKLIGHT) & 7) << 8);
        return;
    case SPU_CMD_STOP:
        spu_stop();
        break;
    default:
        return;
    }
    // Tell the ARM9 the channels are running (it starts its position timer).
    fifoSendValue32(SPU_FIFO_CHANNEL, m.cmd);
}

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;

    // Some TWL loaders leave the SD/MMC peripheral disabled even when
    // SCFG is writable. Turn on just that peripheral before the SDK
    // installs its storage FIFO handler. Leave locked launches untouched.
    if (isDSiMode())
    {
        uint32_t ext = REG_SCFG_EXT;
        if ((ext & SCFG_EXT_SCFG_MBK_REG) && !(ext & SCFG_EXT_SDMMC))
            REG_SCFG_EXT = ext | SCFG_EXT_SDMMC;
    }

    enableSound();
    readUserSettings();
    ledBlink(LED_ALWAYS_ON);
    touchInit();

    irqInit();
    fifoInit();

    installSoundFIFO();
    installSystemFIFO();
#ifdef MUSIC_WIFI
    installWifiFIFO();
#endif
    fifoSetDatamsgHandler(SPU_FIFO_CHANNEL, spu_fifo_handler, NULL);
    fifoSetDatamsgHandler(CUE_FIFO_CHANNEL, cue_handler, NULL);

#ifdef MUSIC_USB
    pico_usb_init();
#endif
    setPowerButtonCB(power_button_callback);
    initClockIRQTimer(LIBNDS_DEFAULT_TIMER_RTC);

    irqSet(IRQ_VBLANK, vblank_handler);
    irqEnable(IRQ_VBLANK);

    while (!exit_loop)
    {
        // ARM9 owns the exit chord, including manual and lid locks. Exiting
        // here on a raw four-key chord could cut audio during a locked ride.
#ifdef MUSIC_USB
        pico_usb_step();
#else
        swiWaitForVBlank();
#endif
    }

#ifdef MUSIC_USB
    pico_usb_exit();
#endif
    SCHANNEL_CR(SPU_CH_CUE) = 0;
    spu_stop();
    return 0;
}
