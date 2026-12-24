#include <nds.h>
#include "presses.h"

// Both functions of libnds are replaced by the linker (Makefile.arm9). Not in
// the DSi's own memory: they also run when the player is started as a DS program.
static presses_t presses;
static volatile uint16_t far_keys = KEYXY_X | KEYXY_Y | KEYXY_TOUCH;    // what only the ARM7 can read, a set bit = up

extern void __real_setTransferInputData(touchPosition *touch, uint16_t keyxy);
extern void __real_scanKeys(void);

// In the FIFO interrupt, once a frame: the stylus, X, Y and the lid from the ARM7.
void __wrap_setTransferInputData(touchPosition *touch, uint16_t keyxy)
{
    __real_setTransferInputData(touch, keyxy);
    far_keys = keyxy;
    presses_frame(&presses, (~REG_KEYINPUT & 0x3ff) | (keyxy & KEYXY_X ? 0 : KEY_X) | (keyxy & KEYXY_Y ? 0 : KEY_Y));
}

void __wrap_scanKeys(void)
{
    const int old = enterCriticalSection();
    __real_scanKeys();
    presses_look(&presses, keysDown(), keysHeld());
    leaveCriticalSection(old);
}

uint32_t presses_now(void)
{
    const uint32_t far = far_keys;
    return (~REG_KEYINPUT & 0x3ff) | (far & KEYXY_X ? 0 : KEY_X) | (far & KEYXY_Y ? 0 : KEY_Y) |
           (far & KEYXY_TOUCH ? 0 : KEY_TOUCH) | (far & KEYXY_LID ? KEY_LID : 0);
}

uint32_t presses_down(void) { return presses.down; }
uint32_t presses_up(void) { return presses.up; }
void presses_forget(void) { presses.down = 0; }
