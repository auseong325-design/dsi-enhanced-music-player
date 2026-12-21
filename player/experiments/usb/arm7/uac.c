// USB Audio Class 1.0. A session exposes just one direction. DSpico command layout
// and two-word event format follow the LNH team's USB examples (see NOTICE).
// Endpoint 0 handles standard requests. 0x81 mirrors the SPU, or 0x01
// feeds the dedicated speaker. No microphone or storage endpoints.
#include "uac.h"
#include <string.h>

#define ISO 0x81u
#define OUT 0x01u
#define EP0_IN 0x80u
#define CMD(sub,ep,arg) (0xe8000000u | ((uint32_t)(sub)<<16) | ((uint32_t)(ep)<<8) | (arg))
#define DATA(bank,ep,start) (0xe9000000u | ((uint32_t)(bank)<<16) | ((uint32_t)(ep)<<8) | (start))
#define LAST 0x80000000u
enum { IDLE, DATA_IN, STATUS_IN, STATUS_OUT, ASSIGN };
enum {
    INIT=1, BEGIN_ADDRESS=2, DISCONNECT=5, CLOSE_ALL=8, STALL=9,
    FINISH_ADDRESS=12, OPEN=13, CLEAR_EVENTS=14, DEINIT=15, XFER=16,
    ENABLE_IRQ=17, DISABLE_IRQ=18
};
static usb_block_t audio[2], ctrl;

// Prototype VID/PID for local development only. No serial or device IDs.
static const uint8_t descriptor[] = {
    18,1,0,2, 0,0,0,64, 0xfe,0xca,0x1a,0x5d, 0,1, 1,2,0,1
};

// UAC1 AC, AS zero-bandwidth, AS active, PCM Type I, synchronous ISO.
static const uint8_t config[] = {
    9,2,100,0, 2,1,0,0x80,50,
    9,4,0,0,0, 1,1,0,0,                     // audio control
    9,0x24,1,0,1, 30,0,1,1,
    12,0x24,2,1, 3,6,0, 2,3,0,0,0,           // stereo line connector
    9,0x24,3,2, 1,1,0,1,0,                   // USB streaming terminal
    9,4,1,0,0, 1,2,0,0,                       // zero bandwidth
    9,4,1,1,1, 1,2,0,0,
    7,0x24,1,2,1, 1,0,
    11,0x24,2,1,2,2,16,1,0x80,0xbb,0,        // Type I, 48000, stereo s16
    9,5,ISO,0x0d,USB_PACKET,0,1,0,0,          // synchronous ISO IN
    7,0x25,1,0,0,0,0
};
_Static_assert(sizeof(config)==100 && USB_PACKET==192, "UAC descriptor length");

static void configuration(uint8_t *p,bool speaker)
{
    memcpy(p,config,sizeof(config));
    if (!speaker) return;
    // The speaker reverses the terminal types, not the terminal IDs.
    enum { input=9+9+9, output=input+12, general=output+9+9+9, endpoint=general+7+11 };
    _Static_assert(endpoint+9+7==sizeof(config), "UAC endpoint location");
    p[input+4]=1; p[input+5]=1;     // USB streaming input
    p[output+4]=1; p[output+5]=3;   // physical speaker
    p[general+3]=1;                 // bTerminalLink
    p[endpoint+2]=OUT;
}

static bool cmd(unsigned sub,unsigned ep)
{
    return pico_control(CMD(sub,ep,0),0);
}

static void reset(uac_t *d)
{
    *d=(uac_t){.speaker=d->speaker};
    pico_resync();
}

bool uac_start(uac_t *d,bool speaker)
{
    d->speaker=speaker;
    reset(d);
    return cmd(CLEAR_EVENTS,0) && cmd(INIT,0) && cmd(ENABLE_IRQ,0);
}

void uac_stop(uac_t *d)
{
    if (cmd(DISABLE_IRQ,0) && cmd(DISCONNECT,0) && cmd(CLOSE_ALL,0))
        (void)cmd(DEINIT,0);
    reset(d);
}

// Preload the alternate 512-byte cartridge buffer while preparing the
// following PCM packet in WRAM. No transfer reads beyond a USB block.
static bool stage(uac_t *d)
{
    if (!pico_write(DATA(d->bank,ISO,0),USB_PACKET,&audio[d->prepared])) return false;
    d->prepared ^= 1;
    pico_render(audio[d->prepared].pcm);
    return pico_finish();
}

static bool arm_out(uac_t *d)
{
    d->pending=true;
    return pico_control(CMD(XFER,OUT,d->bank),USB_PACKET);
}

static bool start_iso(uac_t *d)
{
    if (d->speaker)
    {
        d->bank=0;
        return arm_out(d);
    }
    memset(audio,0,sizeof(audio));
    d->prepared=0;
    d->bank=1;
    d->pending=true;
    // Prime both banks with silence. Begin the next packet during the
    // second upload, then service transfer completions at one per ms.
    return pico_write(DATA(0,ISO,1),USB_PACKET,&audio[0]) && pico_finish() && stage(d);
}

static bool send_next(uac_t *d)
{
    if (!pico_control(CMD(XFER,ISO,d->bank),USB_PACKET)) return false;
    d->pending=true;
    d->bank^=1;
    return stage(d);
}

static bool reject(uac_t *d)
{
    d->control=IDLE;
    d->rejected++;
    return cmd(STALL,0) && cmd(STALL,EP0_IN);
}

static bool ack(uac_t *d)
{
    d->control=STATUS_IN;
    return pico_control(DATA(0,EP0_IN,1),0);
}

static bool respond(uac_t *d,unsigned size,unsigned limit)
{
    if (!limit) return reject(d);
    d->control_bytes=size<limit?size:limit;
    d->control=DATA_IN;
    if (size>d->control_bytes) memset(ctrl.bytes+d->control_bytes,0,size-d->control_bytes);
    // The RP2040 endpoint controller divides a single transfer into EP0
    // packets. None of these descriptors ends on a 64-byte boundary.
    return pico_write(DATA(0,EP0_IN,1),d->control_bytes,&ctrl) && pico_finish();
}

static bool get_descriptor(uac_t *d,unsigned value,unsigned index,unsigned len)
{
    if (value==0x0100 && index==0)
    {
        memcpy(ctrl.bytes,descriptor,sizeof(descriptor));
        if (d->speaker) ctrl.bytes[10]=0x1b; // separate Windows device instance
        return respond(d,sizeof(descriptor),len);
    }
    if (value==0x0200 && index==0)
    {
        configuration(ctrl.bytes,d->speaker);
        return respond(d,sizeof(config),len);
    }
    if (value==0x0300 && !index)
    {
        ctrl.bytes[0]=4; ctrl.bytes[1]=3; ctrl.bytes[2]=9; ctrl.bytes[3]=4;
        return respond(d,4,len);
    }
    if ((value==0x0301 || value==0x0302) && (index==0x409 || !index))
    {
        const char *s=value==0x0301 ? "DSi Music" :
                      d->speaker ? "DSi Music Speaker" : "DSi Music USB Audio Lab";
        unsigned n=2;
        while (*s) { ctrl.bytes[n]=(uint8_t)*s++; n+=2; }
        ctrl.bytes[0]=(uint8_t)n; ctrl.bytes[1]=3;
        return respond(d,n,len);
    }
    return reject(d);
}

static bool setup(uac_t *d,unsigned type,unsigned request,unsigned value,unsigned index,unsigned length)
{
    d->control=IDLE;
    memset(&ctrl,0,sizeof(ctrl));
    if (type==0x80 && request==6)
        return get_descriptor(d,value,index,length);
    if (type==0 && request==5 && !index && !length && value<128 && !d->cfg)
    {
        d->control=ASSIGN;
        d->address=(uint8_t)value;
        return cmd(BEGIN_ADDRESS,0);   // Controller sends the status packet
    }
    if (type==0 && request==9 && !index && !length && value<2)
    {
        if (d->alt && !cmd(CLOSE_ALL,0)) return false;
        d->cfg=(uint8_t)value;
        d->alt=0;
        d->pending=false;
        pico_resync();
        return ack(d);
    }
    if (type==0x80 && request==8 && !value && !index && length==1)
    {
        ctrl.bytes[0]=d->cfg;
        return respond(d,1,length);
    }
    if (!request && !value && length==2 &&
        ((type==0x80 && index==0) || (type==0x81 && d->cfg && index<2) ||
         (type==0x82 && (!index || index==EP0_IN || (index==(d->speaker?OUT:ISO) && d->alt)))))
        return respond(d,2,length);
    if (type==0x81 && request==10 && !value && d->cfg && index<2 && length==1)
    {
        ctrl.bytes[0]=index?d->alt:0;
        return respond(d,1,length);
    }
    if (type==1 && request==11 && d->cfg && !length && index<2 && value<=index)
    {
        if (!index || value==d->alt) return ack(d);
        d->alt=(uint8_t)value;
        d->pending=false;
        pico_resync();
        if (!value) return cmd(CLOSE_ALL,0) && ack(d);
        return pico_control(CMD(OPEN,d->speaker?OUT:ISO,1),USB_PACKET) && ack(d) && start_iso(d);
    }
    return reject(d);
}

static bool complete(uac_t *d,unsigned ep,unsigned size)
{
    if (ep==(d->speaker?OUT:ISO) && d->alt && d->pending)
    {
        d->pending=false;
        d->packets++;
        if (size!=USB_PACKET) d->short_packets++;
        if (d->suspended) return true;
        if (!d->speaker) return send_next(d);
        // Queue the next OUT transaction *before* draining the previous
        // bank. A short or malformed packet must not replay stale bytes.
        unsigned bank=d->bank;
        d->bank^=1;
        if (!arm_out(d)) return false;
        if (size!=USB_PACKET) { pico_receive(NULL); return true; }
        if (!pico_read(bank,&audio[0])) return false;
        pico_receive(audio[0].pcm);
        return true;
    }
    if (ep==EP0_IN && d->control==DATA_IN)
    {
        if (size!=d->control_bytes) return reject(d);
        d->control=STATUS_OUT;
        return cmd(XFER,0);
    }
    if (ep==EP0_IN && d->control==ASSIGN && !size)
    {
        d->control=IDLE;
        return cmd(FINISH_ADDRESS,d->address);
    }
    if ((ep==0 && d->control==STATUS_OUT) || (ep==EP0_IN && d->control==STATUS_IN))
        d->control=IDLE;
    return true;
}

// Optional bounded IRQ fast path. Only a full ISO packet can rotate
// the endpoint banks. Defer even the second word of SETUP
// to the main loop. The audio for the next upload is ready in WRAM.
bool uac_rearm(uac_t *d,bool *more)
{
    *more=true;
    if (!d->pending || !d->alt || d->suspended || d->buffered)
        return true;
    if (!pico_dequeue(&d->early)) return false;
    unsigned ep=d->speaker?OUT:ISO;
    if ((d->early&~LAST)==(0x30000000u|(USB_PACKET<<8)|ep))
    {
        *more=!(d->early&LAST);
        return complete(d,ep,USB_PACKET);
    }
    d->buffered=true;
    return true;
}

bool uac_event(uac_t *d,bool *more)
{
    uint32_t first,second;
    if (d->buffered)
    {
        d->buffered=false;
        first=d->early;
    }
    else if (!pico_dequeue(&first)) return false;
    *more=!(first&LAST);
    first&=~LAST;
    if (first & (1u<<30))
    {
        if (!*more || !pico_dequeue(&second)) return false;
        *more=!(second&LAST);
        unsigned type=((first>>22)&0x80)|((second>>24)&127);
        return setup(d,type,(second>>16)&255,second&65535,first&65535,(first>>16)&8191);
    }
    if ((first>>28)==3) return complete(d,first&255,(first>>8)&8191);
    if (first==1 || first==2) reset(d);
    else if (first==3) { d->suspended=true; pico_resync(); }
    else if (first==4)
    {
        d->suspended=false;
        if (d->alt && !d->pending) return d->speaker?arm_out(d):send_next(d);
    }
    else if (!first) *more=false;
    return true;
}
