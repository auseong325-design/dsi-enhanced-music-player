// TLS 1.2 client using the same Mbed TLS release on ARM9 and the host.
// Pairing is offline. No AP secret is handled by the application.
#include "link.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <mbedtls/constant_time.h>
#include <mbedtls/hmac_drbg.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/ssl.h>

typedef struct {
    mbedtls_ssl_context socket;
    mbedtls_ssl_config config;
    mbedtls_x509_crt anchor;
    mbedtls_hmac_drbg_context rng;
} link_tls;

static bool read_file(const char *path, uint8_t *dst, size_t capacity, size_t *bytes)
{
    int fd=open(path,O_RDONLY);
    if (fd<0) return false;
    struct stat st;
    bool ok=!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_size>0 &&
            (uint64_t)st.st_size<=capacity && read(fd,dst,st.st_size)==st.st_size;
    if (ok) *bytes=(size_t)st.st_size;
    return !close(fd) && ok;
}

bool link_pair(link_client *c, const char *root)
{
    char path[128];
    size_t n=0, len=strlen(root);
    c->fd=-1;
    c->der_size=0;
    if (!len || len>=sizeof(c->root) || root[len-1]!='/') return false;
    strcpy(c->root,root);
    snprintf(path,sizeof(path),"%s_dsimusic/wifi/pairing.dat",root);
    uint8_t digest[32];
    if (!read_file(path,c->pairing,sizeof(c->pairing),&n) || n<=68 ||
        memcmp(c->pairing,"DMW1",4) || mbedtls_sha256(c->pairing,n-32,digest,0) ||
        mbedtls_ct_memcmp(digest,c->pairing+n-32,32)) return false;
    c->der_size=n-68;
    return true;
}

bool link_beacon(const link_client *c, const uint8_t *packet, size_t n, const void *ip)
{
    uint8_t digest[32];
    return c->der_size && n==40 && !memcmp(packet,"DMA1",4) && !memcmp(packet+4,ip,4) &&
           !mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),c->pairing+4,32,packet,8,digest) &&
           !mbedtls_ct_memcmp(digest,packet+8,32);
}

// A separate PC-generated, 256-bit seed is never transmitted. Evolve and
// read back its fixed-size file *before* using even the first handshake byte.
// The clock and bus counter are personalization only, never the entropy source.
static bool seed(link_client *c, link_tls *t, uint32_t ticks, uint32_t rtc)
{
    char path[128];
    uint8_t *pool=c->data, *next=pool+64;
    snprintf(path,sizeof(path),"%s_dsimusic/wifi/random.dat",c->root);
    size_t n=0;
    if (!read_file(path,pool,32,&n) || n!=32) return false;
    unsigned any=0;
    for (int i=0;i<32;++i) any|=pool[i];
    if (!any) return false;
    link_put32(pool+32,ticks);
    link_put32(pool+36,rtc);
    if (mbedtls_hmac_drbg_seed_buf(&t->rng,mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),pool,40) ||
        mbedtls_hmac_drbg_random(&t->rng,next,32)) return false;
    int fd=open(path,O_WRONLY);
    if (fd<0) return false;
    bool wrote=write(fd,next,32)==32;
    return !close(fd) && wrote && read_file(path,pool,32,&n) && n==32 &&
           !mbedtls_ct_memcmp(pool,next,32);
}

// Retain the built-in certificate, name, usage and handshake checks and
// additionally require an exact match to the offline self-issued leaf.
static int pin(void *ctx, mbedtls_x509_crt *cert, int depth, uint32_t *flags)
{
    link_client *c=ctx;
    if (depth!=0 || cert->raw.len!=c->der_size ||
        mbedtls_ct_memcmp(cert->raw.p,c->pairing+36,c->der_size))
        *flags|=MBEDTLS_X509_BADCERT_NOT_TRUSTED;
    return 0;
}

static bool again(link_client *c, int rc)
{
    return (rc==MBEDTLS_ERR_SSL_WANT_READ || rc==MBEDTLS_ERR_SSL_WANT_WRITE) &&
           c->wait(c,rc==MBEDTLS_ERR_SSL_WANT_WRITE);
}

static bool exchange(link_client *c, link_tls *t, uint8_t *p, size_t n, bool write_bytes)
{
    while (n)
    {
        int rc=write_bytes ? mbedtls_ssl_write(&t->socket,p,n) : mbedtls_ssl_read(&t->socket,p,n);
        if (rc>0)
        {
            p+=rc;
            n-=(size_t)rc;
            c->activity(c);
        }
        else if (!again(c,rc)) return false;
    }
    return true;
}

static enum link_failure run(link_client *c, link_tls *t, uint32_t ticks, uint32_t rtc)
{
    c->phase(c,LINK_HANDSHAKE);
    if (!seed(c,t,ticks,rtc)) return LINK_RANDOM;
    mbedtls_platform_zeroize(c->data,96);
    if (mbedtls_x509_crt_parse_der(&t->anchor,c->pairing+36,c->der_size) ||
        mbedtls_ssl_config_defaults(&t->config,MBEDTLS_SSL_IS_CLIENT,
                                    MBEDTLS_SSL_TRANSPORT_STREAM,MBEDTLS_SSL_PRESET_DEFAULT))
        return LINK_NOT_PAIRED;
    mbedtls_ssl_conf_authmode(&t->config,MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&t->config,&t->anchor,NULL);
    mbedtls_ssl_conf_verify(&t->config,pin,c);
    mbedtls_ssl_conf_rng(&t->config,mbedtls_hmac_drbg_random,&t->rng);
    if (mbedtls_ssl_setup(&t->socket,&t->config) ||
        mbedtls_ssl_set_hostname(&t->socket,"dsi-music.local")) return LINK_MEMORY;
    mbedtls_ssl_set_bio(&t->socket,c->io,c->send,c->recv,NULL);
    int rc;
    while ((rc=mbedtls_ssl_handshake(&t->socket))!=0)
        if (!again(c,rc)) return LINK_TLS;
    if (mbedtls_ssl_get_verify_result(&t->socket)!=0) return LINK_TLS;
    c->phase(c,LINK_SIGNIN);
    if (!exchange(c,t,c->pairing,36,true) || !exchange(c,t,c->header,4,false) ||
        memcmp(c->header,"LINK",4)) return LINK_AUTH;
    c->phase(c,LINK_CONNECTED);
    for (;;)
    {
        if (!exchange(c,t,c->header,4,false)) return LINK_LOST;
        size_t n=c->header[2]|((unsigned)c->header[3]<<8);
        if (n>LINK_CHUNK || c->header[1]) return LINK_PROTOCOL;
        if (!exchange(c,t,c->data,n,false)) return LINK_LOST;
        size_t out;
        c->header[1]=link_request(c,c->header[0],n,&out);
        c->header[2]=(uint8_t)out;
        c->header[3]=(uint8_t)(out>>8);
        if (!exchange(c,t,c->packet+28,4+out,true)) return LINK_LOST;
    }
}

enum link_failure link_session(link_client *c, uint32_t ticks, uint32_t rtc)
{
    if (!c->der_size) return LINK_NOT_PAIRED;
    link_tls *t=calloc(1,sizeof(*t));
    if (!t) return LINK_MEMORY;
    mbedtls_hmac_drbg_init(&t->rng);
    mbedtls_ssl_init(&t->socket);
    mbedtls_ssl_config_init(&t->config);
    mbedtls_x509_crt_init(&t->anchor);
    enum link_failure result=run(c,t,ticks,rtc);
    link_clear(c,LINK_STOP);
    mbedtls_ssl_free(&t->socket);
    mbedtls_ssl_config_free(&t->config);
    mbedtls_x509_crt_free(&t->anchor);
    mbedtls_hmac_drbg_free(&t->rng);
    mbedtls_platform_zeroize(c->data,sizeof(c->data));
    free(t);
    return result;
}
