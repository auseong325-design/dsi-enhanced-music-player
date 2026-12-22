// Slot-1 has one owner at a time: the SDK's DLDI on the ARM9, or the USB
// driver on the ARM7. The SDK asks for the disk interface on every status
// and mount call, takes the bus while doing so, and keeps the pointer it got
// at the first mount. So it gets this proxy from the first call on. While
// USB owns the slot, the bus owner is left alone and every sector request is
// refused before it can reach the cartridge. The volume stays mounted and
// files that are not touched meanwhile stay valid.
//
// The DLDI driver has no way to notice a cartridge that stopped: it accepts
// whatever is on the bus as sector data. A directory then lists nonsense,
// and a FAT update computed from it would destroy the card. So the first
// sector is remembered as it was when the volume got mounted. The slot is
// only lent, and the volume only comes back, while it still reads the same.
// Once it did not, no request passes until it does again.
//
// Without a recognized DSpico the gate never closes and no card command is
// ever sent from here: any other DLDI device behaves as it always did.
#include <nds.h>
#include <nds/arm9/dldi.h>
#include <string.h>
#include "pico.h"

static bool closed, mounted, doubtful;
static const DISC_INTERFACE *card;
static uint8_t before[512] __attribute__((aligned(32))), after[512] __attribute__((aligned(32)));

const DISC_INTERFACE *__real_dldiGetInternal(void);

static bool startup(void) { return !closed && card && card->startup(); }
static bool inserted(void) { return closed || (card && card->isInserted()); }
static bool clear_status(void) { return !closed && card && card->clearStatus(); }
static bool shutdown(void) { return closed || !card || card->shutdown(); }

// Without a card in the cartridge there is no volume to protect.
static bool unchanged(void)
{
    for (int n = 0; n < 3 && mounted; n++)
        if (card->readSectors(0, 1, after) && !memcmp(before, after, sizeof(before))) return true;
    return !mounted;
}

static bool usable(void)
{
    if (closed || !card) return false;
    if (doubtful) doubtful = !unchanged();
    return !doubtful;
}

static void remember(sec_t sector, sec_t count, const uint8_t *data)
{
    if (sector || !count || data[510] != 0x55 || data[511] != 0xaa) return;
    memcpy(before, data, sizeof(before));
    mounted = true;
}

static bool read_sectors(sec_t sector, sec_t count, void *buffer)
{
    if (!usable() || !card->readSectors(sector, count, buffer)) return false;
    if (!mounted) remember(sector, count, buffer);
    return true;
}

static bool write_sectors(sec_t sector, sec_t count, const void *buffer)
{
    if (!usable() || !card->writeSectors(sector, count, buffer)) return false;
    remember(sector, count, buffer);
    return true;
}

static DISC_INTERFACE proxy = {
    .startup = startup, .isInserted = inserted, .readSectors = read_sectors,
    .writeSectors = write_sectors, .clearStatus = clear_status, .shutdown = shutdown
};

const DISC_INTERFACE *__wrap_dldiGetInternal(void)
{
    if (closed) return &proxy;
    const DISC_INTERFACE *io = __real_dldiGetInternal();
    if (!io) return NULL;
    card = io;
    proxy.ioType = io->ioType;
    proxy.features = io->features;
    return &proxy;
}

static bool powered(void)
{
    return (REG_SCFG_MC & (SCFG_MC_EJECTED | SCFG_MC_PWR_MASK)) == SCFG_MC_PWR_ON;
}

// The launcher patched this ROM for the cartridge it started from. Only
// that DLDI signature proves the USB commands will reach DSpico firmware.
bool pico_usb_present(void)
{
    const DLDI_INTERFACE *d = io_dldi_data;
    return d && d->ioInterface.ioType == 0x4f434950u &&
           !memcmp(d->friendlyName, "DSpico DLDI", sizeof("DSpico DLDI")) && powered();
}

bool pico_usb_reserved(void) { return closed; }

bool usb_gate_close(void)
{
    if (closed) return true;
    if (!pico_usb_present()) return false;
    doubtful = !unchanged();
    if (doubtful) return false;
    closed = true;
    sysSetCardOwner(BUS_OWNER_ARM7);
    return true;
}

// A DLDI read on a missing cartridge never returns. Stay closed then.
bool usb_gate_open(void)
{
    if (!closed) return true;
    if (!powered()) return false;
    sysSetCardOwner(BUS_OWNER_ARM9);
    if (!unchanged())
    {
        sysSetCardOwner(BUS_OWNER_ARM7);
        return false;
    }
    closed = false;
    return true;
}
