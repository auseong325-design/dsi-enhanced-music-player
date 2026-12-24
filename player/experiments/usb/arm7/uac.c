// USB Audio Class 1.0. A session exposes just one direction. DSpico command layout
// and two-word event format follow the LNH team's USB examples (see NOTICE).
// Endpoint 0 handles standard requests. 0x81 mirrors the SPU, or 0x01
// feeds the dedicated speaker. No microphone or storage endpoints. The linked
// speaker is a third device: the same audio, a Feature Unit for the volume of
// the host, and a HID remote control on 0x82. The fourth adds a collection of
// its own to that remote, for the messages of the PC application (mail.h).
#include "uac.h"
#include <string.h>

#define ISO 0x81u
#define OUT 0x01u
#define KEYS 0x82u
#define EP0_IN 0x80u
#define CMD(sub,ep,arg) (0xe8000000u | ((uint32_t)(sub)<<16) | ((uint32_t)(ep)<<8) | (arg))
#define DATA(bank,ep,start) (0xe9000000u | ((uint32_t)(bank)<<16) | ((uint32_t)(ep)<<8) | (start))
#define LAST 0x80000000u
#define EP0_PACKET 64u
enum { IDLE, DATA_IN, STATUS_IN, STATUS_OUT, ASSIGN, DATA_OUT };
enum {
    INIT=1, BEGIN_ADDRESS=2, WAKE=3, CONNECT=4, DISCONNECT=5, FRAMES_ON=6, FRAMES_OFF=7,
    CLOSE_ALL=8, STALL=9,
    CLEAR_STALL=10, FINISH_ADDRESS=12, OPEN=13, CLEAR_EVENTS=14, XFER=16,
    ENABLE_IRQ=17, DISABLE_IRQ=18
    // 11 closes one endpoint. Never send it: the firmware takes the packet
    // memory back only once every endpoint is closed. With the remote open,
    // each new OPEN of the audio endpoint would take more, and after about
    // twenty rounds of pause and play the cartridge stops.
    // 15 is DEINIT. Never send it: the firmware removes its interrupt handler
    // from inside another interrupt, which the Pico SDK answers with a panic.
    // The cartridge, its SD card included, is gone until it loses power.
};
// In the memory only the DSi has: there is no session without it.
static usb_block_t audio[2] __attribute__((section(".twl_bss.usb"))), ctrl __attribute__((section(".twl_bss.usb")));
#ifdef UAC_TEST_DATA
bool uac_test_data(const uint8_t *bytes,unsigned size);
#endif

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

// The linked speaker. The remote is an ordinary consumer control, so it
// works on hosts that know nothing about this player.
static const uint8_t report[] = {
    0x05,0x0c, 0x09,0x01, 0xa1,0x01,          // consumer control
    0x15,0, 0x25,1,
    0x09,0xb5, 0x09,0xb6, 0x09,0xcd,          // next, previous, play or pause
    0x09,0xe9, 0x09,0xea, 0x09,0xe2,          // louder, softer, mute
    0x75,1, 0x95,6, 0x81,2,
    0x95,2, 0x81,3,                           // two spare bits
    0xc0
};
_Static_assert(USB_KEY_NEXT==1 && USB_KEY_PREV==2 && USB_KEY_PLAY==4 && USB_KEY_LOUDER==8 &&
               USB_KEY_SOFTER==16 && USB_KEY_MUTE==32, "report order");

enum { UNIT=3, CONTROLS=2, KEY_PACKET=8, HID=9+9+40+9+9+7+11+9+7+9 };
static const uint8_t linked[] = {
    9,2,135,0, 3,1,0,0xa0,50,                 // may wake the host
    9,4,0,0,0, 1,1,0,0,
    9,0x24,1,0,1, 40,0,1,1,
    12,0x24,2,1, 1,1,0, 2,3,0,0,0,            // USB streaming, stereo
    10,0x24,6,UNIT,1, 1,3,0,0,0,              // mute and volume of both sides
    9,0x24,3,2, 1,3,0,UNIT,0,                 // the speaker behind it
    9,4,1,0,0, 1,2,0,0,
    9,4,1,1,1, 1,2,0,0,
    7,0x24,1,1,1, 1,0,
    11,0x24,2,1,2,2,16,1,0x80,0xbb,0,
    9,5,OUT,0x0d,USB_PACKET,0,1,0,0,
    7,0x25,1,0,0,0,0,
    9,4,CONTROLS,0,1, 3,0,0,0,                // the remote
    9,0x21,0x11,1,0,1,0x22,sizeof(report),0,
    7,5,KEYS,3,KEY_PACKET,0,8                 // asked every 8 ms
};
_Static_assert(sizeof(linked)==135 && HID+9+7==sizeof(linked), "linked descriptor length");

// With the messages of the application: the same remote as report 1, 63 bytes
// from the PC by SET_REPORT as report 2, 15 bytes to the PC as report 3.
static const uint8_t reports[] = {
    0x05,0x0c, 0x09,0x01, 0xa1,0x01, 0x85,1,
    0x15,0, 0x25,1,
    0x09,0xb5, 0x09,0xb6, 0x09,0xcd,
    0x09,0xe9, 0x09,0xea, 0x09,0xe2,
    0x75,1, 0x95,6, 0x81,2,
    0x95,2, 0x81,3,
    0xc0,
    0x06,0x44,0xff, 0x09,0x01, 0xa1,0x01, 0x85,2,
    0x15,0, 0x26,0xff,0, 0x75,8,
    0x95,MAIL_IN, 0x09,2, 0x91,2,
    0x85,3, 0x95,MAIL_OUT, 0x09,3, 0x81,2,
    0xc0
};
_Static_assert(sizeof(reports)==66 && sizeof(reports)%EP0_PACKET, "ends with a short packet");
enum { REPORT_KEYS=1, REPORT_IN, REPORT_OUT, LETTER=1+MAIL_OUT };

static void linked_configuration(uint8_t *p,bool app)
{
    memcpy(p,linked,sizeof(linked));
    if (!app) return;
    p[HID+7]=sizeof(reports);
    p[HID+9+4]=LETTER;
}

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
    // The volume stays as well: a host that reads it back after a reset
    // finds what it had set. A key that was down is still to be released.
    *d=(uac_t){.speaker=d->speaker,.inited=d->inited,.host=d->host,
               .replugs=d->replugs,.detached=d->detached,.beat=d->beat,
               .link=d->link,.app=d->app,.blank=d->blank,.down=d->down,.waking=d->waking,.volume=d->volume,.mute=d->mute,
               .levels=d->levels,.mutes=d->mutes,.life=d->life};
    pico_resync();
}

bool uac_start(uac_t *d,unsigned kind)
{
    *d=(uac_t){.speaker=kind!=UAC_SEND,.link=kind>=UAC_LINK,.app=kind==UAC_APP,.volume=USB_DB_START};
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
    if (d->waking) cmd(FRAMES_OFF,0);
    bool clean=!d->inited || detach();
    *d=(uac_t){.speaker=d->speaker,.link=d->link,.app=d->app};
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
    if (d->called) d->called--;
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
        // Windows keeps what it once read for a product ID: one per device.
        if (d->speaker) ctrl.bytes[10]=d->app?0x1d:d->link?0x1c:0x1b;
        return respond(d,sizeof(descriptor),len);
    }
    if (value==0x0200 && index==0 && d->link)
    {
        linked_configuration(ctrl.bytes,d->app);
        return respond(d,sizeof(linked),len);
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

// ---- the linked speaker ----

// Requests that carry data from the host. The size is agreed on before the
// first packet is taken, and never exceeds the buffer it is collected in.
static unsigned accepts(const uac_t *d,unsigned type,unsigned request,unsigned value,unsigned index)
{
    if (!d->link || !d->cfg) return 0;
#ifdef UAC_TEST_DATA
    if (type==0x41 && request==0x7f && !index) return value;    // see test_usb_link.c
#endif
    if (d->app && type==0x21 && request==9 && value==(0x0200|REPORT_IN) && index==CONTROLS)
        return 1+MAIL_IN;                               // SET_REPORT, always whole: one packet
    if (type==0x21 && request==1 && index==UNIT<<8)     // SET_CUR
        return value==0x0100 ? 1 : value==0x0200 ? 2 : 0;
    return 0;
}

// One packet at a time, like the replies.
static bool listen(uac_t *d)
{
    unsigned left=d->expected-d->received;
    d->control=DATA_OUT;
    return pico_control(CMD(XFER,0,0),left<EP0_PACKET?left:EP0_PACKET);
}

// All of it has arrived in ctrl. The request is still in held[].
static bool written(uac_t *d)
{
#ifdef UAC_TEST_DATA
    if ((d->held[1]>>16&255)==0x7f)
        return uac_test_data(ctrl.bytes,d->received) ? ack(d) : reject(d);
#endif
    if ((d->held[1]>>16&255)==9)
    {
        // The report repeats its number in front of the data.
        if (ctrl.bytes[0]!=REPORT_IN) return reject(d);
        pico_mail(ctrl.bytes+1);
        return ack(d);
    }
    if ((d->held[1]&65535)==0x0100)
    {
        d->mute=ctrl.bytes[0]!=0;
        d->mute_set=true;
        d->mutes++;
        return ack(d);
    }
    // 0x8000 is silence, not a very low value.
    int v=(int16_t)(ctrl.bytes[0]|ctrl.bytes[1]<<8);
    d->volume=(int16_t)(v<USB_DB_MIN?USB_DB_MIN:v>USB_DB_MAX?USB_DB_MAX:v);
    d->volume_set=true;
    d->levels++;
    return ack(d);
}

static bool take(uac_t *d,unsigned size)
{
    unsigned left=d->expected-d->received;
    if (size!=(left<EP0_PACKET?left:EP0_PACKET)) return reject(d);
    // A block always arrives whole: not next to what is already collected.
    if (!pico_read(0,0,&audio[1])) return false;
    memcpy(ctrl.bytes+d->received,audio[1].bytes,size);
    d->received+=(uint16_t)size;
    return d->received<d->expected ? listen(d) : written(d);
}

static bool answer_word(uac_t *d,int value,unsigned size,unsigned length)
{
    ctrl.bytes[0]=(uint8_t)value;
    ctrl.bytes[1]=(uint8_t)(value>>8);
    return respond(d,size,length);
}

// The host starts its data toggle over, so ours has to as well. A stalled
// endpoint has no transfer armed, and clearing the stall resets the toggle.
// A press that was still waiting is given up: only its release is owed.
static bool rewind(uac_t *d)
{
    d->sent=d->halted=false;
    return cmd(STALL,KEYS) && cmd(CLEAR_STALL,KEYS);
}

static bool link_setup(uac_t *d,unsigned type,unsigned request,unsigned value,unsigned index,
                       unsigned length,bool *mine)
{
    *mine=true;
    if (type==0x80 && !request && !value && !index && length==2)
        return answer_word(d,d->wakeable?2:0,2,length);         // GET_STATUS
    if (!type && (request==1 || request==3) && value==1 && !index && !length)
    {
        d->wakeable=request==3;
        return ack(d);
    }
    if (d->cfg)
    {
        if (type==0x81 && request==6 && index==CONTROLS && value==0x2200)
        {
            unsigned size=d->app?sizeof(reports):sizeof(report);
            memcpy(ctrl.bytes,d->app?reports:report,size);
            return respond(d,size,length);
        }
        if (type==0x81 && request==6 && index==CONTROLS && value==0x2100)
        {
            linked_configuration(ctrl.bytes,d->app);
            memmove(ctrl.bytes,ctrl.bytes+HID,9);
            return respond(d,9,length);
        }
        if (type==0x81 && index==CONTROLS && !value && ((!request && length==2) || (request==10 && length==1)))
            return respond(d,length,length);
        if (type==1 && request==11 && index==CONTROLS && !value && !length)
            return rewind(d) && ack(d);
        // Reports only on a change: no idle rate other than "never".
        if (type==0x21 && request==10 && index==CONTROLS && !value && !length) return ack(d);
        if (type==0xa1 && request==2 && index==CONTROLS && !value && length==1) return respond(d,1,length);
        if (type==0xa1 && request==1 && index==CONTROLS && value==0x0100 && length && !d->app)
            return answer_word(d,d->down?d->sending:0,1,length);
        if (type==0xa1 && request==1 && index==CONTROLS && value==(0x0100|REPORT_KEYS) && length && d->app)
            return answer_word(d,REPORT_KEYS|(d->down?d->sending:0)<<8,2,length);
        if (type==0xa1 && request==1 && index==CONTROLS && value==(0x0100|REPORT_OUT) && length && d->app)
        {
            ctrl.bytes[0]=REPORT_OUT;
            memcpy(ctrl.bytes+1,d->said,MAIL_OUT);
            return respond(d,LETTER,length);
        }
        if (type==0x82 && !request && !value && index==KEYS && length==2)
            return answer_word(d,d->halted,2,length);
        if (type==2 && (request==1 || request==3) && !value && index==KEYS && !length)
        {
            if (request==1) return rewind(d) && ack(d);
            d->sent=false;
            d->halted=true;
            return cmd(STALL,KEYS) && ack(d);
        }
        if (type==0xa1 && index==UNIT<<8 && value==0x0100 && request==0x81 && length==1)
            return answer_word(d,d->mute,1,length);
        if (type==0xa1 && index==UNIT<<8 && value==0x0200 && request>=0x81 && request<=0x84 && length==2)
            return answer_word(d,request==0x81?d->volume:request==0x82?USB_DB_MIN:
                                 request==0x83?USB_DB_MAX:USB_DB_STEP,2,length);
    }
    *mine=false;
    return true;
}

// Alt 0 of the linked speaker, the state while the sound of the PC rests.
// Closing everything as the plain one does would close the remote too, and
// opening that again starts its data toggle over, which the host does not
// know about: half of the time it would drop the next report unseen. Closing
// one endpoint leaks packet memory (see 11 above). So nothing is sent at
// all. The endpoint stays open with its one transfer waiting; no host talks
// to it at alt 0, and at alt 1 the same transfer serves the first packet.
static bool alternate(uac_t *d,unsigned value)
{
    d->alt=(uint8_t)value;
    pico_resync();
    if (!value) return ack(d);
    if (!d->opened)
    {
        d->bank=0;
        if (!pico_control(CMD(OPEN,OUT,1),USB_PACKET)) return false;
        d->opened=true;
    }
    return ack(d);      // the next look at the queue arms it, see turn()
}

void uac_press(uac_t *d,unsigned keys)
{
    enum { ROOM=sizeof(d->press) };
    keys&=USB_KEYS;
    if (!keys || !d->remote || d->suspended || d->count>=ROOM) return;
    d->press[(d->first+d->count++)%ROOM]=(uint8_t)keys;
}

// A message to the application, on the endpoint of the remote. False: no room
// at the moment, or nobody there who would read it.
bool uac_say(uac_t *d, const uint8_t *letter)
{
    if (!d->app || !d->remote || d->suspended || d->letter) return false;
    memcpy(d->say,letter,MAIL_OUT);
    d->letter=1;
    return true;
}

bool uac_eager(const uac_t *d)
{
    return d->remote && !d->sent && !d->halted && !d->suspended && (d->down || d->staged || d->count || d->letter);
}

// Copying a report into the cartridge takes far longer than starting it.
// Do that part first, so the start follows right after a look at the queue.
// The second bank keeps the empty report, the first one holds what is next:
// a press, or a message when no press waits.
bool uac_load(uac_t *d)
{
    if (!d->remote || d->staged || d->letter==2 || (!d->count && !d->letter)) return true;
    memset(&audio[1],0,sizeof(audio[1]));
    if (!d->count)
    {
        audio[1].bytes[0]=REPORT_OUT;
        memcpy(audio[1].bytes+1,d->say,MAIL_OUT);
        d->letter=2;
        return pico_write(DATA(0,KEYS,0),sizeof(audio[1]),&audio[1]) && pico_finish();
    }
    if (d->app) audio[1].bytes[0]=REPORT_KEYS;
    if (!d->blank)
    {
        if (!pico_write(DATA(1,KEYS,0),sizeof(audio[1]),&audio[1]) || !pico_finish()) return false;
        d->blank=true;
    }
    d->staged=d->press[d->first];
    d->first=(uint8_t)((d->first+1)%sizeof(d->press));
    d->count--;
    audio[1].bytes[d->app]=d->staged;
    return pico_write(DATA(0,KEYS,0),sizeof(audio[1]),&audio[1]) && pico_finish();
}

// Only ever with an empty event queue and when nothing else was to be done.
static bool key(uac_t *d)
{
    if (!uac_eager(d) || (!d->down && !d->staged && d->letter!=2)) return true;
    // A key that is down goes up first: a message never makes it last longer.
    if (!d->down && !d->staged)
    {
        d->sent=d->telling=true;
        memcpy(d->said,d->say,MAIL_OUT);
        return pico_control(CMD(XFER,KEYS,0),LETTER);
    }
    bool release=d->down;
    d->sending=release?0:d->staged;
    if (!release) d->staged=0;
    d->sent=d->down=true;
    d->telling=false;
    return pico_control(CMD(XFER,KEYS,release?1:0),d->app?2:1);
}

// The host has read a report. Any other size than the one under way is what
// is left of a transfer that a stall took back.
static void read_out(uac_t *d,unsigned size)
{
    if (!d->sent || size!=(d->telling?LETTER:d->app?2u:1u)) return;
    d->sent=false;
    if (d->telling) d->letter=0;
    else if (!d->sending) d->down=false;
}

bool uac_settle(uac_t *d)
{
    d->count=d->staged=0;
    if (!d->sent || !d->telling) d->letter=0;
    return d->remote && d->down && !d->suspended && !d->halted;
}

bool uac_wake(uac_t *d)
{
    if (!d->link || !d->cfg || !d->suspended || !d->wakeable || d->called) return true;
    // One call at a time: a second one could meet a bus that runs again.
    d->called=UAC_CALL;
    d->waking=1;
    return cmd(WAKE,0);
}

// The firmware reports a wake-up from this side as the next start of frame.
// But the controller remembers the last one from before the suspend, so the
// first report may come at once, from a bus that still sleeps. Ask for one
// more: that one is real. Then switch these reports off, 1000 a second.
static bool frame(uac_t *d,bool *more)
{
    *more=true;                 // look again behind each of these commands
    if (d->waking==1) { d->waking=2; return cmd(FRAMES_ON,0); }
    d->suspended=false;
    // Still marked when this fails: the end of the session tries again.
    if (!cmd(FRAMES_OFF,0)) return false;
    d->waking=0;
    return true;
}

static bool setup(uac_t *d,unsigned type,unsigned request,unsigned value,unsigned index,unsigned length)
{
    d->control=IDLE;
    memset(&ctrl,0,sizeof(ctrl));
    if (d->link)
    {
        bool mine;
        if (length && length<=sizeof(ctrl) && length==accepts(d,type,request,value,index))
        {
            d->expected=(uint16_t)length;
            d->received=0;
            return listen(d);
        }
        bool ok=link_setup(d,type,request,value,index,length,&mine);
        if (mine || !ok) return ok;
    }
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
        if ((d->alt || d->opened || d->remote) && !cmd(CLOSE_ALL,0)) return false;
        d->opened=d->remote=d->sent=d->halted=false;
        d->volume_set=d->mute_set=false;
        d->count=d->staged=d->letter=0;
        d->cfg=(uint8_t)value;
        if (value) d->replugs=0;
        d->alt=0;
        d->pending=false;
        pico_resync();
        if (d->link && value)
        {
            if (!pico_control(CMD(OPEN,KEYS,3),d->app?LETTER:KEY_PACKET)) return false;
            d->remote=true;
            d->life++;
        }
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
        if (d->link) return alternate(d,value);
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
    // The last packet before alt 0 may only be reported now: for nobody.
    if (d->link && ep==OUT && d->pending && !d->alt) { d->pending=false; return true; }
    if (!ep && d->control==DATA_OUT) return take(d,size);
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

// Everything the firmware can put in its queue, without the LAST bit. The
// other values are a read that did not reach it. The length of a transfer
// is not judged here.
static bool known(const uac_t *d,uint32_t word)
{
    unsigned kind=word>>28;
    if (kind==3) return !(word&0x0fe00000u) && ((word&127)<=1 || (d->link && (word&255)==KEYS));
    return kind==2 ? !(word&0x0ffff800u):word<=4;
}

// What the card IRQ has taken only concerns endpoint 0 and the remote: whole
// requests and finished transfers, but no reset, sleep or anything unknown.
static bool harmless(const uac_t *d,unsigned except)
{
    for (unsigned i=0;i<d->buffered;i++)
    {
        uint32_t word=d->early[i];
        if (i==except) continue;
        if (word&(1u<<30))
        {
            if (word&LAST || ++i==d->buffered || i==except || d->early[i]==0xffffffffu) return false;
            continue;
        }
        word&=~LAST;
        if (word>>28!=3 || !known(d,word) || (word&127)==OUT) return false;
    }
    return true;
}

bool uac_urgent(const uac_t *d)
{
    if (d->deferred || d->done || d->iso || d->detached) return false;
    bool sound=d->pending && d->alt && !d->suspended;
    if (d->buffered) return d->link && sound && d->buffered<UAC_EARLY && harmless(d,UAC_EARLY);
    return sound || d->control==ASSIGN;
}

// Optional bounded IRQ fast path. Only a full ISO packet can rotate the
// endpoint banks, and only the empty status packet of SET_ADDRESS commits
// the new address: the host may use it 2 ms later, while the main loop can
// be held up far longer by an internal SD transfer. Everything else,
// including the second word of a SETUP, is left to the main loop, and so is
// a completion with newer events behind it (see uac_event).
//
// The linked speaker gets requests all the time, 250 a second with a cover.
// There the rest of the queue is read as well and kept in order, and the
// sound goes on past it, as long as nothing in it touches its endpoint.
bool uac_rearm(uac_t *d,bool *more)
{
    *more=true;
    if (!uac_urgent(d)) return true;
    const uint32_t full=0x30000000u|(USB_PACKET<<8)|(d->speaker?OUT:ISO);
    unsigned sound=UAC_EARLY;
    bool second=false,plain;
    uint32_t word;
    do
    {
        if (!pico_dequeue(&word)) return false;
        if (!d->buffered && d->control==ASSIGN && word==(LAST|0x30000000u|EP0_IN))
        {
            *more=false;
            return complete(d,EP0_IN,0);
        }
        if (!second && sound==UAC_EARLY && (word&~LAST)==full && d->pending && d->alt && !d->suspended)
            sound=d->buffered;
        plain=second || word&(1u<<30) || (word&~LAST)>>28==3;
        second=!second && word&(1u<<30);
        d->early[d->buffered++]=word;
    }
    // Not past a reset: that one empties the list.
    while (d->link && plain && !(word&LAST) && d->buffered<UAC_EARLY);
    if (sound==UAC_EARLY || !(word&LAST) || !harmless(d,sound)) return true;
    d->buffered--;
    for (unsigned i=sound;i<d->buffered;i++) d->early[i]=d->early[i+1];
    *more=d->buffered;
    return complete(d,full&255,USB_PACKET);
}

// The next word of the queue. True in `stale` when the card IRQ took it, maybe long ago.
static bool dequeue(uac_t *d,uint32_t *word,bool *stale)
{
    *stale=d->buffered;
    if (!*stale) return pico_dequeue(word);
    *word=d->early[0];
    d->buffered--;
    for (unsigned i=0;i<d->buffered;i++) d->early[i]=d->early[i+1];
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

static bool finished(uac_t *d,uint32_t word)
{
    return complete(d,word&255,(word>>8)&8191);
}

// The linked speaker takes one step per look at the queue. A transfer on an
// endpoint that a bus reset has just closed stops the firmware, and with more
// endpoints there is more to go wrong: so every step starts right behind a
// look that found nothing newer. The sound goes first, the remote last.
static bool dry(const uac_t *d) { return d->cfg && d->alt && !d->pending && !d->suspended; }

static bool turn(uac_t *d,bool *more)
{
    uint32_t done=d->done,iso=d->iso;
    bool ok;
    // Events that never end must not keep a request waiting for good.
    if (*more) return answer(d);
    if (iso) { d->iso=0; ok=finished(d,iso); }
    else if (done) { d->done=0; ok=finished(d,done); }
    else if (d->deferred) ok=answer(d);
    else if (dry(d)) ok=arm_out(d);
    else return key(d);
    *more=d->done || d->deferred || dry(d);
    return ok;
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
    bool stale;
    if (!dequeue(d,&first,&stale)) return false;
    *more=!(first&LAST);
    first&=~LAST;
    bool sane=first&(1u<<30) ? *more:known(d,first);
    // The card IRQ may have taken this one long ago: look again.
    if (stale && d->link) *more=true;
    if (sane && first&(1u<<30))
    {
        if (!dequeue(d,&second,&stale)) return false;
        *more=!(second&LAST) || (stale && d->link);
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
        if ((first&255)==KEYS) read_out(d,(first>>8)&8191);
        else if (first&127) d->iso=first;
        else if (!d->deferred) d->done=first;
    }
    else if (first==1 || first==2)
    {
        reset(d);
        if (d->host<255) d->host++;
    }
    else if (first==3)
    {
        d->suspended=true;
        d->count=d->staged=0;   // nobody wants these minutes later
        if (!d->sent || !d->telling) d->letter=0;
        d->called=0;
        pico_resync();
    }
    else if (first==4) d->suspended=false;
    else if (sane && d->link && first>>28==2)
    {
        // Those that were already queued behind the last one need no answer.
        if (d->waking && !frame(d,more)) return false;
    }
    else if (!first) *more=false;
    if (!sane)
    {
        // One lost word costs at most one request, which the host repeats.
        *more=false;
        if (!alive()) return false;
    }
    if (*more && d->link && first>>28==2) return true;      // these end soon
    if (*more && !(d->deferred && ++d->waited>=8)) return true;
    if (d->link) return turn(d,more);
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
