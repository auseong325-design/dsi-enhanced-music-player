// Nonblocking single-request analysis on the UI thread. The DSP never
// receives an address into a live decoder, filter, FIFO or SPU ring.
#include <string.h>
#include "scope.h"

_Static_assert(FFT_WINDOW == ANALYSIS_FRAMES && FFT_BANDS == ANALYSIS_BANDS, "analysis ABI");
#define TIMEOUT (33513982u/5u)

enum state { OFF, BOOT, READY, BUSY, DONE, LOST };
static enum state phase;
static uint16_t sequence, sum;
static uint32_t submitted;
static int16_t window[2*FFT_WINDOW] __attribute__((aligned(1024)));
static uint16_t reply[FFT_REPLY_WORDS];
static bool discard, on_screen;

static void stop(bool lost)
{
    if (phase != OFF && phase != LOST) scope_off();
    discard = on_screen = false;
    phase = lost ? LOST : OFF;
}

bool scope_failed(void) { return phase == LOST; }

static bool check_reply(void)
{
    if (reply[12] > FFT_WINDOW/2 || reply[13]!=FFT_RESULT_MAGIC ||
        reply[14]!=sum || reply[15]!=sequence) return false;
    for (int i=0;i<12;i++)
        if ((reply[i]&255)>60 || (reply[i]>>8)>60) return false;
    return true;
}

void scope_tick(uint32_t clock, bool active)
{
    if (phase == LOST || phase == OFF) return;
    if (!active)
    {
        stop(false);
        return;
    }
    if (phase != BOOT && phase != BUSY) return;
    uint16_t ack;
    if (!scope_reply(&ack))
    {
        if (clock-submitted > TIMEOUT) stop(true);
        return;
    }
    if (phase == BOOT)
    {
        if (ack == FFT_BOOT) phase = READY;
        else stop(true);
        return;
    }
    if (ack != sequence || !scope_read(reply) || !check_reply()) stop(true);
    else phase = discard ? READY : DONE;
    discard = false;
}

bool scope_display(spectrum_t *output, const int16_t *pcm, bool discontinuity, uint32_t clock)
{
    if (phase == OFF)
    {
        sequence = 0;
        phase = scope_boot() ? BOOT : LOST;
        submitted = clock;
    }
    if (discontinuity)
    {
        on_screen = false;
        if (phase == BUSY) discard = true;
        if (phase == DONE) phase = READY;
    }
    if (phase == DONE)
    {
        // Both displays describe the very same window. Cross-check the
        // first and every 128th frame against the full ARM9 implementation.
        if ((sequence & 127) == 1)
        {
            analyze_pcm(output,window);
            if (output->strongest_bin != reply[12]) stop(true);
            for (int i=0;i<FFT_BANDS;i++)
                if (output->bars[i] != ((reply[i/2] >> (8*(i&1))) & 255)) stop(true);
        }
        else
        {
            analyze_wave(output,window);
            for (int i=0;i<FFT_BANDS;i++)
                output->bars[i]=(uint8_t)(reply[i/2] >> (8*(i&1)));
            output->strongest_bin=reply[12];
        }
        if (phase == DONE)
        {
            on_screen = true;
            phase = READY;
        }
    }
    if (phase == READY)
    {
        if (++sequence == FFT_ERROR) sequence = 1;
        sum = 0;
        for (int i=0;i<2*FFT_WINDOW;i++)
        {
            window[i] = pcm[i];
            sum += (uint16_t)pcm[i];
        }
        if (scope_submit(window,sequence))
        {
            phase = BUSY;
            submitted = clock;
        }
        else stop(true);
    }
    // Don't recompute a full FFT while the DSP works on the next frame.
    if (!on_screen) analyze_pcm(output,pcm);
    return on_screen;
}
