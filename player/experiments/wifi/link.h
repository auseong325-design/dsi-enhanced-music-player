// DSi Music Link v1. One instance, one outstanding request. No allocation
// per block. The TLS connection and file handle live in the worker only.
#ifndef MUSIC_LINK_H
#define MUSIC_LINK_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <dirent.h>
#include <mbedtls/sha256.h>

#define LINK_PORT 47731
#define LINK_CHUNK (31u * 512u)
#define LINK_PATH 460
#define LINK_NAME 240
#define LINK_FULL 544
#define LINK_DER 1536

enum link_op { LINK_INFO=1, LINK_LIST, LINK_MORE, LINK_CONTROL, LINK_PUT,
               LINK_SEND, LINK_FINISH, LINK_GET, LINK_READ, LINK_DIGEST, LINK_CANCEL, LINK_PLAY, LINK_ENQUEUE,
               LINK_THEME };
// LINK_CONTROL commands 11 and 12 carry a 4-byte value. Older players
// answer LINK_INVALID and the PC falls back to the relative commands.
enum { LINK_SEEK_TO=11, LINK_VOLUME_TO=12, LINK_VOLUME_MUTE=-41 };
#define LINK_SEEK_MAX (24u*3600u*1000u)
enum link_result { LINK_OK, LINK_AGAIN, LINK_INVALID, LINK_REJECTED, LINK_DISK,
                   LINK_EXISTS, LINK_MISMATCH, LINK_STOP, LINK_SPACE, LINK_EMPTY };
enum link_phase { LINK_HANDSHAKE, LINK_SIGNIN, LINK_CONNECTED };
enum link_failure { LINK_ENDED, LINK_NOT_PAIRED, LINK_RANDOM, LINK_TLS,
                    LINK_AUTH, LINK_LOST, LINK_PROTOCOL, LINK_MEMORY };

typedef struct link_client {
    char root[64]; // With trailing slash
    uint8_t pairing[68+LINK_DER];
    size_t der_size;
    int fd;
    bool writing, cancel, dirty;
    uint32_t total, done;
    DIR *dir;
    char listing[LINK_FULL], temp[LINK_FULL], final[LINK_FULL];
    mbedtls_sha256_context sha;
    // Implemented by the player, replaced with a deterministic fixture on host.
    int (*send)(void *ctx, const unsigned char *p, size_t len);
    int (*recv)(void *ctx, unsigned char *p, size_t len);
    void *io;
    bool (*wait)(struct link_client *c, bool writing);
    void (*phase)(struct link_client *c, enum link_phase phase);
    void (*activity)(struct link_client *c);
    bool (*listing_slice)(void);
    size_t (*info)(struct link_client *c);
    bool (*control)(struct link_client *c, unsigned command);
    bool (*track)(struct link_client *c, bool play);
    // An empty request reads the active pack. A non-empty ID selects an
    // installed pack on the main thread. Neither direction transfers files.
    size_t (*theme)(struct link_client *c);
    void (*transfer)(struct link_client *c, bool start, enum link_result result);
    // The SD buffer starts on a 32-byte line. A complete response fits
    // in a single TLS record without a second copy or a short header write.
    union {
        struct { uint8_t pad[28], header[4], data[LINK_CHUNK+1]; };
        _Alignas(32) uint8_t packet[32+LINK_CHUNK+1];
    };
} link_client;

static inline uint32_t link_u32(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}
static inline void link_put32(uint8_t *p, uint32_t x)
{
    p[0]=x; p[1]=x>>8; p[2]=x>>16; p[3]=x>>24;
}

bool link_pair(link_client *c, const char *root);
bool link_beacon(const link_client *c, const uint8_t *packet, size_t n, const void *ip);
enum link_failure link_session(link_client *c, uint32_t ticks, uint32_t rtc);
enum link_result link_request(link_client *c, unsigned op, size_t n, size_t *out);
void link_clear(link_client *c, enum link_result reason);
bool link_name(const char *name);
#endif
