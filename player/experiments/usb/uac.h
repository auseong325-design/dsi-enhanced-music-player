#ifndef MUSIC_UAC_H
#define MUSIC_UAC_H
#include "mirror.h"

typedef union {
    uint32_t words[128];
    int16_t pcm[256];
    uint8_t bytes[512];
} usb_block_t;

typedef struct {
    uint32_t packets, short_packets, rejected;
    uint16_t control_bytes;
    uint8_t cfg, alt, address, control, bank, prepared;
    bool suspended, pending, speaker;
    uint32_t early;
    bool buffered;
} uac_t;

bool uac_start(uac_t *device, bool speaker);
bool uac_event(uac_t *device, bool *more);
bool uac_rearm(uac_t *device, bool *more);
void pico_irq_budget(bool enable);
void uac_stop(uac_t *device);

// Platform calls, supplied by Slot-1 on the ARM7 or by the protocol tests.
// Each nonempty payload is backed by a complete, initialized 512-byte block.
bool pico_control(uint32_t command, uint32_t argument);
bool pico_dequeue(uint32_t *event);
bool pico_write(uint32_t command, uint32_t length, const usb_block_t *block);
bool pico_finish(void);
bool pico_read(unsigned bank, usb_block_t *block);
void pico_receive(const int16_t *pcm);
void pico_render(int16_t *pcm);
void pico_resync(void);

#endif
