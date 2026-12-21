// Keep ordinary DLDI behavior until a user explicitly reserves a recognized
// DSpico. No Slot-1 disk interface may initialize in the USB session.
#include <nds.h>
#include <nds/arm9/dldi.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "pico.h"
#include "panel.h"
#include "ui.h"

static bool reserved,speaker,started,pick;
static uint32_t report;
static unsigned silence;
bool pico_usb_speaker(void) { return speaker; }
unsigned pico_usb_state(void)
{
    return (reserved && !started) || silence>=180?USB_LOST:report>>28;
}
static const char *why="USB off";

const DISC_INTERFACE *__real_dldiGetInternal(void);
const DISC_INTERFACE *__wrap_dldiGetInternal(void)
{
    return reserved ? NULL : __real_dldiGetInternal();
}

bool pico_usb_reserved(void) { return reserved; }

static bool detected(void)
{
    const DLDI_INTERFACE *d=io_dldi_data;
    return d && d->ioInterface.ioType==0x4f434950u &&
           !memcmp(d->friendlyName,"DSpico DLDI",sizeof("DSpico DLDI")) &&
           (REG_SCFG_MC&(SCFG_MC_EJECTED|SCFG_MC_PWR_MASK))==SCFG_MC_PWR_ON;
}

void pico_usb_choose(void)
{
    if (!detected())
    {
        why="USB off: no PICO DLDI";
        return;
    }
    usb_menu_open();
    // Normal listening must not wait for the old 12 s USB chooser.
    // Pressing SELECT or beginning a choice grants the full reading time.
    unsigned hold=0,previous=USB_CHOICE_NONE,frames=75;
    bool extended=false;
    while (frames)
    {
        swiWaitForVBlank();
        scanKeys();
        uint32_t keys=keysHeld();
        if (keys&KEY_B) break;
        unsigned chord=keys&(KEY_A|KEY_X|KEY_Y|KEY_R);
        unsigned mode=chord==(KEY_A|KEY_X)?USB_CHOICE_SEND:
                      chord==(KEY_A|KEY_Y)?USB_CHOICE_SPEAKER:
                      chord==(KEY_A|KEY_R)?USB_CHOICE_RAM:
                      !chord?usb_menu_touch(keys):USB_CHOICE_NONE;
        if (!extended && (mode || (keys&KEY_SELECT)))
        {
            extended=true;
            frames=720;
        }
        if (mode!=previous) hold=0;
        previous=mode;
        if (mode) hold++;
        usb_menu_draw(mode,hold,(frames+59)/60);
        frames--;
        if (hold>=15)
        {
            if (mode!=USB_CHOICE_LOCAL && detected())
            {
                pick=mode==USB_CHOICE_RAM;
                reserved=!pick;
                speaker=mode==USB_CHOICE_SPEAKER;
            }
            break;
        }
    }
    usb_menu_close();
}

bool pico_usb_pick(void)
{
    if (!pick) return false;
    // The picker closes the track and all directories before reservation.
    if (!detected() || !pico_cache_pick()) { pick=false; return false; }
    if (!detected()) ui_fatal("DSpico was removed.");
    reserved=true;
    return true;
}

void pico_usb_start(void)
{
    if (!reserved) return;
    if (!speaker && !pick && chdir("sd:/")!=0)
        ui_fatal("A+X needs internal SD.\nRestart and use A+R for\na song on DSpico or B\nfor normal playback.");
    if (!detected())
    {
        why="USB off: slot changed";
        return;
    }
    uint32_t request=speaker?speaker_request():USB_CLOCK;
    sysSetCardOwner(BUS_OWNER_ARM7);
    started=fifoSendValue32(PICO_CHANNEL,request);
    why=started?"USB starting":"USB off: IPC failed";
}

// Allow the music application to finish its initial file and theme
// reads before exposing the 1 ms isochronous endpoint to a connected PC.
void pico_usb_connect(void)
{
    if (!started || speaker) return;
    if (!fifoSendValue32(PICO_CHANNEL,USB_REQUEST))
    {
        why="USB off: IPC failed";
        report=USB_LOST<<28;
    }
}

void pico_usb_poll(void)
{
    if (!started) return;
    if (silence<600) silence++;
    while (fifoCheckValue32(PICO_CHANNEL))
    {
        report=fifoGetValue32(PICO_CHANNEL);
        silence=0;
    }
}

void pico_usb_stop(void)
{
    if (!started || (report>>28)==USB_LOST) return;
    if (!fifoSendValue32(PICO_CHANNEL,USB_CLOSE)) return;
    for (int i=0;i<8;i++)
    {
        swiWaitForVBlank();
        pico_usb_poll();
        if ((report>>28)==USB_END || (report>>28)==USB_LOST) return;
    }
}

const char *pico_usb_diagnostics(void)
{
    static char line[36];
    if (!report && (!reserved || silence<180)) return why;
    unsigned state=report>>28;
    if (state==USB_LOST) return "USB off: cartridge error";
    if (state==USB_END) return "USB off";
    if (silence>=180) return "USB: ARM7 status timeout";
    if (state==USB_WAIT) return "USB: waiting for PC";
    if (state==USB_READY) return speaker?"USB: select output on PC":"USB: open recording on PC";
    if (state==USB_SLEEP) return "USB: host suspended";
    if (state==USB_IDLE) return "USB: waiting for audio";
    unsigned worst=((report>>18)&1023)*64000u/33514u;
    snprintf(line,sizeof(line),"USB 48k P%u E%u Max%uus",(unsigned)report&1023,
             (unsigned)(report>>10)&255,worst);
    return line;
}
