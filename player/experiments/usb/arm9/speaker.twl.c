#include <nds.h>
#include <string.h>
#include "audio_out.h"
#include "pico.h"
#include "panel.h"
#include "receiver.h"
#include "ui.h"

// Keep the receiver and packet ring out of the SDK's smaller DS link window.
static usb_input_t packets __attribute__((aligned(32)));
static const volatile usb_input_t *input;
static receiver_t stream;

uint32_t speaker_request(void)
{
    memset(&packets,0,sizeof(packets));
    DC_FlushRange(&packets,sizeof(packets));
    input=memUncached(&packets);
    return USB_SPEAKER|((uintptr_t)&packets&0x00ffffffu);
}

void pico_speaker_run(void)
{
    if (!input || !receiver_init(&stream))
        ui_fatal("Speaker unavailable.\nCheck the cartridge.");
    unsigned volume=5,hold=0,step=0;
    bool muted=false;
    audio_set_gain(8192);
    scanKeys();
    uint32_t tick=cpuGetTiming();
    keysSetRepeat(18,4);
    speaker_display(volume,false,0,0,0);
    for (;;)
    {
        // The normal 200 Hz SPU interrupt wakes this foreground loop.
        // FIR work, touch/UI and USB are never done in the audio ISR.
        swiIntrWait(INTRWAIT_KEEP_FLAGS,IRQ_TIMER2|IRQ_VBLANK);
        receiver_pump(&stream,input);
        uint32_t now=cpuGetTiming();
        if (now-tick<33513982u/60) continue;
        tick+=33513982u/60;
        if (now-tick>33513982u/60) tick=now;
        pico_usb_poll();
        scanKeys();
        unsigned down=keysDown(),held=keysHeld(),rep=keysDownRepeat()|down;
        if (held&KEY_LID) held=down=rep=0;
        hold=(held&KEY_B)?hold+1:0;
        if (hold>=36) break;
        if ((rep&KEY_UP) && volume<20) volume++;
        if ((rep&KEY_DOWN) && volume) volume--;
        if (down&KEY_A) muted=!muted;
        audio_set_gain(muted?0:(volume*32768u+10)/20);
        if (step++%4==0 || down || (rep&(KEY_UP|KEY_DOWN)))
        {
            audio_status_t st;
            audio_get_status(&st);
            if (!(keysHeld()&KEY_LID))
                speaker_display(volume,muted,st.peak_l,st.peak_r,stream.rebuffers);
        }
    }
    audio_flush();
    resampler_free(&stream.src);
}
