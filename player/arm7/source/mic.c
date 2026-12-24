// Recording for the drawer, and its own two sound channels (voice_ipc.h).
// The music's output is not touched: microphone and speakers share the clock
// that audio_out.c has set up.
#include <nds.h>
#include "spu_ipc.h"
#include "voice_ipc.h"
#include "mic.h"

// The storage code has NDMA 1.
enum { CH = 2, HALF = MIC_WORDS / 2, BLOCK = 8 };

static mic_ring_t *ring;
static mic_ring_t *volatile wanted;
static unsigned wait, half, at;
static bool runs;

static void fifo_start(void)
{
    // Overrun is cleared only while the FIFO is off.
    REG_MICCNT = 0;
    REG_MICCNT = MICCNT_CLEAR_FIFO | MICCNT_FORMAT_NORMAL | MICCNT_FREQ_DIV(0);
    REG_MICCNT = MICCNT_FORMAT_NORMAL | MICCNT_FREQ_DIV(0) | MICCNT_ENABLE |
                 (ring->mode == MIC_BY_IRQ ? MICCNT_ENABLE_IRQ | MICCNT_ENABLE_IRQ2 : 0);
}

// The FIFO asks for a copy at the moment its eighth word arrives. Words that
// came before the channel was ready are taken by hand.
static void copy_half(void)
{
    volatile uint32_t *to = ring->data + half * HALF;
    unsigned left = HALF;
    REG_NDMA_CR(CH) = 0;
    REG_NDMA_SRC(CH) = (uint32_t)&REG_MICDATA;
    REG_NDMA_BLENGTH(CH) = BLOCK;
    REG_NDMA_BDELAY(CH) = 0;
    for (int tries = 0; tries < 4; tries++)
    {
        while ((REG_MICCNT & MICCNT_NOT_EMPTY) && left > BLOCK)     // the name says otherwise: half full
        {
            for (int i = 0; i < BLOCK; i++) *to++ = REG_MICDATA;
            left -= BLOCK;
        }
        REG_NDMA_DEST(CH) = (uint32_t)to;
        REG_NDMA_LENGTH(CH) = left;
        REG_NDMA_CR(CH) = NDMA_SRC_FIX | NDMA_DST_INC | NDMA_BLOCK_SCALER(3) | NDMA_START_MIC | NDMA_IRQ_REQ |
                          NDMA_ENABLE;
        if (!(REG_MICCNT & MICCNT_NOT_EMPTY)) return;
        REG_NDMA_CR(CH) = 0;    // it arrived in between
    }
}

static void half_done(void)
{
    if (!runs) return;
    half ^= 1;
    ring->halves++;
    // A late interrupt let the FIFO run over: it has to start again.
    if (REG_MICCNT & MICCNT_OVERRUN)
    {
        ring->lost++;
        fifo_start();
    }
    copy_half();
}

static void fifo_ready(void)
{
    if (!runs) return;
    for (int i = 0; i < 16 && !(REG_MICCNT & MICCNT_EMPTY); i++)
    {
        ring->data[at] = REG_MICDATA;
        at = (at + 1) & (MIC_WORDS - 1);
        if (!(at & (HALF - 1))) ring->halves++;
    }
    if (REG_MICCNT & MICCNT_OVERRUN) { ring->lost++; fifo_start(); }
}

// The FIFO stops for good when it has run over, and with it what waits for its
// next words: neither copy nor interrupt would come again.
static void revive(void)
{
    int old = enterCriticalSection();
    if (ring->mode == MIC_BY_IRQ) fifo_ready();
    else if (REG_MICCNT & MICCNT_OVERRUN) { ring->lost++; fifo_start(); }
    leaveCriticalSection(old);
}

static void stop(void)
{
    runs = false;
    wait = 0;
    irqDisable(IRQ_NDMA(CH));
    irqDisableAUX(IRQ_MICEXT);
    REG_NDMA_CR(CH) = 0;
    REG_MICCNT = 0;
    if (!ring) return;
    cdcWriteReg(CDC_CONTROL, CDC_CONTROL_ADC_VOL_FINE, 0x80);
    cdcWriteReg(CDC_CONTROL, CDC_CONTROL_ADC_MIC, 0);
    cdcWriteReg(CDC_SOUND, CDC_SOUND_MIC_BIAS, 0);
    ring->state = MIC_OFF;
    ring = NULL;
}

// All access to the codec happens here, in the interrupt that also reads the
// touch panel, so the two never meet on the SPI bus.
void mic_frame(void)
{
    mic_ring_t *w = wanted;
    if (w != ring)
    {
        stop();
        if (!w) return;
        ring = w;
        if (!isDSiMode() || !cdcIsAvailable()) { w->state = MIC_NONE; return; }
        uint32_t ext = REG_SCFG_EXT;
        if (ext & SCFG_EXT_SCFG_MBK_REG)
        {
            // Some loaders leave these off although they may be used.
            REG_SCFG_EXT = ext | SCFG_EXT_NDMA | SCFG_EXT_MIC;
            ext = REG_SCFG_EXT;
        }
        if (!(ext & SCFG_EXT_NDMA)) w->mode = MIC_BY_IRQ;
        w->lost = w->halves = 0;
        w->state = MIC_WARM;
        cdcWriteReg(CDC_SOUND, CDC_SOUND_MIC_BIAS, 0x03);
        cdcWriteReg(CDC_CONTROL, CDC_CONTROL_ADC_MIC, 0x80);
        wait = 3;               // the converter needs 20 ms
        return;
    }
    if (runs && (REG_MICCNT & MICCNT_OVERRUN)) revive();
    if (!ring || !wait || --wait) return;
    cdcWriteReg(CDC_CONTROL, CDC_CONTROL_ADC_VOL_FINE, 0);
    cdcWriteReg(CDC_SOUND, CDC_SOUND_MIC_GAIN, ring->gain > 119 ? 119 : ring->gain);
    half = at = 0;
    runs = true;
    if (ring->mode == MIC_BY_IRQ)
    {
        irqSetAUX(IRQ_MICEXT, fifo_ready);
        irqEnableAUX(IRQ_MICEXT);
    }
    else
    {
        irqSet(IRQ_NDMA(CH), half_done);
        irqEnable(IRQ_NDMA(CH));
        copy_half();
    }
    fifo_start();
    ring->state = MIC_RUNS;
}

static void message(u32 value, void *userdata)
{
    (void)userdata;
    wanted = value && mic_ring_valid(value) ? (mic_ring_t *)value : NULL;
}

static void play(int bytes, void *userdata)
{
    (void)userdata;
    voice_play_t p;
    if (bytes != sizeof(p) || fifoGetDatamsg(VOICE_FIFO_CHANNEL, bytes, (u8 *)&p) != bytes) return;
    SCHANNEL_CR(VOICE_CH_LEFT) = 0;
    SCHANNEL_CR(VOICE_CH_RIGHT) = 0;
    if (!p.words || !voice_play_valid(&p)) return;
    for (int ch = VOICE_CH_LEFT; ch <= VOICE_CH_RIGHT; ch++)
    {
        SCHANNEL_SOURCE(ch) = p.source;
        SCHANNEL_TIMER(ch) = (u16)(-SPU_TIMER_47K);
        SCHANNEL_REPEAT_POINT(ch) = 0;
        SCHANNEL_LENGTH(ch) = p.words;
    }
    const u32 cr = SOUNDXCNT_ENABLE | SOUNDXCNT_FORMAT_16BIT | SOUNDXCNT_VOL_MUL(p.volume) | SOUNDXCNT_VOL_DIV_1 |
                   (p.loop ? SOUNDXCNT_REPEAT : SOUNDXCNT_ONE_SHOT);
    int old = enterCriticalSection();
    SCHANNEL_CR(VOICE_CH_LEFT) = cr | SOUNDXCNT_PAN(0);
    SCHANNEL_CR(VOICE_CH_RIGHT) = cr | SOUNDXCNT_PAN(127);
    leaveCriticalSection(old);
}

void mic_halt(void)
{
    SCHANNEL_CR(VOICE_CH_LEFT) = 0;
    SCHANNEL_CR(VOICE_CH_RIGHT) = 0;
    wanted = NULL;
    runs = false;
    REG_NDMA_CR(CH) = 0;
    REG_MICCNT = 0;
}

void mic_init(void)
{
    fifoSetValue32Handler(VOICE_FIFO_CHANNEL, message, NULL);
    fifoSetDatamsgHandler(VOICE_FIFO_CHANNEL, play, NULL);
}
