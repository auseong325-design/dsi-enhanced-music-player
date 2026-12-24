// ARM7 core for the DS (NTR) player: the BlocksDS default services (input,
// touch, RTC, power/system FIFO) plus a stereo SPU stream. No wireless, no
// microphone, no DSi registers.
//
// Based on the BlocksDS default ARM7 core (Zlib; Michael Noland, Jason
// Rogers, Dave Murphy, Antonio Nino Diaz).

#include <nds.h>

#include "ntr_ipc.h"
#include "pen.h"
#include "spu_ipc.h"

volatile bool exit_loop = false;
static uint8_t master = 96;

static void power_button_callback(void)
{
    exit_loop = true;
}

static void vblank_handler(void)
{
    pen_input();
}

static void set_master(unsigned v)
{
    REG_SOUNDCNT = SOUNDCNT_ENABLE | SOUNDCNT_VOL(v);
}

// About 0.25 ms per step at 33.5 MHz. Called from the FIFO handler: the
// longest fade (64 steps, 16 ms) only delays input polling.
static void fade(unsigned from, unsigned to, unsigned steps)
{
    if (!steps)
    {
        set_master(to);
        return;
    }
    for (unsigned i = 1; i <= steps; i++)
    {
        set_master(from + ((int)to - (int)from) * (int)i / (int)steps);
        swiDelay(2090);
    }
}

static void spu_stop(unsigned steps)
{
    if (SCHANNEL_CR(NTR_CH_LEFT) & SOUNDXCNT_ENABLE)
        fade(master, 0, steps);
    SCHANNEL_CR(NTR_CH_LEFT) = 0;
    SCHANNEL_CR(NTR_CH_RIGHT) = 0;
    set_master(master);
}

// Volume 127 and full-left/right panning are both N=128 in the SPU (GBATEK:
// "127 is interpreted as 128"), i.e. exactly x1.0: 16-bit samples pass the
// channel stage unchanged. The master volume is the user volume.
static void spu_start(const ntr_msg_t *m)
{
    SCHANNEL_CR(NTR_CH_LEFT) = 0;
    SCHANNEL_CR(NTR_CH_RIGHT) = 0;
    master = m->volume;
    set_master(m->fade ? 0 : master);

    SCHANNEL_SOURCE(NTR_CH_LEFT) = m->left;
    SCHANNEL_SOURCE(NTR_CH_RIGHT) = m->right;
    SCHANNEL_TIMER(NTR_CH_LEFT) = (u16)(-(int)m->timer);
    SCHANNEL_TIMER(NTR_CH_RIGHT) = (u16)(-(int)m->timer);
    SCHANNEL_REPEAT_POINT(NTR_CH_LEFT) = 0;
    SCHANNEL_REPEAT_POINT(NTR_CH_RIGHT) = 0;
    SCHANNEL_LENGTH(NTR_CH_LEFT) = m->words;
    SCHANNEL_LENGTH(NTR_CH_RIGHT) = m->words;

    u32 base = SOUNDXCNT_ENABLE | SOUNDXCNT_REPEAT | SOUNDXCNT_FORMAT_16BIT |
               SOUNDXCNT_VOL_MUL(127) | SOUNDXCNT_VOL_DIV_1;
    int old = enterCriticalSection();
    SCHANNEL_CR(NTR_CH_LEFT) = base | SOUNDXCNT_PAN(0);
    SCHANNEL_CR(NTR_CH_RIGHT) = base | SOUNDXCNT_PAN(127);
    // Acknowledge at once: the ARM9 starts its sample clock on this word.
    fifoSendValue32(NTR_FIFO, NTR_ACK | m->cmd << 8 | (m->seq & 0xFF));
    leaveCriticalSection(old);
    fade(0, master, m->fade);
}

// libnds FIFO_PM handler (libnds7 system.c). Not in a public header; the
// link fails loudly if a later SDK renames it.
void powerValueHandler(u32 value, void *userdata);

// The libnds sleep request (PM_REQ_SLEEP) lowers the speaker bias, sets the
// sleep LED and only then arms IRQ_LID and enters sleep. Waking needs the
// lid-open edge: a lid opened during that ramp leaves the console asleep
// with the lid open until it is closed and opened again. Same sequence,
// except that it gives up whenever the lid is already open. The lid close
// timer (inputGetAndSend) and every other PM request stay libnds.
static void pm_handler(u32 value, void *userdata)
{
    if ((value & 0xFFFF0000) != PM_REQ_SLEEP)
    {
        powerValueHandler(value, userdata);
        return;
    }
    if (!(REG_KEYXY & KEYXY_LID))
        return;     // opened before the request arrived: nothing changed yet

    u32 ie = REG_IE;
    bool sound = REG_POWERCNT & POWER_SOUND;
    if (sound)
        swiChangeSoundBias(0, 0x400);
    int power = readPowerManagement(PM_CONTROL_REG);
    writePowerManagement(PM_CONTROL_REG, PM_LED_CONTROL(1));

    // Only the lid IRQ can preempt from here on. Drop an old lid edge, then
    // look at the lid once more right before sleeping.
    REG_IE = IRQ_LID;
    REG_IF = IRQ_LID;
    if (REG_KEYXY & KEYXY_LID)
    {
        swiSleep();
        swiDelay(838000);   // 100 ms, as libnds
    }

    REG_IE = ie;
    writePowerManagement(PM_CONTROL_REG, power);
    if (sound)
        swiChangeSoundBias(1, 0x400);
    resyncClock();
}

// The sound of the start and the bell of the drawer's desk, on a channel of
// their own. The master volume
// is the one of the music: at a low one the cue plays louder, without music
// it does not depend on it.
static void cue_handler(int bytes, void *userdata)
{
    (void)userdata;
    spu_cue_t cue;
    if (bytes != sizeof(cue) || fifoGetDatamsg(CUE_FIFO_CHANNEL, bytes, (u8 *)&cue) != bytes || !spu_cue_valid(&cue)) return;
    if (!cue.volume)
    {
        SCHANNEL_CR(SPU_CH_CUE) = 0;
        return;
    }
    if (cue.source && (SCHANNEL_CR(SPU_CH_CUE) & SOUNDXCNT_ENABLE)) return;
    if (!(SCHANNEL_CR(NTR_CH_LEFT) & SOUNDXCNT_ENABLE) && master < 96) set_master(master = 96);
    unsigned volume = cue.volume * 96 / (master ? master : 1);
    if (volume > 127) volume = 127;
    if (!cue.source)
    {
        SCHANNEL_VOL(SPU_CH_CUE) = volume;
        return;
    }
    SCHANNEL_SOURCE(SPU_CH_CUE) = cue.source;
    SCHANNEL_TIMER(SPU_CH_CUE) = (u16)-SPU_TIMER_CUE;
    SCHANNEL_REPEAT_POINT(SPU_CH_CUE) = 0;
    SCHANNEL_LENGTH(SPU_CH_CUE) = cue.words;
    SCHANNEL_CR(SPU_CH_CUE) = SOUNDXCNT_ENABLE | SOUNDXCNT_ONE_SHOT | SOUNDXCNT_FORMAT_ADPCM |
                              SOUNDXCNT_VOL_MUL(volume) | SOUNDXCNT_PAN(64);
}

static void fifo_handler(int bytes, void *userdata)
{
    (void)userdata;
    ntr_msg_t m;
    // BlocksDS discards an unread message on callback return. A partial
    // transfer must never become a channel address or a volume command.
    if (bytes != sizeof(m) || fifoGetDatamsg(NTR_FIFO, bytes, (u8 *)&m) != bytes)
        return;
    switch (m.cmd)
    {
    case NTR_CMD_START:
        if (!ntr_start_valid(&m)) break;
        spu_start(&m);
        return;
    case NTR_CMD_STOP:
        spu_stop(m.fade > 64 ? 64 : m.fade);
        break;
    case NTR_CMD_VOLUME:
        if (m.volume > 127) break;
        master = m.volume;
        if (SCHANNEL_CR(NTR_CH_LEFT) & SOUNDXCNT_ENABLE)
            set_master(master);
        break;
    default:
        return;
    }
    fifoSendValue32(NTR_FIFO, NTR_ACK | m.cmd << 8 | (m.seq & 0xFF));
}

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;

    enableSound();
    readUserSettings();
    ledBlink(LED_ALWAYS_ON);
    touchInit();

    irqInit();
    fifoInit();

    installSystemFIFO();
    fifoSetValue32Handler(FIFO_PM, pm_handler, NULL);
    fifoSetDatamsgHandler(NTR_FIFO, fifo_handler, NULL);
    fifoSetDatamsgHandler(CUE_FIFO_CHANNEL, cue_handler, NULL);
    pen_init();

    setPowerButtonCB(power_button_callback);
    initClockIRQTimer(LIBNDS_DEFAULT_TIMER_RTC);

    irqSet(IRQ_VBLANK, vblank_handler);
    irqEnable(IRQ_VBLANK);

    while (!exit_loop)
        swiWaitForVBlank();

    spu_stop(16);
    return 0;
}
