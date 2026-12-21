// Injected only into a temporary test checkout. A memory mailbox carries
// real TLS records to the Windows listener through melonDS. Replace the
// AP and socket boundary, never the certificate, file or player code.
#include "test_bus.h"
static test_bus wifi_test_bus __attribute__((aligned(32),used));
static test_bus *bus(void) { return memUncached(&wifi_test_bus); }

static int fixture_count(void)
{
    static int count;
    if (!count)
    {
        char path[128];
        snprintf(path,sizeof(path),"%s_dsimusic/wifi/beacon.bin",config_root());
        count=access(path,F_OK)?6:5;
    }
    return count;
}

static int fixture_ap(int index, Wifi_AccessPoint *ap)
{
    memset(ap,0,sizeof(*ap));
    strcpy(ap->ssid,index==4?"DSi Test":index==5?"Other":"Excluded");
    ap->ssid_len=strlen(ap->ssid);
    ap->rssi=index==5?-17:-20-index;
    ap->flags=WFLAG_APDATA_ACTIVE|WFLAG_APDATA_COMPATIBLE;
    if (index!=3) ap->flags|=WFLAG_APDATA_CONFIG_IN_WFC;
    ap->group_crypt_type=index==2?AP_CRYPT_TKIP:AP_CRYPT_AES;
    ap->pair_crypt_type=AP_CRYPT_AES;
    ap->auth_type=AP_AUTH_PSK;
    ap->security_type=index==0?AP_SECURITY_OPEN:index==1?AP_SECURITY_WEP:AP_SECURITY_WPA2;
    return WIFI_RETURN_OK;
}

static struct in_addr fixture_ip(struct in_addr *subnet)
{
    subnet->s_addr=htonl(0xffffff00);
    return (struct in_addr){ .s_addr=htonl(0xc0a88902) };
}

static int fixture_beacon(void *data,struct sockaddr_in *source)
{
    if (fixture_count()==6) return -1;
    char path[128];
    snprintf(path,sizeof(path),"%s_dsimusic/wifi/beacon.bin",config_root());
    FILE *file=fopen(path,"rb");
    if (!file) return -1;
    int n=fread(data,1,40,file);
    fclose(file);
    source->sin_addr.s_addr=htonl(0xc0a88901);
    return n;
}

static int fixture_connect(const struct sockaddr_in *address)
{
    if (ntohl(address->sin_addr.s_addr)!=0xc0a88901 || ntohs(address->sin_port)!=LINK_PORT) return -1;
    DC_FlushRange(&wifi_test_bus,sizeof(wifi_test_bus));
    bus()->magic=BUS_MAGIC;
    return 0;
}

static int fixture_send(const void *p,size_t bytes)
{
    test_bus *b=bus();
    if (b->eof) return 0;
    if (b->outgoing) { errno=EWOULDBLOCK; return -1; }
    if (bytes>sizeof(b->tx)) bytes=sizeof(b->tx);
    memcpy(b->tx,p,bytes);
    __asm__ volatile("" ::: "memory");
    b->outgoing=bytes;
    return (int)bytes;
}

static int fixture_recv(void *p,size_t bytes)
{
    test_bus *b=bus();
    unsigned n=b->incoming;
    if (!n)
    {
        if (b->eof) return 0;
        errno=EWOULDBLOCK;
        return -1;
    }
    if (bytes>n) bytes=n;
    memcpy(p,b->rx,bytes);
    if (bytes<n) memmove(b->rx,b->rx+bytes,n-bytes);
    __asm__ volatile("" ::: "memory");
    b->incoming=n-bytes;
    return (int)bytes;
}

static int fixture_poll(struct pollfd *events)
{
    cothread_yield_irq(IRQ_VBLANK);
    events->revents=events->events;
    return 1;
}

#define Wifi_GetData(...) 1
#define Wifi_GetNumAP() fixture_count()
#define Wifi_GetAPData fixture_ap
#define Wifi_ConnectWfcAP(ap) strcmp((ap)->ssid,"DSi Test")
#define Wifi_AssocStatus() ASSOCSTATUS_ASSOCIATED
#define Wifi_GetIPInfo(gateway,mask,d1,d2) fixture_ip(mask)
#define socket(domain,type,protocol) ((type)==SOCK_STREAM?10:11)
#define ioctl(...) 0
#define bind(...) 0
#define connect(fd,addr,n) fixture_connect((const struct sockaddr_in *)(addr))
#define closesocket(fd) ((void)0)
#define poll(events,n,ms) fixture_poll(events)
#define recv(fd,data,n,flags) fixture_recv(data,n)
#define send(fd,data,n,flags) fixture_send(data,n)
#define recvfrom(fd,p,n,flags,source,len) fixture_beacon(p,(struct sockaddr_in *)(source))
