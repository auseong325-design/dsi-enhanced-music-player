// One producer (ARM7), one reader (ARM9). The ARM9 flushes and invalidates
// before handing this aligned object to the ARM7, then uses its uncached alias.
// A single naturally aligned word publishes both generation and packet index.
#ifndef MUSIC_USB_INPUT_H
#define MUSIC_USB_INPUT_H
#include "mail.h"
#include "mirror.h"

#define INPUT_COUNT 64u
#define INPUT_INDEX 0x00ffffffu
#define INPUT_EPOCH 0x01000000u
#define USB_SPEAKER 0x53000000u
#define USB_LINKED  0x54000000u     // the same with a remote and PC volume
#define USB_TALKING 0x55000000u     // and messages: a usb_talk_t

typedef struct {
    uint32_t stamp;
    uint32_t padding[7];
    int16_t samples[INPUT_COUNT][USB_FRAMES*2];
} usb_input_t;
_Static_assert(sizeof(usb_input_t)%32==0 && !(INPUT_COUNT&(INPUT_COUNT-1)), "USB shared ring");

typedef struct {
    usb_input_t sound;
    usb_mail_t mail;
} usb_talk_t;

static inline void input_reset(volatile usb_input_t *q)
{
    q->stamp=(q->stamp+INPUT_EPOCH)&~INPUT_INDEX;
}

static inline void input_packet(volatile usb_input_t *q,const int16_t *stereo)
{
    uint32_t n=q->stamp;
    volatile int16_t *dest=q->samples[n&(INPUT_COUNT-1)];
    for (unsigned i=0;i<USB_FRAMES*2;i++) dest[i]=stereo?stereo[i]:0;
    q->stamp=(n&~INPUT_INDEX)|((n+1)&INPUT_INDEX);
}
#endif
