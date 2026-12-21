#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define chdir simulate_chdir
#include "../experiments/usb/arm9/choose.c"
#undef chdir

static DLDI_INTERFACE driver={"DSpico DLDI",{0x4f434950u}};
const DLDI_INTERFACE *io_dldi_data=&driver;
unsigned REG_SCFG_MC=8;
static unsigned frames, input, messages, assigned, ack, opens, held;
static unsigned touch;
static bool accept;
bool pico_cache_pick(void) { assert(!reserved && __wrap_dldiGetInternal()); return accept; }
void usb_menu_open(void) {}
void usb_menu_close(void) {}
unsigned usb_menu_touch(unsigned keys) { (void)keys; return frames>held?0:touch; }
void usb_menu_draw(unsigned mode,unsigned hold,unsigned seconds)
{
    assert(mode<=USB_CHOICE_LOCAL && hold<=15 && seconds && seconds<=12);
}
uint32_t speaker_request(void) { return 0x53200000u; }
void ui_fatal(const char *msg) { (void)msg; abort(); }
void sysSetCardOwner(bool arm9) { assert(!arm9); assigned++; }
void scanKeys(void) {}
unsigned keysHeld(void) { return frames>held ? 0:input; }
void swiWaitForVBlank(void) { frames++; }
bool fifoSendValue32(unsigned id, uint32_t v)
{
    assert(id==PICO_CHANNEL);
    messages++;
    if (v!=USB_CLOCK) ack=(v==USB_CLOSE?USB_END:USB_WAIT)<<28;
    return true;
}
bool fifoCheckValue32(unsigned id) { assert(id==PICO_CHANNEL); return ack!=0; }
uint32_t fifoGetValue32(unsigned id)
{
    assert(id==PICO_CHANNEL);
    unsigned value=ack;
    ack=0;
    return value;
}
int simulate_chdir(const char *path) { assert(!strcmp(path,"sd:/")); opens++; return 0; }
const DISC_INTERFACE *__real_dldiGetInternal(void) { return &driver.ioInterface; }

static void ordinary(unsigned keys,unsigned duration)
{
    input=keys; held=duration; frames=0;
    pico_usb_choose();
    assert(!pico_usb_reserved() && __wrap_dldiGetInternal()==&driver.ioInterface);
    pico_usb_start();
    assert(!messages && !assigned && !opens);
}
int main(void)
{
    unsigned both=KEY_A|KEY_X;
    ordinary(KEY_B|both,90);
    ordinary(KEY_X,200);
    ordinary(KEY_A,200);
    ordinary(0,200);
    assert(frames==75);
    ordinary(KEY_SELECT,120);
    assert(frames==720);
    ordinary(both,14);
    ordinary(KEY_Y,200);
    ordinary(KEY_Y|both,200);
    ordinary(KEY_A|KEY_Y,14);
    touch=USB_CHOICE_LOCAL;
    ordinary(0,20);
    touch=USB_CHOICE_SPEAKER;
    ordinary(0,14);
    touch=0;
    driver.ioInterface.ioType=0;
    ordinary(both,200);
    driver.ioInterface.ioType=0x4f434950;
    driver.friendlyName[4]='?';
    ordinary(both,200);
    driver.friendlyName[4]='c';
    io_dldi_data=NULL;
    ordinary(both,200);
    io_dldi_data=&driver;
    REG_SCFG_MC=9;
    ordinary(both,200);
    REG_SCFG_MC=0;
    ordinary(both,200);
    REG_SCFG_MC=8;
    pico_usb_choose();
    assert(pico_usb_reserved() && !__wrap_dldiGetInternal());
    pico_usb_start();
    assert(messages==1 && assigned==1 && opens==1 && !ack && !__wrap_dldiGetInternal());
    pico_usb_connect();
    pico_usb_poll();
    assert(strstr(pico_usb_diagnostics(),"waiting"));
    ack=USB_STREAM<<28 | 500<<18 | 4<<10 | 204;
    pico_usb_poll();
    assert(strstr(pico_usb_diagnostics(),"P204 E4 Max954us"));
    for (int i=0;i<181;i++) pico_usb_poll();
    assert(strstr(pico_usb_diagnostics(),"timeout"));
    pico_usb_stop();
    assert(messages==3 && strstr(pico_usb_diagnostics(),"off"));
    for (unsigned i=0;i<2;i++)
    {
        reserved=started=false; speaker=false; report=0; silence=0;
        frames=0; held=15;
        input=i?0:KEY_A|KEY_Y;
        touch=i?USB_CHOICE_SPEAKER:0;
        pico_usb_choose();
        assert(reserved && speaker && !__wrap_dldiGetInternal());
        pico_usb_start();
        assert(assigned==i+2 && opens==1);
        ack=USB_READY<<28;
        pico_usb_poll();
        assert(strstr(pico_usb_diagnostics(),"output"));
        pico_usb_stop();
    }
    for (int i=0;i<2;i++)
    {
        reserved=started=speaker=false; touch=frames=0; held=15; input=KEY_A|KEY_R;
        accept=i;
        pico_usb_choose();
        assert(!reserved && pick && __wrap_dldiGetInternal());
        assert(pico_usb_pick()==accept && reserved==accept);
        pico_usb_start();
        assert(opens==1 && speaker==false && !!__wrap_dldiGetInternal()==!accept);
    }
    puts("USB boot PASS: explicit choices, touch, no SD in speaker mode, DLDI isolation, timeout and stop");
}
