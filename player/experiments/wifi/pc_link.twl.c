// The Wi-Fi edition is opt-in. No radio or lwIP at boot. Only this
// cooperative worker handles sockets, TLS, directory and transfer buffers.
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <nds.h>
#include <dswifi9.h>
#include <mbedtls/ssl.h>
#include <mbedtls/platform_util.h>
#include "link.h"
#include "match_card.h"
#include "song_link.h"
#include "heard_now.h"
#include "policy.h"
#include "pc_link.h"
#include "app.h"
#include "config.h"
#include "skin.h"
#ifdef MUSIC_USB
#include "pc_desk.h"
#include "pico.h"
#endif
#include "ui.h"

static link_client session;
static pc_view view;
static bool panel, worker, stopping, choose, manual, direct;
static volatile bool initializing, initialized, failed_init;
static bool resume_audio, resume_wait, refresh, expired;
static uint32_t resume_time;
static volatile unsigned main_request;
static bool request_ok;
static size_t info_size;
static uint32_t io_time, rate_time, last_bytes, last_action;
static int stream=-1;
static Wifi_AccessPoint saved[6];
static uint32_t mask;

static void phase(pc_phase p)
{
    view.phase=p;
    view.revision++;
}

const pc_view *pc_status(void) { return &view; }
bool pc_visible(void) { return panel; }
bool pc_waiting(void) { return worker || initializing; }
bool pc_transferring(void) { return view.transfer; }

static bool elapsed(uint32_t start, unsigned seconds)
{
    return cpuGetTiming()-start>=seconds*BUS_CLOCK;
}

static bool stop_now(void)
{
    if (!stopping && view.phase==PC_LIVE && !view.transfer && !player_playing() &&
        (uint32_t)time(NULL)-last_action>=300) expired=true;
    return stopping || expired;
}

// Drive the player only on its normal main stack. The worker doesn't run
// during player_pump() nor issue controls from a FIFO callback.
// Internal requests start above every wire command (1..12).
enum { MAIN_PAUSE=32, MAIN_RESUME, MAIN_INFO, MAIN_PLAY, MAIN_ENQUEUE, MAIN_THEME, MAIN_RECORD, MAIN_PLAYING,
       MAIN_SONG, MAIN_SONG_END };
// Up to this size a file passes between two refills of the sound buffer. The
// music goes on, and it stays quiet from the first to the last of many files.
enum { SMALL_FILE=65536 };
static bool request(unsigned op)
{
    main_request=op;
    do { cothread_yield_irq(IRQ_VBLANK); } while (main_request);
    return request_ok;
}

static bool control(link_client *c, unsigned op)
{
    (void)c;
    last_action=(uint32_t)time(NULL);
    return request(op);
}

static bool select_track(link_client *c, bool play)
{
    last_action=(uint32_t)time(NULL);
    if (!decoder_supported(c->final)) return false;
    return request(play?MAIN_PLAY:MAIN_ENQUEUE);
}

static size_t information(link_client *c)
{
    (void)c;
    request(MAIN_INFO);
    return info_size;
}

static size_t select_theme(link_client *c)
{
    last_action=(uint32_t)time(NULL);
    if (!request(MAIN_THEME)) return SIZE_MAX;
    const char *id=skin_id(skin_current());
    size_t length=strlen(id);
    if (length>31) return SIZE_MAX;
    memcpy(c->data,id,length);
    return length;
}

static struct { unsigned op; size_t n, out; enum link_result result; } record_job;
static enum link_result record(link_client *c, unsigned op, size_t n, size_t *out)
{
    (void)c;
    record_job.op=op;
    record_job.n=n;
    request(MAIN_RECORD);
    *out=record_job.out;
    return record_job.result;
}

// The song of the PC, some of its messages in each frame. While it plays or is
// controlled from here somebody uses this console.
static enum link_result song(link_client *c, size_t n, size_t *out)
{
    (void)c;
    record_job.n=n;
    do request(MAIN_SONG); while (record_job.result==LINK_AGAIN && !stopping);
    if (song_link_used()) last_action=(uint32_t)time(NULL);
    *out=record_job.out;
    return record_job.result==LINK_AGAIN?LINK_STOP:record_job.result;
}

static bool playing(link_client *c)
{
    (void)c;
    return request(MAIN_PLAYING);
}

// One copy for both the status reply and the seek bound; main thread only.
static now_playing_t now_info;

static void transport(unsigned op)
{
    request_ok=true;
    if ((op<=5 || op==LINK_SEEK_TO) && !player_queue_len()) { request_ok=false; return; }
    switch (op)
    {
        case 1: app_do(ACT_PLAY_PAUSE,0); break;
        case 2: app_do(ACT_PREV,0); break;
        case 3: app_do(ACT_NEXT,0); break;
        case 4: app_do(ACT_SEEK_REL,-10); break;
        case 5: app_do(ACT_SEEK_REL,10); break;
        case 6: app_do(ACT_VOLUME,-1); break;
        case 7: app_do(ACT_VOLUME,1); break;
        case 8: app_do(ACT_MUTE_TOGGLE,0); break;
        case 9: app_do(ACT_REPEAT_CYCLE,0); break;
        case 10: app_do(ACT_SHUFFLE_SET,!player_get_shuffle()); break;
        case LINK_SEEK_TO:
        {
            // files.twl.c already bounded the value. Clamp to the open track.
            now_playing_t *np=&now_info;
            player_now(np);
            uint32_t ms=link_u32(session.data+1);
            if (!np->valid || !np->len_ms) { request_ok=false; break; }
            app_do(ACT_SEEK_TO,(int)(ms<np->len_ms?ms:np->len_ms-1));
            break;
        }
        case LINK_VOLUME_TO: app_do(ACT_VOLUME_SET,(int32_t)link_u32(session.data+1)); break;
        case MAIN_THEME:
            if (session.data[0])
            {
                int index=skin_find((const char *)session.data);
                // The open drawer draws with parts of the theme.
            if (index<0 || player_loading() || (index!=skin_current() && app_mode()==MODE_STUDIO)) { request_ok=false; break; }
                if (index!=skin_current()) app_do(ACT_THEME,index);
                request_ok=skin_current()==index;
            }
            break;
        case MAIN_PAUSE:
            // Between two files it may still be waiting to go on.
            if (player_playing()) { player_toggle_pause(); resume_audio=true; }
            else if (!resume_wait) resume_audio=false;
            resume_wait=false;
            break;
        case MAIN_RESUME:
            if (resume_audio && !player_playing()) player_toggle_pause();
            resume_audio=resume_wait=false;
            break;
        case MAIN_RECORD:
            record_job.result=match_card(&session,record_job.op,record_job.n,&record_job.out);
            break;
        case MAIN_PLAYING: request_ok=match_playing(&session); break;
        case MAIN_SONG: record_job.result=song_link_turn(&session,record_job.n,&record_job.out); break;
        case MAIN_SONG_END: song_link_close(); break;
        case MAIN_PLAY:
        case MAIN_ENQUEUE:
        {
            song_t song={.path=session.final};
            int pos=player_queue_len();
            // A play request reuses the queued item when possible. An explicit
            // enqueue can repeat a track, like the X menu on the device.
            if (op==MAIN_PLAY)
            {
                static char path[512];
                song_t old;
                for (int i=0;i<pos;i++)
                    if (player_queue_song(i,&old,path) && !strcmp(path,session.final))
                    {
                        player_play_queue(i);
                        return;
                    }
            }
            request_ok=player_add_song(&song,false);
            if (request_ok && op==MAIN_PLAY && pos<player_queue_len()) player_play_queue(pos);
            break;
        }
        case MAIN_INFO:
        {
            const now_playing_t *np=&now_info;
            player_now(&now_info);
            uint8_t *p=session.data;
            p[0]=np->state;
            p[1]=player_get_repeat();
            p[2]=player_get_shuffle();
            p[3]=(uint8_t)app_wifi_volume();
            link_put32(p+4,np->valid?np->pos_ms:0);
            link_put32(p+8,np->valid?np->len_ms:0);
            const char *name=np->valid?np->info.tags.title:"";
            if (np->valid && !*name && np->path)
            {
                const char *base=strrchr(np->path,'/');
                name=base?base+1:np->path;
            }
            size_t a=strlen(name), b=np->valid?strlen(np->info.tags.artist):0;
            if (a>512) a=512;
            if (b>512) b=512;
            memcpy(p+12,name,a);
            p[12+a]=0;
            if (b) memcpy(p+13+a,np->info.tags.artist,b);
            info_size=13+a+b;
            break;
        }
    }
}

static void transferring(link_client *c, bool start, enum link_result result)
{
    last_action=(uint32_t)time(NULL);
    if (start)
    {
        const char *name=strrchr(c->final,'/');
        snprintf(view.filename,sizeof(view.filename),"%.*s",LINK_NAME,name?name+1:c->final);
        view.receiving=c->writing;
        view.size=c->total;
        view.done=view.rate=last_bytes=0;
        view.result=-1;
        view.transfer=true;
        if (c->total>SMALL_FILE) request(MAIN_PAUSE);
        rate_time=cpuGetTiming();
    }
    else
    {
        view.done=c->done;
        view.result=result;
        rate_time=cpuGetTiming();
        resume_time=rate_time;
        resume_wait=resume_audio;
        view.transfer=false;
    }
    view.revision++;
}

static void connection(link_client *c, enum link_phase p)
{
    (void)c;
    io_time=cpuGetTiming();
    phase(p==LINK_HANDSHAKE?PC_TLS:p==LINK_SIGNIN?PC_SIGNIN:PC_LIVE);
    last_action=(uint32_t)time(NULL);
}

static void received(link_client *c)
{
    io_time=cpuGetTiming();
    // A status poll doesn't keep an unused, paused console online forever.
    if (c->header[0]!=LINK_INFO && c->header[0]!=LINK_SONG) last_action=(uint32_t)time(NULL);
    if (c->fd>=0 && c->done!=view.done)
    {
        view.done=c->done;
        uint32_t dt=io_time-rate_time;
        if (dt>=BUS_CLOCK/2)
        {
            view.rate=(uint64_t)(c->done-last_bytes)*BUS_CLOCK/dt;
            last_bytes=c->done;
            rate_time=io_time;
        }
        view.revision++;
    }
}

static bool listing_slice(void)
{
    if (player_playing()) cothread_yield_irq(IRQ_VBLANK);
    else cothread_yield();
    return !stopping;
}

static int send_bytes(void *ctx,const unsigned char *data,size_t n)
{
    if (stop_now()) return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    int r=send(*(int *)ctx,data,n,0);
    if (r<0 && (errno==EWOULDBLOCK || errno==EAGAIN || errno==EINTR)) return MBEDTLS_ERR_SSL_WANT_WRITE;
    return r<0?MBEDTLS_ERR_SSL_INTERNAL_ERROR:r;
}

static int recv_bytes(void *ctx,unsigned char *data,size_t n)
{
    if (stop_now()) return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    int r=recv(*(int *)ctx,data,n,0);
    if (r<0 && (errno==EWOULDBLOCK || errno==EAGAIN || errno==EINTR)) return MBEDTLS_ERR_SSL_WANT_READ;
    return r<0?MBEDTLS_ERR_SSL_INTERNAL_ERROR:r;
}

static bool wait_io(link_client *c,bool writing)
{
    (void)c;
    if (stop_now() || elapsed(io_time,20)) return false;
    struct pollfd p={stream,writing?POLLOUT:POLLIN,0};
    // poll yields to lwIP; an upper bound also makes Stop responsive if
    // the AP disappears without sending a TCP close.
    int rc=poll(&p,1,25);
    if (rc<0 && errno!=EINTR) return false;
    if (rc==0) cothread_yield();
    return !stop_now();
}

static int connect_pc(uint32_t ip)
{
    if (!media_lan(view.ip,mask,ip)) return -1;
    phase(PC_CALL);
    int fd=socket(AF_INET,SOCK_STREAM,0);
    if (fd<0) return -1;
    int on=1;
    if (ioctl(fd,FIONBIO,&on)) goto fail;
    struct sockaddr_in address={0};
    address.sin_family=AF_INET;
    address.sin_port=htons(LINK_PORT);
    address.sin_addr.s_addr=htonl(ip);
    if (connect(fd,(struct sockaddr *)&address,sizeof(address)))
    {
        if (errno!=EINPROGRESS) goto fail;
        uint32_t start=cpuGetTiming();
        for (;;)
        {
            if (stopping || elapsed(start,10)) goto fail;
            struct pollfd p={fd,POLLOUT,0};
            int r=poll(&p,1,60);
            if (r<0) goto fail;
            if (!r) continue;
            int err=0;
            socklen_t size=sizeof(err);
            if (!(p.revents&POLLOUT) || getsockopt(fd,SOL_SOCKET,SO_ERROR,&err,&size) || err) goto fail;
            break;
        }
    }
    return fd;
fail:
    closesocket(fd);
    return -1;
}

static bool discover(void)
{
    int fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    struct sockaddr_in local={0};
    local.sin_family=AF_INET;
    local.sin_port=htons(LINK_PORT);
    int on=1;
    if (fd>=0 && (ioctl(fd,FIONBIO,&on) || bind(fd,(struct sockaddr *)&local,sizeof(local))))
    {
        closesocket(fd);
        fd=-1;
    }
    uint32_t start=cpuGetTiming();
    manual=fd<0;
    direct=false;
    view.peer=(view.ip&mask)|1u;
    view.octet=3;
    view.invalid_ip=false;
    phase(manual?PC_MANUAL:PC_DISCOVER);
    bool found=false;
    while (!stopping && !elapsed(start,100))
    {
        if (direct && media_lan(view.ip,mask,view.peer)) { found=true; break; }
        if (!manual && fd>=0)
        {
            struct sockaddr_in addr={0};
            socklen_t n=sizeof(addr);
            uint8_t packet[41];
            int bytes=recvfrom(fd,packet,sizeof(packet),0,(struct sockaddr *)&addr,&n);
            uint32_t ip=ntohl(addr.sin_addr.s_addr);
            if (bytes==40 && media_lan(view.ip,mask,ip) &&
                link_beacon(&session,packet,40,&addr.sin_addr.s_addr))
            {
                view.peer=ip;
                found=true;
                break;
            }
        }
        cothread_yield_irq(IRQ_VBLANK);
    }
    if (fd>=0) closesocket(fd);
    return found && !stopping;
}

static bool scan(void)
{
    Wifi_ScanMode();
    phase(PC_SEARCH);
    uint32_t start=cpuGetTiming();
    view.choice=view.choices=0;
    for (;;)
    {
        if (stopping || elapsed(start,14)) break;
        cothread_yield_irq(IRQ_VBLANK);
        unsigned count=0;
        int total=Wifi_GetNumAP();
        for (int i=0;i<total;i++)
        {
            Wifi_AccessPoint ap;
            if (Wifi_GetAPData(i,&ap)!=WIFI_RETURN_OK || !media_saved(&ap)) continue;
            unsigned slot=0;
            while (slot<count && (saved[slot].ssid_len!=ap.ssid_len ||
                   memcmp(saved[slot].ssid,ap.ssid,ap.ssid_len))) ++slot;
            if (slot==count)
            {
                if (count==6) continue;
                saved[count++]=ap;
            }
            else if (ap.rssi>saved[slot].rssi) saved[slot]=ap;
        }
        if (count && elapsed(start,4))
        {
            view.choices=count;
            for (unsigned j=1;j<count;j++)
                if (saved[j].rssi>saved[view.choice].rssi) view.choice=j;
            break;
        }
    }
    if (!view.choices || stopping) return false;
    choose=view.choices==1;
    if (!choose) phase(PC_SELECT);
    start=cpuGetTiming();
    for (;;)
    {
        memcpy(view.ssid,saved[view.choice].ssid,saved[view.choice].ssid_len);
        view.ssid[saved[view.choice].ssid_len]=0;
        for (char *p=view.ssid;*p;++p) if ((unsigned char)*p<32) *p=' ';
        if (choose) return true;
        if (stopping || elapsed(start,90)) return false;
        cothread_yield_irq(IRQ_VBLANK);
    }
}

static pc_phase associate(void)
{
    if (!scan()) return PC_NO_AP;
    if (stopping || !media_saved(&saved[view.choice])) return PC_NO_AP;
    Wifi_SetIP(0,0,0,0,0);
    phase(PC_JOIN);
    if (Wifi_ConnectWfcAP(&saved[view.choice])) return PC_NO_JOIN;
    uint32_t start=cpuGetTiming();
    while (!stopping && !elapsed(start,35))
    {
        cothread_yield_irq(IRQ_VBLANK);
        int s=Wifi_AssocStatus();
        if (s==ASSOCSTATUS_CANNOTCONNECT) return PC_NO_JOIN;
        if (s==ASSOCSTATUS_ACQUIRINGDHCP || s==ASSOCSTATUS_ASSOCIATED)
        {
            if (view.phase!=PC_DHCP) phase(PC_DHCP);
            struct in_addr gateway, subnet, dns1, dns2;
            uint32_t ip=ntohl(Wifi_GetIPInfo(&gateway,&subnet,&dns1,&dns2).s_addr);
            if (!ip || !subnet.s_addr) continue;
            mask=ntohl(subnet.s_addr);
            view.ip=ip;
            if (!media_private(view.ip) || ~mask<3 || ~mask>0xffffff || (~mask&(~mask+1)))
                return PC_NO_LAN;
            return PC_DISCOVER;
        }
    }
    return view.phase==PC_DHCP?PC_NO_IP:PC_NO_JOIN;
}

// This SDK waits without a timeout for the ARM7 startup acknowledgement.
// A detached initializer can finish late without trapping the UI in Close.
static int init_task(void *unused)
{
    (void)unused;
    bool ok=Wifi_InitDefault(INIT_ONLY|WIFI_ATTEMPT_DSI_MODE);
    // The user may have left the panel during delayed ARM7 startup.
    if (ok && (!worker || stopping)) Wifi_DisableWifi();
    initialized=ok;
    failed_init=!ok;
    initializing=false;
    return 0;
}

static pc_phase connect_and_run(void)
{
    if (!link_pair(&session,config_root())) return PC_NO_CARD;
    if (failed_init) return PC_NO_RADIO;
    if (!initialized && !initializing)
    {
        initializing=true;
        if (cothread_create(init_task,NULL,16*1024,COTHREAD_DETACHED)<0)
        {
            initializing=false;
            return PC_NO_RAM;
        }
    }
    uint32_t start=cpuGetTiming();
    while (initializing && !stopping && !elapsed(start,12)) cothread_yield_irq(IRQ_VBLANK);
    if (stopping) return PC_CLOSED;
    if (!initialized) return PC_NO_RADIO;
    if (Wifi_GetData(WIFIGETDATA_NUMWFCAPS,0,NULL)<=0) return PC_NO_SAVED;
    Wifi_EnableWifi();
    Wifi_InternetMode();
    // Give ARM7 time to leave the disabled state before asking it to scan.
    for (int i=0;i<12 && !stopping;i++) cothread_yield_irq(IRQ_VBLANK);
    pc_phase result=associate();
    if (result!=PC_DISCOVER) return result;
    if (!discover()) return PC_NO_SERVER;
    stream=connect_pc(view.peer);
    if (stream<0) return PC_NO_TCP;
    session.io=&stream;
    session.wait=wait_io;
    session.send=send_bytes;
    session.recv=recv_bytes;
    session.phase=connection;
    session.info=information;
    session.control=control;
    session.track=select_track;
    session.theme=select_theme;
    session.activity=received;
    session.listing_slice=listing_slice;
    session.transfer=transferring;
    session.record=record;
    session.playing=playing;
    session.song=song;
    enum link_failure error=link_session(&session,cpuGetTiming(),(uint32_t)time(NULL));
    closesocket(stream);
    stream=-1;
    request(MAIN_SONG_END);
    switch (error)
    {
        case LINK_TLS: return PC_NO_TLS;
        case LINK_AUTH: return PC_NO_TOKEN;
        case LINK_NOT_PAIRED: return PC_NO_CARD;
        case LINK_MEMORY: return PC_NO_RAM;
        case LINK_RANDOM: return PC_NO_SEED;
        default: return expired?PC_IDLE:PC_CLOSED;
    }
}

static int task(void *unused)
{
    (void)unused;
    pc_phase result=connect_and_run();
    if (initialized)
    {
        Wifi_DisconnectAP();
        Wifi_DisableWifi();
        // DSWiFi 0.4.2 cannot tear down an active lwIP stack. Keep its
        // lifetime separate from RF power for later sessions.
        for (int i=0;i<12;++i) cothread_yield_irq(IRQ_VBLANK);
    }
    refresh|=session.dirty;
    mbedtls_platform_zeroize(&session,sizeof(session));
    memset(saved,0,sizeof(saved));
    phase(stopping?PC_ENDING:result);
    worker=false;
    return 0;
}

static void start(void)
{
    memset(&view,0,sizeof(view));
    view.result=-1;
    phase(PC_STARTING);
    stopping=expired=false;
    worker=true;
    if (cothread_create(task,NULL,48*1024,COTHREAD_DETACHED)<0)
    {
        worker=false;
        phase(PC_NO_RAM);
    }
}

void pc_open(void)
{
    if (panel || worker) return;
    panel=true;
    memset(&view,0,sizeof(view));
    view.result=-1;
    stopping=expired=refresh=false;
#ifdef MUSIC_USB
    // Wi-Fi first. The USB page only opens by itself while Slot-1 is still
    // held, so that state can never be missed.
    phase(pico_usb_reserved()?PC_USB:PC_READY);
    if (view.phase==PC_USB) pico_usb_open();
#else
    phase(PC_READY);
#endif
    ui_repaint();
}

static void close_panel(void)
{
    panel=false;
    if (resume_wait) transport(MAIN_RESUME);
    if (refresh) app_wifi_refresh();
    refresh=false;
    ui_repaint();
}

void pc_tick(void)
{
    if (!panel) return;
    song_link_tick();
    // app_do() cancels a pending load for every seek and volume change. A
    // slider from the PC waits for the open track instead (not on shutdown).
    bool deferred=(main_request==LINK_SEEK_TO || main_request==LINK_VOLUME_TO) &&
                  player_loading() && !stopping;
    if (main_request && !deferred)
    {
        transport(main_request);
        main_request=0;
    }
    if (resume_wait && !view.transfer && elapsed(resume_time,1)) transport(MAIN_RESUME);
    if (!worker && stopping) { close_panel(); return; }
    if (view.phase==PC_LIVE && !view.transfer && view.result>=0 && elapsed(rate_time,6))
    {
        view.result=-1;
        view.revision++;
    }
    if (view.phase==PC_LIVE && (keysHeld()&~KEY_LID)) last_action=(uint32_t)time(NULL);     // also in the drawer
    if (worker) app_activity();
}

void pc_shutdown(void)
{
    stopping=true;
    while (worker)
    {
        pc_tick();
        cothread_yield_irq(IRQ_VBLANK);
    }
}

void pc_input(uint32_t down, uint32_t rep)
{
    if (!panel || stopping) return;
    // This runs on every frame a key or the stylus is held. The panel is
    // repainted whole on a new revision, so count one only when what it
    // shows has changed: a revision per call redrew the screen for as long
    // as the stylus rested on it.
    unsigned choice0=view.choice, octet0=view.octet;
    uint32_t peer0=view.peer;
    bool invalid0=view.invalid_ip;
    if (down&KEY_TOUCH)
    {
        touchPosition point;
        touchRead(&point);
        if (point.py>=157)
        {
            if (point.px<83) down|=KEY_B;
            else if (point.px<166) down|=KEY_Y;
            else down|=KEY_A;
        }
#ifdef MUSIC_USB
        else if (view.phase==PC_USB) down|=pico_usb_touch(point.px,point.py);
#endif
        else if (view.phase==PC_SELECT) rep|=point.px<128?KEY_LEFT:KEY_RIGHT;
#ifdef MUSIC_USB
        else if (pc_desk_offered() && point.py>=PC_REMOTE_Y-4 && point.px>=PC_REMOTE_X-8 && point.px<PC_REMOTE_X+PC_REMOTE_W+8) down|=KEY_X;
#endif
        else if (view.phase==PC_MANUAL)
        {
            view.octet=point.px/64;
            rep|=point.py<82?KEY_UP:KEY_DOWN;
        }
    }
#ifdef MUSIC_USB
    // A USB session holds Slot-1 and the ARM7 timers. The panel stays until
    // it is released (B there asks for the release), and the radio never
    // starts meanwhile, including a retry.
    if (!worker && view.phase==PC_USB)
    {
        if (pico_usb_busy()) { pico_usb_input(down,rep); return; }
        if (down&KEY_B) { stopping=true; close_panel(); return; }
        if ((down&KEY_Y) && !pico_usb_reserved()) { phase(PC_READY); return; }
        pico_usb_input(down,rep);
        return;
    }
#endif
    if (down&KEY_B)
    {
        stopping=true;
        if (worker) phase(PC_ENDING);
        else close_panel();
        return;
    }
    if (!worker)
    {
#ifdef MUSIC_USB
        // Offered only where a DSpico answers. Other cartridges and
        // launches from the internal SD never see or reach the USB page.
        if ((down&KEY_Y) && pico_usb_present())
        {
            phase(PC_USB);
            pico_usb_open();
            return;
        }
#endif
        if (down&KEY_A) start();
        return;
    }
    if (view.phase==PC_SELECT)
    {
        if (rep&KEY_LEFT) view.choice=(view.choice+view.choices-1)%view.choices;
        else if (rep&KEY_RIGHT) view.choice=(view.choice+1)%view.choices;
        if (down&KEY_A) choose=true;
        if (view.choice!=choice0) view.revision++;
    }
    else if (view.phase==PC_DISCOVER || view.phase==PC_MANUAL)
    {
        if (down&KEY_Y)
        {
            manual=!manual;
            view.invalid_ip=false;
            phase(manual?PC_MANUAL:PC_DISCOVER);
        }
        if (!manual) return;
        if (rep&KEY_LEFT) view.octet=(view.octet+3)&3;
        if (rep&KEY_RIGHT) view.octet=(view.octet+1)&3;
        unsigned shift=(3-view.octet)*8;
        int step=rep&KEY_UP?1:rep&KEY_DOWN?-1:rep&KEY_L?-10:rep&KEY_R?10:0;
        unsigned value=((view.peer>>shift)+step)&255;
        view.peer=(view.peer&~(255u<<shift))|(value<<shift);
        view.invalid_ip=!media_lan(view.ip,mask,view.peer);
        if ((down&KEY_A) && !view.invalid_ip) direct=true;
        if (view.octet!=octet0 || view.peer!=peer0 || view.invalid_ip!=invalid0) view.revision++;
    }
    else if (view.phase==PC_LIVE)
    {
        if (view.transfer)
        {
            if (down&(KEY_X|KEY_A)) session.cancel=true;
        }
        else if (down&KEY_A) app_do(ACT_PLAY_PAUSE,0);
        else if (down&KEY_L) app_do(ACT_PREV,0);
        else if (down&KEY_R) app_do(ACT_NEXT,0);
        else if (down&KEY_Y) resume_take();
#ifdef MUSIC_USB
        else if ((down&KEY_X) && pc_desk_offered()) pc_desk_remote(true);
#endif
        last_action=(uint32_t)time(NULL);
    }
}
