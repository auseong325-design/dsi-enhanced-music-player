// The DSpico USB firmware and the controller below it, as far as the player
// can tell, and a USB host at the other end of the cable. Written from the
// published source (ntrCardRomGameUsb.cpp and its TinyUSB driver), not from
// uac.c, and shared by the protocol test and the emulated cartridge.
//
// Everything that ends in a panic, a failed assertion or an access through
// an empty pointer on the RP2040 sets `dead`. The real cartridge answers
// nothing after that, its SD card included, until it loses power.
#ifndef TEST_DSPICO_H
#define TEST_DSPICO_H
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { DSP_QUEUE=64, DSP_MEMORY=4096, DSP_FIRST=0x180, DSP_HANDLERS=3 };
enum { DSP_NAK=-1, DSP_STALL=-2, DSP_GONE=-3 };
enum { DSP_CONTROL, DSP_ISO, DSP_BULK, DSP_INTERRUPT };

typedef struct {
    bool open, active, available, halted, finished;
    uint8_t type, next_pid, pid;
    uint16_t size, length;
    uint8_t *user;              // where a received packet goes
    uint8_t packet[512];        // a sent packet: copied when it is armed
} dsp_end_t;

typedef struct {
    const char *dead;
    bool ready, irq, pull, frames, frame_int, frame_seen;
    bool reset, idle, resumed, asked, waking;
    unsigned inits, memory, address, frame;
    uint8_t setup[8];
    uint8_t buffer[32][1024];
    dsp_end_t end[16][2];       // [number][1 for IN]
    uint32_t queue[DSP_QUEUE];
    unsigned head, tail;
    // What went wrong without stopping it.
    unsigned lost_events, wrong_toggle, frame_events;
    // Loops that a check of the player's side is interested in.
    unsigned most_memory, armed_keys, closes;
} dsp_t;

static inline void dsp_kill(dsp_t *f,const char *why) { if (!f->dead) f->dead=why; }

static inline bool dsp_line(const dsp_t *f) { return !f->dead && f->head!=f->tail; }

static inline void dsp_push(dsp_t *f,const uint32_t *words,unsigned n)
{
    unsigned used=(f->tail+DSP_QUEUE-f->head)%DSP_QUEUE;
    if (used+n>DSP_QUEUE-1) { f->lost_events++; return; }
    for (unsigned i=0;i<n;i++) { f->queue[f->tail]=words[i]; f->tail=(f->tail+1)%DSP_QUEUE; }
}
static inline void dsp_event(dsp_t *f,uint32_t word) { dsp_push(f,&word,1); }

static inline void dsp_close_all(dsp_t *f)
{
    for (int n=1;n<16;n++) for (int d=0;d<2;d++)
    {
        // The packet is accounted for by the next interrupt, which then
        // finds an endpoint that knows nothing of it.
        bool finished=f->end[n][d].finished;
        memset(&f->end[n][d],0,sizeof(dsp_end_t));
        f->end[n][d].finished=finished;
    }
    f->memory=DSP_FIRST;
}

// The controller interrupt. Runs at once whenever it is allowed to.
static inline void dsp_service(dsp_t *f)
{
    if (f->dead || !f->irq) return;
    if (f->frame_int && f->frame_seen)
    {
        f->frame_seen=false;
        if (!f->frames) f->frame_int=false;
        f->frame_events++;
        dsp_event(f,0x20000000u|(f->frame&2047));
    }
    for (int n=0;n<16;n++) for (int d=1;d>=0;d--)
    {
        dsp_end_t *e=&f->end[n][d];
        if (!e->finished) continue;
        e->finished=false;
        if (!e->active) { dsp_kill(f,"completion on an inactive endpoint"); return; }
        e->active=false;
        dsp_event(f,0x30000000u|((uint32_t)e->length<<8)|(uint32_t)(d?0x80|n:n));
    }
    if (f->asked)
    {
        f->asked=false;
        for (int d=0;d<2;d++)
        {
            dsp_end_t *e=&f->end[0][d];
            if (e->active) e->active=e->available=false;
            e->next_pid=1;
        }
        const uint8_t *s=f->setup;
        uint32_t w[2]={
            0x40000000u|((uint32_t)(((s[6]|s[7]<<8)&0x1fff))<<16)|((uint32_t)(s[0]>>7)<<29)|(uint32_t)(s[4]|s[5]<<8),
            (uint32_t)(s[2]|s[3]<<8)|((uint32_t)s[1]<<16)|((uint32_t)(s[0]&0x7f)<<24)
        };
        dsp_push(f,w,2);
    }
    if (f->reset) { f->reset=false; f->address=0; dsp_close_all(f); dsp_event(f,1); }
    if (f->idle) { f->idle=false; dsp_event(f,3); }
    if (f->resumed) { f->resumed=false; dsp_event(f,4); }
}

static inline void dsp_transfer(dsp_t *f,unsigned ep,unsigned bank,unsigned length)
{
    unsigned n=ep&15,in=ep>>7;
    dsp_end_t *e=&f->end[n][in];
    if (!e->open) { dsp_kill(f,"transfer on a closed endpoint"); return; }
    if (e->available) { dsp_kill(f,"endpoint armed twice"); return; }
    // A second buffer would follow by itself. The player never relies on it.
    if (length>e->size) { dsp_kill(f,"transfer longer than a packet"); return; }
    uint8_t *data=&f->buffer[n*2+in][bank*512];
    e->active=e->available=true;
    e->halted=false;
    e->length=(uint16_t)length;
    e->pid=e->next_pid;
    e->next_pid^=1;
    e->user=data;
    if (in) memcpy(e->packet,data,length);
    if (e->type==DSP_INTERRUPT) f->armed_keys++;
}

static inline void dsp_open(dsp_t *f,unsigned ep,unsigned type,unsigned size)
{
    dsp_end_t *e=&f->end[ep&15][ep>>7];
    bool finished=e->finished;
    memset(e,0,sizeof(*e));
    e->finished=finished;
    e->open=true;
    e->type=(uint8_t)type;
    e->size=(uint16_t)size;
    if (!(ep&15)) return;
    f->memory+=(size+63)/64*64*(type==DSP_BULK?2:1);
    if (f->memory>f->most_memory) f->most_memory=f->memory;
    if (f->memory>DSP_MEMORY) dsp_kill(f,"out of packet memory");
}

// E8: a command with an endpoint and an argument.
static inline void dsp_command(dsp_t *f,unsigned sub,unsigned ep,unsigned low,uint32_t arg)
{
    if (f->dead) return;
    if (!f->ready && sub!=1 && sub!=14) { dsp_kill(f,"USB register without a clock"); return; }
    if (sub!=12 && (ep&0x7f)>15) { dsp_kill(f,"no such endpoint"); return; }
    dsp_end_t *e=&f->end[ep&15][ep>>7];
    switch (sub)
    {
        case 1:
            if (++f->inits>DSP_HANDLERS) { dsp_kill(f,"no interrupt handler slot left"); return; }
            memset(f->end,0,sizeof(f->end));
            f->memory=DSP_FIRST;
            f->reset=f->idle=f->resumed=f->asked=f->frames=f->frame_int=f->frame_seen=f->waking=false;
            f->address=0;
            f->ready=f->pull=true;
            dsp_open(f,0,DSP_CONTROL,64);
            dsp_open(f,0x80,DSP_CONTROL,64);
            break;
        case 2: dsp_transfer(f,0x80,0,0); break;
        case 3: f->frame_int=f->waking=true; break;
        case 4: f->pull=true; break;
        case 5: f->pull=f->waking=false; break;
        case 6: f->frames=f->frame_int=true; break;
        case 7: f->frames=f->frame_int=false; break;
        case 8: dsp_close_all(f); f->closes++; break;
        case 9:
            if (!e->open) { dsp_kill(f,"stall on a closed endpoint"); return; }
            e->available=false;
            e->halted=true;
            break;
        case 10:
            if (!e->open) { dsp_kill(f,"stall on a closed endpoint"); return; }
            if (ep&15) { e->halted=false; e->next_pid=0; }
            break;
        case 11:
        {
            if (!e->open) { dsp_kill(f,"closed twice"); return; }
            bool finished=e->finished,any=false;
            memset(e,0,sizeof(*e));
            e->finished=finished;
            for (int n=1;n<16;n++) any=any || f->end[n][0].open || f->end[n][1].open;
            if (!any) f->memory=DSP_FIRST;
            break;
        }
        case 12: f->address=ep; break;
        case 13: dsp_open(f,ep,low&3,arg&0x7ff); break;
        case 14: f->head=f->tail=0; break;
        case 15: dsp_kill(f,"interrupt handler removed inside an interrupt"); return;
        case 16: dsp_transfer(f,ep,low&1,arg>512?512:arg); break;
        case 17: f->irq=true; break;
        case 18: f->irq=false; break;
        default: break;
    }
    dsp_service(f);
}

// E9: 512 bytes into a bank, and with `start` a transfer from it. Without a
// length there is no payload.
static inline void dsp_write(dsp_t *f,unsigned bank,unsigned ep,unsigned start,uint32_t length,const void *block)
{
    if (f->dead) return;
    if ((ep&0x7f)>15 || bank>1) { dsp_kill(f,"no such buffer"); return; }
    if (length || !start) memcpy(&f->buffer[(ep&15)*2+(ep>>7)][bank*512],block,512);
    if (!start) return;
    if (!f->ready) { dsp_kill(f,"transfer without a clock"); return; }
    dsp_transfer(f,ep,bank,length>512?512:length);
    dsp_service(f);
}

static inline void dsp_read(dsp_t *f,unsigned ep,unsigned bank,void *block)
{
    if (f->dead) memset(block,0xff,512);
    else memcpy(block,&f->buffer[(ep&15)*2+(ep>>7)][(bank&1)*512],512);
}

static inline uint32_t dsp_dequeue(dsp_t *f)
{
    if (f->dead) return 0xffffffffu;
    // The published driver leaves the top bit off an empty answer. The line
    // is already low then, and the player takes both forms.
    if (f->head==f->tail) return 0;
    uint32_t word=f->queue[f->head];
    f->head=(f->head+1)%DSP_QUEUE;
    return f->head==f->tail?word|0x80000000u:word;
}

// ---------------------------------------------------------------- the bus

static inline bool dsp_attached(const dsp_t *f) { return !f->dead && f->ready && f->pull; }

static inline void dsp_bus_reset(dsp_t *f)
{
    if (!dsp_attached(f)) return;
    f->reset=true;
    f->waking=false;
    dsp_service(f);
}
static inline void dsp_bus_idle(dsp_t *f)
{
    if (f->dead || !f->ready) return;
    f->idle=true;
    dsp_service(f);
}
static inline void dsp_bus_resume(dsp_t *f)
{
    if (!dsp_attached(f)) return;
    f->resumed=true;
    dsp_service(f);
}
static inline void dsp_bus_frame(dsp_t *f)
{
    if (!dsp_attached(f)) return;
    f->frame++;
    f->frame_seen=true;
    dsp_service(f);
}

static inline bool dsp_bus_setup(dsp_t *f,const uint8_t *setup)
{
    if (!dsp_attached(f)) return false;
    memcpy(f->setup,setup,8);
    f->end[0][0].halted=f->end[0][1].halted=false;
    f->asked=true;
    dsp_service(f);
    return true;
}

// Both return the bytes that crossed the bus, or why none did.
static inline int dsp_bus_in(dsp_t *f,unsigned number,uint8_t *data,unsigned *pid)
{
    dsp_end_t *e=&f->end[number][1];
    if (!dsp_attached(f) || !e->open) return DSP_GONE;
    if (e->halted) return DSP_STALL;
    if (!e->available) return DSP_NAK;
    memcpy(data,e->packet,e->length);
    *pid=e->pid;
    int n=e->length;
    e->available=false;
    e->finished=true;
    dsp_service(f);
    return n;
}
static inline int dsp_bus_out(dsp_t *f,unsigned number,const void *data,unsigned length,unsigned pid)
{
    dsp_end_t *e=&f->end[number][0];
    if (!dsp_attached(f) || !e->open) return DSP_GONE;
    if (e->halted) return DSP_STALL;
    if (!e->available) return DSP_NAK;
    // Confirmed but thrown away: the sender believes it arrived.
    if (e->type!=DSP_ISO && pid!=e->pid) { f->wrong_toggle++; return (int)length; }
    if (length>e->length) return DSP_GONE;
    memcpy(e->user,data,length);
    e->length=(uint16_t)length;
    e->available=false;
    e->finished=true;
    dsp_service(f);
    return (int)length;
}

// ---------------------------------------------------------------- the host

enum { DSH_IDLE, DSH_SETUP, DSH_IN, DSH_OUT, DSH_STATUS };
enum { DSH_OK, DSH_BUSY, DSH_REFUSED, DSH_LATE };

typedef struct {
    dsp_t *card;
    // One control request at a time, a transaction per step.
    uint8_t request[8], data[1024], stage, toggle, result;
    unsigned length, done, tries, patience;
    unsigned requests, longest;
    // What the host believes about the device.
    uint8_t address, configuration, alt;
    bool polls, asleep, wakes;
    uint8_t key_toggle, keys;
    unsigned key_wait;
    unsigned reports, repeats, dropped, held, longest_hold, strange;
    unsigned presses[8], releases;
    // The device with messages: its reports carry a number, and report 3 is
    // one for the application on the PC.
    bool numbered;
    unsigned letters;
    uint8_t letter[64][16];
    // Sound: a packet a millisecond at alt 1.
    unsigned frames, sent, missed;
} dsh_t;

static inline void dsh_init(dsh_t *h,dsp_t *card)
{
    memset(h,0,sizeof(*h));
    h->card=card;
    h->patience=5000;
}

static inline void dsh_forget(dsh_t *h)
{
    h->stage=DSH_IDLE;
    h->address=h->configuration=h->alt=0;
    h->polls=h->asleep=h->wakes=false;
    h->key_toggle=0;
    h->keys=0;              // a device that is gone holds no key
    h->held=0;
}

static inline void dsh_reset(dsh_t *h)
{
    if (h->stage) { h->stage=DSH_IDLE; h->result=DSH_LATE; }
    dsh_forget(h);
    dsp_bus_reset(h->card);
}

static inline void dsh_ask(dsh_t *h,unsigned type,unsigned code,unsigned value,unsigned index,
                           unsigned length,const void *data)
{
    const uint8_t s[8]={(uint8_t)type,(uint8_t)code,(uint8_t)value,(uint8_t)(value>>8),
                        (uint8_t)index,(uint8_t)(index>>8),(uint8_t)length,(uint8_t)(length>>8)};
    memcpy(h->request,s,8);
    memset(h->data,0,sizeof(h->data));
    if (data) memcpy(h->data,data,length);
    h->length=length;
    h->done=h->tries=0;
    h->toggle=1;
    h->stage=DSH_SETUP;
    h->result=DSH_BUSY;
}

static inline void dsh_answer(dsh_t *h,unsigned result)
{
    h->stage=DSH_IDLE;
    h->result=(uint8_t)result;
    h->requests++;
    if (h->tries>h->longest) h->longest=h->tries;
    if (result!=DSH_OK) return;
    const uint8_t *s=h->request;
    if (s[0]==0 && s[1]==5) h->address=s[2];
    if (s[0]==0 && s[1]==9)
    {
        h->configuration=s[2];
        h->alt=0;
        h->key_toggle=0;
        h->polls=s[2]!=0 && h->polls;
    }
    if (s[0]==1 && s[1]==11 && s[4]==1) h->alt=s[2];
    if (s[0]==1 && s[1]==11 && s[4]==2) h->key_toggle=0;
    if (s[0]==2 && s[1]==1 && s[4]==0x82) h->key_toggle=0;
    if (s[0]==0 && (s[1]==1 || s[1]==3) && s[2]==1) h->wakes=s[1]==3;
}

// At most one transaction on the control pipe.
static inline void dsh_step(dsh_t *h)
{
    dsp_t *f=h->card;
    if (!h->stage) return;
    if (++h->tries>h->patience*8) { dsh_answer(h,DSH_LATE); return; }
    uint8_t packet[512]={0};
    unsigned pid=0;
    bool in=h->request[0]&0x80;
    if (h->stage==DSH_SETUP)
    {
        if (!dsp_bus_setup(f,h->request)) { dsh_answer(h,DSH_LATE); return; }
        h->stage=!h->length?DSH_STATUS:in?DSH_IN:DSH_OUT;
        return;
    }
    int n;
    if (h->stage==DSH_IN)
    {
        n=dsp_bus_in(f,0,packet,&pid);
        if (n==DSP_NAK) return;
        if (n<0) { dsh_answer(h,n==DSP_STALL?DSH_REFUSED:DSH_LATE); return; }
        if (pid!=h->toggle) { h->dropped++; return; }
        h->toggle^=1;
        if (h->done+(unsigned)n>h->length) { h->strange++; dsh_answer(h,DSH_LATE); return; }
        memcpy(h->data+h->done,packet,(unsigned)n);
        h->done+=(unsigned)n;
        if (n<64 || h->done==h->length) h->stage=DSH_STATUS;
        return;
    }
    if (h->stage==DSH_OUT)
    {
        unsigned left=h->length-h->done,size=left<64?left:64;
        n=dsp_bus_out(f,0,h->data+h->done,size,h->toggle);
        if (n==DSP_NAK) return;
        if (n<0) { dsh_answer(h,n==DSP_STALL?DSH_REFUSED:DSH_LATE); return; }
        h->toggle^=1;
        h->done+=size;
        if (h->done==h->length) h->stage=DSH_STATUS;
        return;
    }
    // The status stage goes the other way and is always DATA1.
    if (in && h->length) n=dsp_bus_out(f,0,packet,0,1);
    else
    {
        n=dsp_bus_in(f,0,packet,&pid);
        if (n>0) h->strange++;
        if (n>=0 && pid!=1) { h->dropped++; return; }
    }
    if (n==DSP_NAK) return;
    dsh_answer(h,n>=0?DSH_OK:n==DSP_STALL?DSH_REFUSED:DSH_LATE);
}

// The interrupt pipe of the remote. Returns true for a new report.
static inline bool dsh_poll(dsh_t *h)
{
    uint8_t packet[512]={0};
    unsigned pid=0;
    if (!h->polls || !h->configuration || h->asleep) return false;
    int n=dsp_bus_in(h->card,2,packet,&pid);
    if (n<0) return false;
    // The sender believes this report arrived. It never did.
    if (pid!=h->key_toggle) { h->dropped++; return false; }
    h->key_toggle^=1;
    if (h->numbered)
    {
        if (n==16 && packet[0]==3) { memcpy(h->letter[h->letters++%64],packet,16); return false; }
        if (n!=2 || packet[0]!=1) { h->strange++; return false; }
        packet[0]=packet[1];
        n=1;
    }
    if (n!=1 || packet[0]&0xc0) { h->strange++; return false; }
    h->reports++;
    if (packet[0]==h->keys) { h->repeats++; return false; }
    for (int i=0;i<8;i++) if (packet[0]&~h->keys&1u<<i) h->presses[i]++;
    if (!packet[0]) h->releases++;
    h->keys=packet[0];
    h->held=0;
    return true;
}

// Start of a millisecond: the frame number, then the sound.
static inline void dsh_frame(dsh_t *h,const void *sound)
{
    if (h->asleep) return;
    h->frames++;
    dsp_bus_frame(h->card);
    if (h->configuration && h->alt)
    {
        int n=sound?dsp_bus_out(h->card,1,sound,192,0):0;
        if (n==192) h->sent++;
        else h->missed++;
    }
}

// Once a millisecond as well, at any place in it: every 8 ms the remote.
static inline bool dsh_remote(dsh_t *h)
{
    if (h->keys && ++h->held>h->longest_hold) h->longest_hold=h->held;
    if (++h->key_wait<8) return false;
    h->key_wait=0;
    return dsh_poll(h);
}

static inline void dsh_sleep(dsh_t *h)
{
    h->asleep=true;
    dsp_bus_idle(h->card);
}

static inline void dsh_wake(dsh_t *h)
{
    h->asleep=false;
    dsp_bus_resume(h->card);
}
#endif
