// The ARM9 side of a USB session: the page under X, Y, Y. The ARM7 is
// scripted through the FIFO, the real Slot-1 gate is linked in, and the
// player is reduced to what the session asks of it. Checked here: who may
// start what, the order in which Slot-1 changes hands, what the file system
// can reach meanwhile, and that every ending gives back what was taken.
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <nds/arm9/dldi.h>
#include "../experiments/usb/arm9/session.twl.c"

// ---- cartridge and SDK ----
unsigned REG_SCFG_MC=8;
static unsigned card_reads,owner_calls;
static int owner=1;
static bool card_true(void) { return true; }
static uint8_t floating;    // what a stopped cartridge puts into every sector
static bool card_read(sec_t s,sec_t n,void *b)
{
    uint8_t *p=b;
    memset(p,floating?floating:(int)(s+1),512*n);
    if (!floating) { p[510]=0x55; p[511]=0xaa; }
    card_reads++;
    return true;
}
static bool card_write(sec_t s,sec_t n,const void *b) { (void)s; (void)n; (void)b; return true; }
static DLDI_INTERFACE driver={"DSpico DLDI",{0x4f434950u,0x23,card_true,card_true,card_read,
                                             card_write,card_true,card_true}};
const DLDI_INTERFACE *io_dldi_data=&driver;
const DISC_INTERFACE *__real_dldiGetInternal(void) { return &driver.ioInterface; }
const DISC_INTERFACE *__wrap_dldiGetInternal(void);
void sysSetCardOwner(bool arm9) { owner=arm9; owner_calls++; }

static bool disk_read(void)
{
    char sector[512];
    const DISC_INTERFACE *io=__wrap_dldiGetInternal();
    return io && io->readSectors(0,1,sector);
}

// ---- FIFO: what the ARM9 sent, and what the ARM7 answers ----
static uint32_t outbox[64],inbox[64];
static unsigned nout,nin,rin;
static bool fifo_ok=true;
bool fifoSendValue32(unsigned id,uint32_t value)
{
    assert(id==FIFO_USER_02);
    if (!fifo_ok) return false;
    assert(nout<64);
    outbox[nout++]=value;
    return true;
}
bool fifoCheckValue32(unsigned id) { (void)id; return rin<nin; }
uint32_t fifoGetValue32(unsigned id) { (void)id; return inbox[rin++]; }
static void arm7(uint32_t word)
{
    if (rin==nin) rin=nin=0;
    assert(nin<64);
    inbox[nin++]=word;
}
static uint32_t says(unsigned state,unsigned count,unsigned errors) { return state<<28 | errors<<10 | count; }
static uint32_t lost(unsigned cause) { return (uint32_t)USB_LOST<<28 | cause; }
#define ENDED ((uint32_t)USB_END<<28)

// One storage block fits a frame's share of the bus clock.
uint32_t cpuGetTiming(void) { static uint32_t t; return t+=BUS_CLOCK/300; }
static unsigned vblanks,answer_at;
void swiWaitForVBlank(void) { if (++vblanks==answer_at) arm7(ENDED); }

// ---- player ----
static now_playing_t playing;
static app_mode_t mode=MODE_PLAYER;
static int backend=AUDIO_BACKEND_SPU;
static uint16_t gain;
static action_t acts[32];
static int32_t args[32];
static unsigned nact,active,flushes;
static bool can_borrow=true,borrowed;
static const char *cache_path;
static uint8_t *cache_bytes;
static long cache_size;
static unsigned cache_calls,reopens;
static bool reopen_restart,reopen_closed,reopen_cached,reopen_clocked;
static repeat_t repeating=REPEAT_ALL;
static bool rx_ok=true;
static unsigned rx_inits,rx_frees,rx_pumps;

void player_now(now_playing_t *np) { *np=playing; }
app_mode_t app_mode(void) { return mode; }
int audio_get_backend(void) { return backend; }
void audio_flush(void) { flushes++; }
void audio_set_gain(uint16_t g) { gain=g; }
void app_do(action_t a,int32_t v) { assert(nact<32); acts[nact]=a; args[nact++]=v; }
void app_activity(void) { active++; }
bool player_borrow_output(void) { if (!can_borrow) return false; assert(!borrowed); borrowed=true; return true; }
void player_return_output(void) { assert(borrowed); borrowed=false; }
void decoder_cache_only(const char *p,uint8_t *b,long n) { cache_path=p; cache_bytes=b; cache_size=n; cache_calls++; }
bool player_reopen(bool restart)
{
    reopens++;
    reopen_restart=restart;
    reopen_closed=pico_usb_reserved();
    reopen_cached=cache_bytes!=NULL;
    reopen_clocked=nout && outbox[nout-1]==USB_CLOCK;
    return true;
}
void player_set_repeat(repeat_t r) { repeating=r; }
repeat_t player_get_repeat(void) { return repeating; }
bool receiver_init(receiver_t *s) { if (!rx_ok) return false; rx_inits++; s->src.live=1; return true; }
void resampler_free(resampler_t *r) { if (r->live) rx_frees++; r->live=0; }
void receiver_pump(receiver_t *s,const volatile usb_input_t *q) { assert(s->src.live && q); rx_pumps++; }

// ---- helpers ----
static void keys(uint32_t down) { pico_usb_input(down,down); }
static void poll(unsigned n) { while (n--) pico_usb_poll(); }
static void pick(unsigned row) { while (view.row!=row) keys(KEY_UP); }
static void hear(uint32_t word) { arm7(word); poll(1); }
static void idle_menu(void)
{
    assert(view.step==USB_STEP_MENU && !pico_usb_busy() && !pico_usb_reserved() && owner==1);
    assert(!lent && !borrowed && !receiving && !track && track_fd<0 && !cached && !cache_bytes);
    assert(rx_inits==rx_frees && disk_read());
}
static void on_internal(void)
{
    playing=(now_playing_t){true,"sd:/Music/One.flac"};
    pico_usb_open();
    pick(0);
    nout=0;
    keys(KEY_A);
    assert(view.step==USB_STEP_STARTING && pico_usb_reserved());
}

// Nothing USB exists without a recognized, powered DSpico.
static void foreign(void)
{
    playing=(now_playing_t){true,"sd:/Music/One.flac"};
    for (int round=0;round<3;round++)
    {
        if (round==0) driver.ioInterface.ioType=0x53444353;         // another flashcart
        if (round==1) memcpy(driver.friendlyName,"DSpico DLDx",12); // a near miss
        if (round==2) REG_SCFG_MC=0;                                // slot unpowered
        pico_usb_open();
        assert(!view.present && view.send_note==USB_NOTE_NO_CART && view.speaker_note==USB_NOTE_NO_CART);
        for (unsigned row=0;row<2;row++)
        {
            pick(row);
            keys(KEY_A);
            assert(view.note==USB_NOTE_NO_CART);
            assert(pico_usb_touch(100,60+36*(int)row)==KEY_A);
        }
        poll(400);
        pico_usb_stop();
        assert(!nout && !owner_calls && !vblanks && !reopens && !cache_calls && !active);
        assert(!strcmp(pico_usb_diagnostics(),"USB off: no DSpico") && pico_usb_state()==USB_OFF);
        idle_menu();
        driver.ioInterface.ioType=0x4f434950u;
        memcpy(driver.friendlyName,"DSpico DLDI",12);
        REG_SCFG_MC=8;
    }
}

// Why a row refuses, before anything is taken.
static void refusals(void)
{
    pico_usb_open();
    assert(view.present && !view.send_note && !view.speaker_note && !strcmp(view.name,"One.flac"));
    mode=MODE_READER;
    pico_usb_open();
    assert(view.send_note==USB_NOTE_VIEWER && view.speaker_note==USB_NOTE_VIEWER);
    mode=MODE_PLAYER;
    backend=1;
    pico_usb_open();
    assert(view.send_note==USB_NOTE_OUTPUT && view.speaker_note==USB_NOTE_OUTPUT);
    backend=AUDIO_BACKEND_SPU;
    playing.valid=false;
    pico_usb_open();
    assert(view.send_note==USB_NOTE_NO_TRACK && !view.speaker_note && !view.name[0]);
    pick(0);
    keys(KEY_A);
    assert(view.note==USB_NOTE_NO_TRACK && !nout);
    // A tap selects, a tap on the selected row starts it.
    assert(!pico_usb_touch(100,54+36+4) && view.row==1 && !view.note);
    assert(pico_usb_touch(100,54+36+4)==KEY_A);
    assert(!pico_usb_touch(100,53) && !pico_usb_touch(100,54+72));
    pick(1);
    can_borrow=false;
    keys(KEY_A);
    assert(view.note==USB_NOTE_OUTPUT);
    can_borrow=true;
    rx_ok=false;
    keys(KEY_A);
    assert(view.note==USB_NOTE_NO_RAM);
    rx_ok=true;
    assert(!nout && !owner_calls);
    idle_menu();
}

// Music on the internal SD: mirrored as it plays, queue and all.
static void send_internal(void)
{
    unsigned flips=owner_calls,before=reopens;
    on_internal();
    assert(view.kind==USB_KIND_SEND && pico_usb_busy() && owner==0 && owner_calls==flips+1);
    // The mirror clock is announced, the SPU restarts, then USB is requested.
    assert(nout==3 && outbox[0]==USB_QUIET && outbox[1]==USB_CLOCK && outbox[2]==USB_REQUEST);
    assert(reopens==before+1 && reopen_restart && reopen_clocked && reopen_closed && !cache_calls);
    // The file system is refused before it reaches the cartridge.
    card_reads=0;
    assert(!disk_read() && !card_reads);
    hear(says(USB_WAIT,0,0));
    assert(view.step==USB_STEP_LIVE && view.state==USB_WAIT);
    assert(!strcmp(pico_usb_diagnostics(),"USB: waiting for PC"));
    hear(says(USB_HOST,0,0));
    assert(view.state==USB_HOST);
    hear(says(USB_REPLUG,1,0));
    assert(view.state==USB_REPLUG && view.replugs==1 && !view.packets);
    hear(says(USB_WAIT,3,0));
    assert(!strcmp(pico_usb_diagnostics(),"USB: PC did not enumerate"));
    hear(says(USB_READY,0,0));
    assert(pico_usb_state()==USB_READY);
    hear(says(USB_STREAM,500,2));
    assert(view.state==USB_STREAM && view.packets==500 && view.errors==2 && !view.replugs);
    // Packet counts alone do not repaint the page.
    uint32_t shown=view.revision;
    hear(says(USB_STREAM,501,2));
    assert(view.revision==shown);
    hear(says(USB_STREAM,502,3));
    assert(view.revision==shown+1);
    nact=0;
    keys(KEY_A|KEY_UP|KEY_RIGHT|KEY_R);
    assert(nact==4 && acts[0]==ACT_PLAY_PAUSE && acts[1]==ACT_VOLUME && args[1]==1 &&
           acts[2]==ACT_SEEK_REL && args[2]==10 && acts[3]==ACT_NEXT);
    // Y: the console plays along with the PC, or leaves it alone.
    nout=0;
    shown=view.revision;
    keys(KEY_Y);
    assert(nout==1 && outbox[0]==USB_LOUD && !view.quiet && view.revision==shown+1);
    fifo_ok=false;
    keys(KEY_Y);
    assert(!view.quiet);
    fifo_ok=true;
    keys(KEY_Y);
    assert(nout==2 && outbox[1]==USB_QUIET && view.quiet && nact==4);
    // The queue moves on by itself and the title follows.
    playing.path="sd:/Music/Two.flac";
    for (int i=0;i<4;i++) { poll(20); hear(says(USB_STREAM,600,3)); }
    assert(!strcmp(view.name,"Two.flac") && view.step==USB_STEP_LIVE);
    assert(!pico_usb_touch(100,60));
    nout=0;
    keys(KEY_B);
    assert(nout==1 && outbox[0]==USB_CLOSE && view.step==USB_STEP_ENDING && pico_usb_reserved());
    keys(KEY_A|KEY_B);
    assert(nout==1);
    // Reports that were already on their way are history.
    arm7(says(USB_STREAM,601,3));
    arm7(lost(USB_LOST_CARD));
    poll(1);
    assert(view.step==USB_STEP_ENDING && pico_usb_reserved() && !disk_read() && !card_reads);
    hear(ENDED);
    assert(view.note==USB_NOTE_RELEASED && view.kind==USB_KIND_NONE && owner_calls==flips+2);
    // Taking the slot back read the first sector once.
    assert(reopens==before+1 && card_reads==1 && disk_read());
    idle_menu();
}

// The ARM7 believes the cartridge is fine, but its card reads as noise.
static void send_garbled(void)
{
    unsigned before=reopens;
    on_internal();
    hear(says(USB_WAIT,0,0));
    keys(KEY_B);
    floating=0xff;
    hear(ENDED);
    assert(view.step==USB_STEP_DEAD && view.cause==USB_LOST_CARD && pico_usb_reserved() && owner==0);
    assert(!disk_read());
    // Checked again on request, and only given back once it is the same card.
    keys(KEY_A);
    hear(ENDED);
    assert(view.step==USB_STEP_DEAD && pico_usb_reserved() && !disk_read());
    floating=0;
    keys(KEY_A);
    hear(ENDED);
    assert(view.note==USB_NOTE_RELEASED && reopens==before+1);
    idle_menu();
}

// A track on the cartridge is copied first, while Slot-1 still serves files.
static void send_cartridge(void)
{
    static uint8_t song[100000];
    for (unsigned i=0;i<sizeof(song);i++) song[i]=(uint8_t)(i*7+i/251);
    FILE *f=fopen("fat:/Song.mp3","wb");
    assert(f && fwrite(song,1,sizeof(song),f)==sizeof(song) && !fclose(f));
    int big=open("fat:/Big.flac",O_CREAT|O_WRONLY,0600);
    assert(big>=0 && !ftruncate(big,10*1024*1024+1) && !close(big));

    playing=(now_playing_t){true,"fat:/Gone.mp3"};
    pico_usb_open();
    pick(0);
    assert(view.ram && !view.send_note);
    nout=0;
    keys(KEY_A);
    assert(view.note==USB_NOTE_READ);
    playing.path="fat:/Big.flac";
    keys(KEY_A);
    assert(view.note==USB_NOTE_TOO_LARGE);
    idle_menu();

    playing.path="fat:/Song.mp3";
    unsigned before=reopens;
    keys(KEY_A);
    assert(view.step==USB_STEP_LOADING && view.size==sizeof(song) && pico_usb_busy() && !pico_usb_reserved());
    poll(2);
    assert(track_done==65536 && disk_read() && !nout);
    keys(KEY_B);
    assert(view.note==USB_NOTE_CANCELLED && !cache_calls && reopens==before && repeating==REPEAT_ALL);
    idle_menu();

    keys(KEY_A);
    poll(3);
    assert(view.step==USB_STEP_LOADING && track_done==98304 && !nout && !cache_calls);
    poll(1);
    assert(view.step==USB_STEP_STARTING && view.done==sizeof(song) && pico_usb_reserved() && track_fd<0);
    assert(cache_calls==1 && !strcmp(cache_path,"fat:/Song.mp3") && cache_size==(long)sizeof(song) &&
           !memcmp(cache_bytes,song,sizeof(song)));
    assert(repeating==REPEAT_ONE && reopens==before+1 && reopen_cached && reopen_closed && reopen_restart);
    assert(nout==3 && outbox[0]==USB_QUIET && outbox[1]==USB_CLOCK && outbox[2]==USB_REQUEST);
    hear(says(USB_STREAM,9,0));
    // Only the copied track can open: no skipping, and the title stays.
    nact=0;
    keys(KEY_L|KEY_R|KEY_LEFT);
    assert(nact==1 && acts[0]==ACT_SEEK_REL && args[0]==-10);
    keys(KEY_B);
    hear(ENDED);
    // Slot-1 is back before the track is reopened from its file.
    assert(cache_calls==2 && !cache_path && reopens==before+2 && !reopen_closed && !reopen_restart);
    assert(repeating==REPEAT_ALL && view.note==USB_NOTE_RELEASED);
    idle_menu();
    assert(!unlink("fat:/Song.mp3") && !unlink("fat:/Big.flac"));
}

// PC audio borrows the output; a lost session can start again in place.
static void speaker(void)
{
    playing=(now_playing_t){true,"fat:/Song.mp3"};
    pico_usb_open();
    pick(1);
    nout=nact=0;
    unsigned before=reopens,pumps=rx_pumps;
    keys(KEY_A);
    assert(view.step==USB_STEP_STARTING && view.kind==USB_KIND_SPEAKER && pico_usb_speaker() && borrowed);
    assert(nout==1 && (outbox[0]&0xff000000u)==USB_SPEAKER && !(outbox[0]&31));
    assert(gain==(5*32768u+10)/20 && reopens==before && pico_usb_reserved());
    pico_usb_pump();
    assert(rx_pumps==pumps+1);
    hear(says(USB_READY,0,0));
    assert(!strcmp(pico_usb_diagnostics(),"USB: select output on PC"));
    keys(KEY_UP);
    assert(view.volume==6 && gain==(6*32768u+10)/20);
    keys(KEY_A);
    assert(view.muted && !gain);
    keys(KEY_A);
    assert(!view.muted && gain==(6*32768u+10)/20 && !nact);

    hear(lost(USB_LOST_CARD));
    assert(view.step==USB_STEP_FAULT && view.cause==USB_LOST_CARD && pico_usb_state()==USB_LOST);
    pumps=rx_pumps;
    pico_usb_pump();
    assert(rx_pumps==pumps && pico_usb_speaker() && pico_usb_reserved() && pico_usb_busy());
    // A acknowledges the fault; the same session starts over once the ARM7
    // confirmed that the cartridge still answers.
    nout=0;
    keys(KEY_A);
    assert(nout==1 && outbox[0]==USB_CLOSE && view.step==USB_STEP_ENDING);
    hear(lost(USB_LOST_CARD));
    assert(view.step==USB_STEP_ENDING);
    unsigned flips=owner_calls;
    hear(ENDED);
    assert(view.step==USB_STEP_STARTING && view.kind==USB_KIND_SPEAKER && nout==2 &&
           (outbox[1]&0xff000000u)==USB_SPEAKER && owner_calls==flips && pico_usb_reserved());
    assert(rx_inits==rx_frees+1 && gain==(6*32768u+10)/20 && borrowed);
    pico_usb_pump();
    assert(rx_pumps==pumps+1);
    hear(says(USB_STREAM,40,0));
    keys(KEY_B);
    hear(ENDED);
    // The listening volume comes back with the output.
    assert(nact==1 && acts[0]==ACT_VOLUME && !args[0] && view.note==USB_NOTE_RELEASED);
    idle_menu();
}

// A cartridge that stopped answering keeps Slot-1 closed, visibly, and can
// be asked again without a power cycle.
static void silent_cartridge(void)
{
    on_internal();
    hear(says(USB_STREAM,3,0));
    hear(lost(USB_LOST_CARD));
    assert(view.step==USB_STEP_FAULT);
    keys(KEY_B);
    assert(view.step==USB_STEP_ENDING);
    hear(lost(USB_LOST_CARD|USB_LOST_FINAL));
    assert(view.step==USB_STEP_DEAD && view.cause==USB_LOST_CARD && pico_usb_reserved() && !pico_usb_busy());
    assert(!strcmp(pico_usb_diagnostics(),"USB off: cartridge silent") && pico_usb_state()==USB_LOST);
    card_reads=0;
    assert(!disk_read() && !card_reads);
    pico_usb_open();
    keys(KEY_B|KEY_UP);
    assert(view.step==USB_STEP_DEAD);
    nout=0;
    keys(KEY_A);
    assert(nout==1 && outbox[0]==USB_CLOSE && view.step==USB_STEP_ENDING);
    hear(lost(USB_LOST_CARD|USB_LOST_FINAL));
    assert(view.step==USB_STEP_DEAD && pico_usb_reserved());
    keys(KEY_A);
    hear(ENDED);
    assert(view.note==USB_NOTE_RELEASED);
    idle_menu();

    // The same with a copied cartridge track: the music keeps its copy
    // until the file can be read again.
    static const uint8_t bytes[4096]={1,2,3};
    FILE *f=fopen("fat:/Short.mp3","wb");
    assert(f && fwrite(bytes,1,sizeof(bytes),f)==sizeof(bytes) && !fclose(f));
    playing=(now_playing_t){true,"fat:/Short.mp3"};
    pico_usb_open();
    unsigned calls=cache_calls,before=reopens;
    keys(KEY_A);
    poll(1);
    assert(view.step==USB_STEP_STARTING && cache_calls==calls+1 && repeating==REPEAT_ONE);
    hear(lost(USB_LOST_SLOT));
    keys(KEY_B);
    hear(lost(USB_LOST_SLOT|USB_LOST_FINAL));
    assert(view.step==USB_STEP_DEAD && view.cause==USB_LOST_SLOT);
    assert(cache_calls==calls+1 && cache_bytes && repeating==REPEAT_ONE && reopens==before+1);
    keys(KEY_A);
    hear(ENDED);
    assert(cache_calls==calls+2 && repeating==REPEAT_ALL && reopens==before+2 && !reopen_closed);
    idle_menu();
    assert(!unlink("fat:/Short.mp3"));
}

// A silent ARM7 is noticed, and nothing waits for it forever.
static void timeouts(void)
{
    on_internal();
    poll(179);
    assert(view.step==USB_STEP_STARTING);
    poll(1);
    assert(view.step==USB_STEP_FAULT && view.cause==USB_LOST_SILENT);
    poll(1000);
    assert(view.step==USB_STEP_FAULT);
    keys(KEY_B);
    poll(239);
    assert(view.step==USB_STEP_ENDING);
    poll(1);
    assert(view.step==USB_STEP_DEAD && view.cause==USB_LOST_SILENT && pico_usb_reserved());
    keys(KEY_A);
    hear(ENDED);
    idle_menu();

    // The cartridge left while the session ended: the slot stays closed.
    on_internal();
    hear(says(USB_READY,0,0));
    keys(KEY_B);
    REG_SCFG_MC=9;
    hear(ENDED);
    assert(view.step==USB_STEP_DEAD && view.cause==USB_LOST_SLOT && pico_usb_reserved() && owner==0);
    REG_SCFG_MC=8;
    keys(KEY_A);
    hear(ENDED);
    idle_menu();

    // The FIFO refuses: no half-started session is left behind.
    playing=(now_playing_t){true,"sd:/Music/One.flac"};
    pico_usb_open();
    fifo_ok=false;
    keys(KEY_A);
    assert(view.step==USB_STEP_FAULT && view.cause==USB_LOST_UNKNOWN && pico_usb_reserved());
    keys(KEY_B);
    assert(view.step==USB_STEP_DEAD);
    keys(KEY_A);
    assert(view.step==USB_STEP_DEAD);
    fifo_ok=true;
    keys(KEY_A);
    hear(ENDED);
    idle_menu();
}

// Leaving the player releases first and waits for the answer, bounded.
static void leaving(void)
{
    vblanks=nout=0;
    pico_usb_stop();
    assert(!vblanks && !nout);
    on_internal();
    hear(says(USB_STREAM,3,0));
    nout=vblanks=0;
    answer_at=3;
    pico_usb_stop();
    assert(nout==1 && outbox[0]==USB_CLOSE && vblanks==3);
    idle_menu();

    // A pending retry does not restart the session on the way out.
    on_internal();
    hear(lost(USB_LOST_CARD));
    keys(KEY_A);
    assert(view.step==USB_STEP_ENDING);
    nout=vblanks=0;
    answer_at=2;
    pico_usb_stop();
    assert(!nout && vblanks==2);
    idle_menu();

    on_internal();
    nout=vblanks=answer_at=0;
    pico_usb_stop();
    assert(nout==1 && vblanks==240 && view.step==USB_STEP_DEAD);
    keys(KEY_A);
    hear(ENDED);
    idle_menu();
}

int main(void)
{
    char dir[]="/tmp/usb-session-XXXXXX";
    assert(mkdtemp(dir) && !chdir(dir) && !mkdir("fat:",0700));
    foreign();
    refusals();
    send_internal();
    send_garbled();
    send_cartridge();
    speaker();
    silent_cartridge();
    timeouts();
    leaving();
    assert(!rmdir("fat:") && !chdir("/") && !rmdir(dir));
    printf("USB session PASS: 3 foreign launches silent, internal and buffered send, speaker retry, "
           "%u Slot-1 handovers, silent cartridge re-check, timeouts, exit\n",owner_calls);
    return 0;
}
