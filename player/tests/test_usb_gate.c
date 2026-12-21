// The Slot-1 gate with the SDK's side of the contract mocked: which
// cartridges may ever see a USB command, and what the file system is
// allowed to do to the cartridge while USB owns the slot.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../experiments/usb/arm9/gate.c"

unsigned REG_SCFG_MC=8;
static unsigned real_calls,owner_calls,starts,probes,reads,writes,clears,stops;
static int owner=-1;

static bool card_startup(void) { starts++; return true; }
static bool card_inserted(void) { probes++; return true; }
static bool card_read(sec_t s,sec_t n,void *b) { (void)s; (void)n; (void)b; reads++; return true; }
static bool card_write(sec_t s,sec_t n,const void *b) { (void)s; (void)n; (void)b; writes++; return true; }
static bool card_clear(void) { clears++; return true; }
static bool card_shutdown(void) { stops++; return true; }
static DLDI_INTERFACE driver={"DSpico DLDI",{0x4f434950u,0x23,card_startup,card_inserted,card_read,
                                             card_write,card_clear,card_shutdown}};
const DLDI_INTERFACE *io_dldi_data=&driver;
static bool unpatched;

const DISC_INTERFACE *__real_dldiGetInternal(void)
{
    real_calls++;
    owner=1;                    // the SDK takes the bus on every call
    return unpatched?NULL:&driver.ioInterface;
}
void sysSetCardOwner(bool arm9) { owner=arm9; owner_calls++; }

static unsigned card_ops(void) { return starts+probes+reads+writes+clears+stops; }

// Every way the file system can reach the cartridge through the proxy.
static bool file_system(bool expect)
{
    const DISC_INTERFACE *io=__wrap_dldiGetInternal();
    char sector[512]={0};
    assert(io);
    bool ok=io->startup();
    assert(ok==expect && io->readSectors(0,1,sector)==expect && io->writeSectors(0,1,sector)==expect &&
           io->clearStatus()==expect);
    // A mounted volume stays mounted while the slot is lent out.
    assert(io->isInserted() && io->shutdown());
    return ok;
}

// A cartridge or launch that is not a DSpico: ordinary DLDI, nothing else.
static void ordinary(const char *what)
{
    unsigned owners=owner_calls,before=card_ops(),calls=real_calls;
    if (pico_usb_present() || usb_gate_close() || pico_usb_reserved())
    {
        printf("USB offered for: %s\n",what);
        assert(0);
    }
    assert(owner_calls==owners && card_ops()==before);
    if (unpatched) { assert(!__wrap_dldiGetInternal()); return; }
    assert(file_system(true) && card_ops()==before+6 && real_calls==calls+1 && owner_calls==owners);
}

int main(void)
{
    const DISC_INTERFACE *first=__wrap_dldiGetInternal();
    assert(first && first!=&driver.ioInterface && first->ioType==0x4f434950u && first->features==0x23);
    assert(real_calls==1 && !owner_calls);
    // The menu is offered for this signature only, with the slot powered.
    assert(pico_usb_present());
    driver.ioInterface.ioType=0x49444c44u; ordinary("another driver type");
    driver.ioInterface.ioType=0x4f434950u;
    driver.friendlyName[4]='?'; ordinary("another driver name");
    driver.friendlyName[4]='c';
    strcpy(driver.friendlyName,"DSpico DLDI v2"); ordinary("a longer name");
    strcpy(driver.friendlyName,"DSpico DLDI");
    io_dldi_data=NULL; ordinary("launched from the internal SD");
    io_dldi_data=&driver;
    REG_SCFG_MC=9; ordinary("ejected");
    REG_SCFG_MC=0; ordinary("slot off");
    REG_SCFG_MC=4; ordinary("slot powering up");
    REG_SCFG_MC=8;
    // An unpatched ROM carries the SDK's placeholder driver.
    unpatched=true; driver.ioInterface.ioType=0x49444c44u; ordinary("no DLDI at all");
    unpatched=false; driver.ioInterface.ioType=0x4f434950u;
    assert(pico_usb_present() && __wrap_dldiGetInternal()==first);

    // Lend the slot to USB: one owner change, and from then on the SDK can
    // neither take the bus back nor reach the cartridge.
    unsigned calls=real_calls,before=card_ops();
    assert(usb_gate_close() && pico_usb_reserved() && owner==0 && owner_calls==1);
    assert(usb_gate_close() && owner_calls==1);
    for (int i=0;i<1000;i++)
    {
        assert(__wrap_dldiGetInternal()==first);
        assert(!file_system(false));
    }
    assert(real_calls==calls && card_ops()==before && owner==0 && owner_calls==1);
    // A missing or unpowered cartridge keeps the slot closed: a DLDI read
    // there would never return.
    REG_SCFG_MC=9;
    assert(!usb_gate_open() && pico_usb_reserved() && owner_calls==1 && !file_system(false));
    REG_SCFG_MC=0;
    assert(!usb_gate_open() && pico_usb_reserved());
    REG_SCFG_MC=8;
    assert(usb_gate_open() && !pico_usb_reserved() && owner==1 && owner_calls==2);
    assert(usb_gate_open() && owner_calls==2);
    assert(file_system(true) && card_ops()==before+6 && __wrap_dldiGetInternal()==first);
    // A cartridge that left meanwhile cannot be lent again.
    REG_SCFG_MC=9;
    assert(!usb_gate_close() && !pico_usb_reserved() && owner_calls==2);
    puts("USB gate PASS: DSpico-only menu, 9 foreign launches untouched, closed slot refuses 4000 requests");
}
