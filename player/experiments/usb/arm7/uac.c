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
#define EP0_PACKET 64u
enum { IDLE, DATA_IN, STATUS_IN, STATUS_OUT, ASSIGN };
enum {
    INIT=1, BEGIN_ADDRESS=2, CONNECT=4, DISCONNECT=5, CLOSE_ALL=8, STALL=9,
    FINISH_ADDRESS=12, OPEN=13, CLEAR_EVENTS=14, XFER=16,
    ENABLE_IRQ=17, DISABLE_IRQ=18
    // 15 is DEINIT. Never send it: the firmware removes its interrupt handler
    // from inside another interrupt, which the Pico SDK answers with a panic.
    // The cartridge, its SD card included, is gone until it loses power.
};
static usb_block_t audio[2], ctrl;

// What is known about the cartridge, for as long as the player runs.
static uint32_t card;           // its ID
static uint32_t inits;          // the count noted when this run sent INIT
static bool attached;           // the last detach was not confirmed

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

// A cartridge that stopped leaves the bus floating: usually all ones, and
// never the same card ID again. Reads that collide with its interrupts may
// fail once, so ask a few times.
static bool alive(void)
{
    uint32_t id;
    for (int n=0;n<4;n++)
        if (pico_identify(&id) && id==card) return true;
    return false;
}

static bool identify(void)
{
    uint32_t id;
    if (!pico_identify(&id) || !id || id==0xffffffffu) return false;
    card=id;
    for (int n=0;n<3;n++)
        if (!pico_identify(&id) || id!=card) return false;
    return true;
}

// The note survives sessions, programs and console resets, and is gone
// after a power cycle, exactly like the handlers it counts.
static uint32_t *note(void) { return ctrl.words; }
#define NOTE 0x4e55504du

// All zero means no start since the cartridge got power. Anything that is
// neither that nor a note was misread, or left by a program nothing is known
// about: never start on a guess. Two equal readings in a row count.
static bool noted(uint32_t *count)
{
    enum { ODD=UAC_INITS+1 };
    uint32_t last=ODD;
    for (int n=0;n<6;n++)
    {
        if (!pico_read(UAC_NOTE,1,&ctrl)) return false;
        const uint32_t *w=note();
        uint32_t now=!(w[0]|w[1]|w[2]) ? 0:
                     w[0]==NOTE && w[1]==~w[2] && w[2]<=UAC_INITS ? w[2]:ODD;
        if (now==last && now!=ODD) { *count=now; return true; }
        last=now;
    }
    return false;
}

// Writing it and reading it back also proves the data path in both
// directions before the first command that changes anything.
static bool jot(uint32_t count)
{
    uint32_t check;
    memset(&ctrl,0,sizeof(ctrl));
    uint32_t *w=note();
    w[0]=NOTE; w[1]=~count; w[2]=count;
    return pico_write(DATA(1,UAC_NOTE,0),sizeof(ctrl),&ctrl) && pico_finish() &&
           noted(&check) && check==count;
}

// A bus reset voids the address, configuration and every transfer, also a
// SETUP that was still waiting. Session facts stay.
static void reset(uac_t *d)
{
    *d=(uac_t){.speaker=d->speaker,.inited=d->inited,.host=d->host,
               .replugs=d->replugs,.detached=d->detached,.beat=d->beat};
    pico_resync();
}

bool uac_start(uac_t *d,bool speaker)
{
    *d=(uac_t){.speaker=speaker};
    pico_resync();
    uint32_t count;
    if (!identify() || !noted(&count)) return false;
    if (inits && inits==count)
    {
        // Same power-on: the controller is still set up, only off the bus.
        // Events from before are flushed once its interrupt had a chance to
        // report them.
        d->inited=attached=true;
        return cmd(ENABLE_IRQ,0) && cmd(CLEAR_EVENTS,0) && cmd(CONNECT,0) && alive();
    }
    if (count>=UAC_INITS) { d->spent=true; return false; }
    inits=0;
    if (!jot(count+1) || !cmd(CLEAR_EVENTS,0)) return false;
    // INIT turns the D+ pull-up on at once. From this command on, every way
    // out has to detach again, including a timeout of INIT itself.
    d->inited=attached=true;
    if (!cmd(INIT,0) || !alive()) return false;
    // Only now: a later session of this run may do without an INIT.
    inits=count+1;
    return cmd(ENABLE_IRQ,0);
}

// An attached device that no longer answers endpoint 0 is what a host shows
// as a failed descriptor request. Pull-up off first, and keep going after a
// failed step. The controller interrupt stays on until the last packet is
// accounted for: a completion that is left over for an endpoint closed in
// the meantime stops the firmware as soon as the interrupt returns.
static bool detach(void)
{
    for (int n=0;n<2 && attached;n++)
    {
        bool clean=cmd(DISCONNECT,0);
        clean=cmd(CLOSE_ALL,0) && clean;
        clean=cmd(DISABLE_IRQ,0) && clean;
        clean=cmd(CLEAR_EVENTS,0) && clean;
        attached=!(alive() && clean);
    }
    return !attached;
}

// USB register commands are only sent after an INIT.
bool uac_stop(uac_t *d)
{
    bool clean=!d->inited || detach();
    *d=(uac_t){.speaker=d->speaker};
    pico_resync();
    return clean;
}

bool uac_probe(void)
{
    if (!card) return identify();
    return alive() && (!attached || detach());
}

// Windows disables a port after three failed descriptor requests and waits
// for the device to leave. A cable that stays in never produces that edge,
// so make it here: pull-up off, a pause the hub can debounce, pull-up on.
// An addressed, awake device is only waiting for its driver and is left alone.
bool uac_watch(uac_t *d)
{
    if (!d->inited) return true;
    // Without packets a cartridge that stopped looks like a quiet bus.
    if (++d->beat>=UAC_BEAT)
    {
        d->beat=0;
        if (!alive()) return false;
    }
    if (d->cfg) return true;
    if (d->detached)
    {
        if (--d->detached) return true;
        reset(d);
        d->host=0;
        return cmd(CLEAR_EVENTS,0) && cmd(CONNECT,0);
    }
    if (d->quiet<0xffff) d->quiet++;
    if (!d->host || d->quiet<UAC_STUCK || d->replugs>=UAC_REPLUGS ||
        (d->address && d->control!=ASSIGN && !d->suspended)) return true;
    unsigned attempt=++d->replugs;
    bool ok=cmd(DISCONNECT,0);
    reset(d);
    d->detached=(uint16_t)(UAC_DETACH<<(attempt-1));
    return ok;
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

// Endpoint 0 takes one packet per transfer. The firmware puts the rest of a
// longer one into a second buffer the controller never looks at, and reports
// 64 bytes as the whole transfer.
static unsigned packet(const uac_t *d)
{
    return d->control_bytes<EP0_PACKET?d->control_bytes:EP0_PACKET;
}

static bool reply(uac_t *d)
{
    return pico_write(DATA(0,EP0_IN,1),packet(d),&ctrl) && pico_finish();
}

static bool respond(uac_t *d,unsigned size,unsigned limit)
{
    if (!limit) return reject(d);
    d->control_bytes=size<limit?size:limit;
    d->control=DATA_IN;
    if (size>d->control_bytes) memset(ctrl.bytes+d->control_bytes,0,size-d->control_bytes);
    // None of these descriptors ends on a 64-byte boundary, so the last
    // packet is short or completes what the host asked for.
    return reply(d);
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
        if (value) d->replugs=0;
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
        if (!pico_read(OUT,bank,&audio[0])) return false;
        pico_receive(audio[0].pcm);
        return true;
    }
    if (ep==EP0_IN && d->control==DATA_IN)
    {
        if (size!=packet(d)) return reject(d);
        d->control_bytes-=(uint16_t)size;
        if (d->control_bytes)
        {
            memmove(ctrl.bytes,ctrl.bytes+size,d->control_bytes);
            memset(ctrl.bytes+d->control_bytes,0,size);
            return reply(d);
        }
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

bool uac_urgent(const uac_t *d)
{
    return !d->buffered && !d->deferred && !d->done && !d->iso && !d->detached &&
           ((d->pending && d->alt && !d->suspended) || d->control==ASSIGN);
}

// Optional bounded IRQ fast path. Only a full ISO packet can rotate the
// endpoint banks, and only the empty status packet of SET_ADDRESS commits
// the new address: the host may use it 2 ms later, while the main loop can
// be held up far longer by an internal SD transfer. Everything else,
// including the second word of a SETUP, is left to the main loop, and so is
// a completion with newer events behind it (see uac_event).
bool uac_rearm(uac_t *d,bool *more)
{
    *more=true;
    if (!uac_urgent(d)) return true;
    if (!pico_dequeue(&d->early)) return false;
    unsigned ep=d->speaker?OUT:ISO;
    if (d->pending && d->alt && !d->suspended && d->early==(LAST|0x30000000u|(USB_PACKET<<8)|ep))
    {
        *more=false;
        return complete(d,ep,USB_PACKET);
    }
    if (d->control==ASSIGN && d->early==(LAST|0x30000000u|EP0_IN))
    {
        *more=false;
        return complete(d,EP0_IN,0);
    }
    d->buffered=true;
    return true;
}

static bool answer(uac_t *d)
{
    uint32_t first=d->held[0],second=d->held[1];
    d->deferred=false;
    d->quiet=0;
    unsigned type=((first>>22)&0x80)|((second>>24)&127);
    return setup(d,type,(second>>16)&255,second&65535,first&65535,(first>>16)&8191);
}

// Everything the firmware can put in its queue, without the LAST bit. The
// other values are a read that did not reach it. The length of a transfer
// is not judged here.
static bool known(uint32_t word)
{
    unsigned kind=word>>28;
    if (kind==3) return !(word&0x0fe00000u) && ((word&127)<=1);
    return kind==2 ? !(word&0x0ffff800u):word<=4;
}

static bool finished(uac_t *d,uint32_t word)
{
    return complete(d,word&255,(word>>8)&8191);
}

// The queue is in bus order. A SETUP with newer events behind it may already
// be history: the host reset the port or abandoned the transfer and sent
// another request, and the cartridge dropped every endpoint 0 transfer at
// that moment. Answering it anyway would arm stale data for the next
// transfer, so read on first. The same goes for the next step after a
// finished transfer. After a bus reset it would even address an endpoint
// that no longer exists, which stops the firmware. Usually nothing follows
// and the answer goes out at once.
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
    bool sane=first&(1u<<30) ? *more:known(first);
    if (sane && first&(1u<<30))
    {
        if (!pico_dequeue(&second)) return false;
        *more=!(second&LAST);
        sane=second!=0xffffffffu;
        if (sane)
        {
            d->held[0]=first;
            d->held[1]=second&~LAST;
            d->deferred=true;
            d->waited=0;
            d->control=IDLE;
            d->done=0;
        }
    }
    else if (sane && (first>>28)==3)
    {
        // Endpoint 0 completions ahead of a waiting SETUP belong to the
        // transfer it replaced.
        if (first&127) d->iso=first;
        else if (!d->deferred) d->done=first;
    }
    else if (first==1 || first==2)
    {
        reset(d);
        if (d->host<255) d->host++;
    }
    else if (first==3) { d->suspended=true; pico_resync(); }
    else if (first==4) d->suspended=false;
    else if (!first) *more=false;
    if (!sane)
    {
        // One lost word costs at most one request, which the host repeats.
        *more=false;
        if (!alive()) return false;
    }
    if (*more && !(d->deferred && ++d->waited>=8)) return true;
    uint32_t done=d->done,iso=d->iso;
    d->done=0;
    if (done && !finished(d,done)) return false;
    if (d->deferred && !answer(d)) return false;
    if (*more) return true;
    d->iso=0;
    if (iso && !finished(d,iso)) return false;
    // A stream that ran dry during a suspend goes on, unless the resume was
    // only the beginning of a bus reset.
    return !d->cfg || !d->alt || d->pending || d->suspended || (d->speaker?arm_out(d):send_next(d));
}
