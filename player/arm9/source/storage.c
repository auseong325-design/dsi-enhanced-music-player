#include "storage.h"
#include <errno.h>
#include <dirent.h>
#include <strings.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

#define HEADER 24
#define MAX_FILE (4 * 1024 * 1024)
#define MAX_STORE (MAX_FILE + 16) // DSQ2 private header only
static uint8_t io[8192] __attribute__((aligned(32)));
static uint32_t table[256];
static void (*pump_audio)(void);
void store_set_pump(void (*pump)(void)) { pump_audio = pump; }

uint32_t store_crc(uint32_t crc, const void *data, size_t n)
{
    if (!table[1])
        for (uint32_t i = 0; i < 256; i++)
        {
            uint32_t c = i;
            for (int k = 0; k < 8; k++)
                c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
    const uint8_t *p = data;
    crc = ~crc;
    while (n--)
        crc = table[(crc ^ *p++) & 255] ^ (crc >> 8);
    return ~crc;
}

static bool hex32(const uint8_t *p, uint32_t *v)
{
    *v = 0;
    for (int i = 0; i < 8; i++)
    {
        uint32_t c = p[i];
        if (c >= '0' && c <= '9') c -= '0';
        else if (c >= 'A' && c <= 'F') c -= 'A' - 10;
        else return false;
        *v = *v * 16 + c;
    }
    return true;
}

// A short read before the declared end is a hard error. Do not retry
// from a non-sector offset on a DLDI driver.
static bool io_error;
static size_t load_one(const char *path, void *out, size_t cap, bool legacy, uint32_t *checksum)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
    {
        if (errno != ENOENT) io_error = true;
        return 0;
    }
    off_t size = lseek(fd, 0, SEEK_END);
    size_t done = 0;
    uint32_t crc = 0, expected = 0;
    bool ok = size > 0 && size <= MAX_STORE + HEADER && lseek(fd, 0, SEEK_SET) == 0;
    if (size < 0 || (size > 0 && size <= MAX_STORE + HEADER && !ok)) io_error = true;
    bool plain = false;
    while (ok && size > 0)
    {
        ssize_t n = read(fd, io, sizeof(io));
        if (n != (size > (off_t)sizeof(io) ? (ssize_t)sizeof(io) : (ssize_t)size))
        {
            io_error = true;
            ok = false;
            break;
        }
        const uint8_t *p = io;
        size -= n;
        if (!done)
        {
            uint32_t len;
            if (n >= HEADER && !memcmp(io, "#DSM1 ", 6) && io[14] == ' ' && io[23] == '\n'
                && hex32(io + 6, &len) && hex32(io + 15, &expected)
                && len > 0 && len <= cap && len == (size_t)size + n - HEADER)
            {
                n -= HEADER;
                p += HEADER;
            }
            else if (legacy && !size && n >= 8 && (size_t)n <= cap && !memcmp(io, "volume=", 7)
                     && io[n - 1] == '\n' && !memchr(io, 0, n))
                plain = true;
            else
            {
                ok = false;
                break;
            }
        }
        crc = store_crc(crc, p, n);
        if (out) memcpy((uint8_t *)out + done, p, n);
        done += n;
        if (pump_audio) pump_audio();
    }
    if (close(fd) < 0) { io_error = true; ok = false; }
    if (!ok || (!plain && expected != crc)) return 0;
    if (checksum) *checksum = crc;
    return done;
}

static bool names(const char *path, char tmp[128], char bak[128])
{
    // Only internal files use store_save. Never rotate a playlist or an input file.
    if (!*path || strlen(path) > 123) return false;
    snprintf(tmp, 128, "%s.tmp", path);
    snprintf(bak, 128, "%s.bak", path);
    return true;
}

bool store_remove(const char *path)
{
    char tmp[128], bak[128];
    if (!names(path, tmp, bak)) return false;
    // The record itself goes last: until then a power cut leaves the newest one.
    bool ok = !unlink(bak) || errno == ENOENT;
    ok &= !unlink(tmp) || errno == ENOENT;
    ok &= !unlink(path) || errno == ENOENT;
    return ok;
}

size_t store_load(const char *path, void *data, size_t cap, bool legacy)
{
    char tmp[128], bak[128];
    if (!names(path, tmp, bak) || !data || !cap) return 0;
    size_t n = load_one(path, data, cap, legacy, NULL);
    if (!n) n = load_one(tmp, data, cap, false, NULL);
    if (!n) n = load_one(bak, data, cap, legacy, NULL);
    return n;
}

void *store_read(const char *path, size_t cap, size_t *size, uint32_t expected)
{
    char tmp[128], bak[128];
    if (!names(path, tmp, bak) || !size) return NULL;
    const char *paths[] = {path, tmp, bak};
    for (int i = 0; i < 3; i++)
    {
        struct stat st;
        if (stat(paths[i], &st) || !S_ISREG(st.st_mode) || st.st_size <= HEADER ||
            st.st_size > MAX_STORE + HEADER || (size_t)st.st_size - HEADER > cap) continue;
        size_t n = st.st_size - HEADER;
        void *data = malloc(n);
        if (!data) return NULL;
        uint32_t checksum;
        if (load_one(paths[i], data, n, false, &checksum) == n &&
            (!expected || checksum == expected))
        {
            *size = n;
            return data;
        }
        free(data);
    }
    return NULL;
}

int store_first_number(const char *directory, const char *prefix, const char *extension)
{
    // FAT directories are linear. Do not try O_EXCL once per existing file.
    DIR *dir = opendir(directory);
    if (!dir) return 0;
    size_t before = strlen(prefix), after = strlen(extension);
    unsigned entries = 0;
    memset(io, 0, (10000 + 7) / 8);
    struct dirent *e;
    while ((e = readdir(dir)))
    {
        if (pump_audio && !(++entries & 63)) pump_audio();
        const char *name = e->d_name;
        if (strlen(name) != before + 4 + after || strncasecmp(name, prefix, before) ||
            strcasecmp(name + before + 4, extension)) continue;
        unsigned value = 0;
        for (size_t j = before; j < before + 4; ++j)
        {
            if (name[j] < '0' || name[j] > '9') { value = 0; break; }
            value = 10 * value + (name[j] - '0');
        }
        io[value >> 3] |= 1u << (value & 7);
    }
    if (closedir(dir)) return 0;
    for (int n = 1; n <= 9999; ++n)
        if (!(io[n >> 3] & (1u << (n & 7)))) return n;
    return 0;
}

// All generators use the module's one aligned I/O buffer. The counting
// pass of a DSM1 file computes its header without allocating a second copy.
struct store_stream {
    int fd;
    size_t used, bytes, limit;
    uint32_t crc;
    bool measure, failed;
};

static bool flush_output(store_stream_t *s)
{
    if (s->fd >= 0 && write(s->fd, io, s->used) != (ssize_t)s->used)
    {
        s->failed = true;
        return false;
    }
    s->used = 0;
    if (pump_audio) pump_audio();
    return true;
}

bool store_append(store_stream_t *s, const void *data, size_t size)
{
    if (!s || s->failed) return false;
    if ((!data && size) || size > s->limit - s->bytes)
    {
        s->failed = true;
        return false;
    }
    const uint8_t *p = data;
    while (size)
    {
        size_t count = sizeof(io) - s->used;
        if (count > size) count = size;
        if (s->measure) s->crc = store_crc(s->crc, p, count);
        if (s->fd >= 0) memcpy(io + s->used, p, count);
        s->used += count;
        s->bytes += count;
        p += count;
        size -= count;
        if (s->used == sizeof(io) && !flush_output(s)) return false;
    }
    return true;
}

static bool verify_plain(const char *path, size_t len, uint32_t expected)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return false;
    struct stat st;
    bool ok = !fstat(fd, &st) && st.st_size == (off_t)len;
    uint32_t actual = 0;
    while (ok && len)
    {
        size_t n = len < sizeof(io) ? len : sizeof(io);
        ok = read(fd, io, sizeof(io)) == (ssize_t)n;
        if (!ok) break;
        actual = store_crc(actual, io, n);
        len -= n;
        if (pump_audio) pump_audio();
    }
    return close(fd) == 0 && ok && actual == expected;
}

// Never open a name that is already taken. libnds (BlocksDS 1.23 fat_open)
// honours O_EXCL only together with O_TRUNC, as FatFs FA_CREATE_NEW. Without
// O_TRUNC it is FA_OPEN_ALWAYS: an existing playlist opened and was written
// over in place. So look the name up first (FatFs matches any letter case
// and the 8.3 alias) and keep the exclusive flags as the second barrier.
// Only ENOENT means free: any other lookup error fails closed.
static int open_new(const char *path)
{
    struct stat st;
    if (!stat(path, &st)) { errno = EEXIST; return -1; }
    if (errno != ENOENT) return -1;
    return open(path, O_CREAT | O_EXCL | O_TRUNC | O_WRONLY, 0644);
}

static bool write_new(const char *path, store_generate_t generate, const void *context,
                      const store_stream_t *header)
{
    if (!path || !*path || !generate) { errno = EINVAL; return false; }
    int fd = open_new(path);
    if (fd < 0) return false;
    store_stream_t s = {.fd = fd, .limit = header ? header->bytes : MAX_FILE, .measure = !header};
    if (header)
        s.used = snprintf((char *)io, sizeof(io), "#DSM1 %08lX %08lX\n",
                          (unsigned long)header->bytes, (unsigned long)header->crc);
    bool ok = (!header || s.used == HEADER) && generate(&s, context) && !s.failed && s.bytes &&
              (!header || s.bytes == header->bytes) && (!s.used || flush_output(&s));
    if (close(fd) < 0) ok = false;
    if (ok && !header) ok = verify_plain(path, s.bytes, s.crc);
    if (!ok)
    {
        // We own this name: open_new found it free and created it. Only an
        // open collision may ask the caller to try a different export name.
        unlink(path);
        errno = EIO;
    }
    return ok;
}

bool store_create_generated(const char *path, store_generate_t generate, const void *context)
{
    return write_new(path, generate, context, NULL);
}

typedef struct {
    const void *prefix, *data;
    size_t first, len;
} record_t;

static bool generate_record(store_stream_t *s, const void *context)
{
    const record_t *r = context;
    return store_append(s, r->prefix, r->first) && store_append(s, r->data, r->len);
}

bool store_create(const char *path, const void *data, size_t len)
{
    if (!data || !len || len > MAX_FILE) { errno = EINVAL; return false; }
    record_t r = {NULL, data, 0, len};
    return store_create_generated(path, generate_record, &r);
}

static bool clear_file(const char *path)
{
    return unlink(path) == 0 || errno == ENOENT;
}

void *store_read_file(const char *path, size_t cap, size_t *size)
{
    struct stat st;
    if (stat(path, &st) || !S_ISREG(st.st_mode) || st.st_size < 0 || (size_t)st.st_size > cap) return NULL;
    size_t left = st.st_size, done = 0;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    uint8_t *data = malloc(left + 1);
    bool ok = data != NULL;
    while (ok && left)
    {
        size_t n = left < sizeof(io) ? left : sizeof(io);
        ok = read(fd, io, sizeof(io)) == (ssize_t)n;
        if (!ok) break;
        memcpy(data + done, io, n);
        done += n;
        left -= n;
        if (pump_audio) pump_audio();
    }
    if (close(fd) < 0) ok = false;
    if (!ok) { free(data); return NULL; }
    data[done] = 0;
    *size = done;
    return data;
}

enum { USER_PATH = 512 };

// The drawer's files. On a DSi this lives in its own memory: the main part is
// nearly full, and two names of 512 bytes are too much for a 7 KiB stack.
#ifdef MUSIC_NTR
#define USER_CODE
#define USER_DATA
#else
#define USER_CODE __attribute__((section(".twl.text.store"), noinline))
#define USER_DATA __attribute__((section(".twl.bss.store")))
#endif
static USER_DATA char fresh[USER_PATH], old[USER_PATH];

USER_CODE static bool user_names(const char *path)
{
    if (!path || !*path || strlen(path) > USER_PATH - 8) return false;
    snprintf(fresh, USER_PATH, "%s.dsnew", path);
    snprintf(old, USER_PATH, "%s.dsold", path);
    return true;
}

USER_CODE void store_recover(const char *path)
{
    struct stat st;
    if (!user_names(path)) return;
    bool kept = !stat(old, &st);
    if (!stat(path, &st))
    {
        // Before the exchange, or after it: the named file is complete.
        clear_file(fresh);
        if (kept) clear_file(old);
        return;
    }
    if (errno != ENOENT) return;
    // The old file moves away only once the new one has been read back.
    if (!stat(fresh, &st) && st.st_size > 0)
    {
        if (!rename(fresh, path) && kept) clear_file(old);
    }
    else if (kept) rename(old, path);
}

USER_CODE bool store_replace_generated(const char *path, store_generate_t generate, const void *context)
{
    if (!user_names(path)) { errno = EINVAL; return false; }
    store_recover(path);
    struct stat st;
    bool exists = !stat(path, &st);
    if (!exists && errno != ENOENT) return false;
    if (!clear_file(fresh) || !write_new(fresh, generate, context, NULL)) return false;
    if (exists && (!clear_file(old) || rename(path, old) < 0))
    {
        clear_file(fresh);
        errno = EIO;
        return false;
    }
    if (rename(fresh, path) < 0)
    {
        if (exists) rename(old, path);
        clear_file(fresh);
        errno = EIO;
        return false;
    }
    if (exists) clear_file(old);
    return true;
}

USER_CODE bool store_replace(const char *path, const void *data, size_t len)
{
    if (!data || !len || len > MAX_FILE) { errno = EINVAL; return false; }
    record_t r = {NULL, data, 0, len};
    return store_replace_generated(path, generate_record, &r);
}

USER_CODE size_t store_load_spare(const char *path, void *data, size_t cap) { return load_one(path, data, cap, false, NULL); }

USER_CODE bool store_save_spare(const char *path, const void *data, size_t len)
{
    if (!data || !len || len > MAX_FILE) { errno = EINVAL; return false; }
    const uint32_t crc = store_crc(0, data, len);
    int fd = open(path, O_CREAT | O_TRUNC | O_WRONLY, 0644);
    if (fd < 0) return false;
    store_stream_t s = {.fd = fd, .limit = len};
    s.used = snprintf((char *)io, sizeof(io), "#DSM1 %08lX %08lX\n", (unsigned long)len, (unsigned long)crc);
    bool ok = s.used == HEADER && store_append(&s, data, len) && (!s.used || flush_output(&s));
    if (close(fd) < 0) ok = false;
    if (!ok) { const int why = errno; unlink(path); errno = why; }     // a full card gets its room back
    return ok;
}

bool store_save(const char *path, const void *data, size_t len)
{
    return store_save_record(path, NULL, 0, data, len, 0, NULL);
}

static bool save_stream(const char *path, store_generate_t generate, const void *context,
                        uint32_t keep, uint32_t *receipt)
{
    char tmp[128], bak[128];
    store_stream_t h = {.fd = -1, .limit = MAX_STORE, .measure = true};
    if (!path || !names(path, tmp, bak) || !generate || !generate(&h, context) ||
        h.failed || !h.bytes || (receipt && !h.crc)) return false;
    io_error = false;
    uint32_t current = 0, staged = 0, previous = 0;
    bool valid = load_one(path, NULL, MAX_STORE, true, &current) != 0;
    if (io_error) return false;
    bool pending = (!valid || (keep && current != keep)) &&
                   load_one(tmp, NULL, MAX_STORE, false, &staged);
    if (io_error) return false;
    if (keep && current != keep)
    {
        // The last config can refer to a backup even after several failed
        // attempts to commit a newer queue. Never rotate that backup away.
        if (pending && staged == keep)
        {
            if (!clear_file(bak) || rename(tmp, bak) < 0) return false;
            pending = valid = false;
        }
        else if (load_one(bak, NULL, MAX_STORE, false, &previous) && previous == keep)
            pending = valid = false;
        if (io_error) return false;
    }
    if (!valid && pending)
    {
        if (!clear_file(path) || rename(tmp, path) < 0) return false;
        valid = true;
    }
    if (!clear_file(tmp) || !write_new(tmp, generate, context, &h)) return false;
    uint32_t checked = 0;
    if (load_one(tmp, NULL, h.bytes, false, &checked) != h.bytes || checked != h.crc)
    {
        // A generator must be stable across both passes.
        clear_file(tmp);
        return false;
    }
    if (valid)
    {
        if (!clear_file(bak) || rename(path, bak) < 0) return false;
    }
    else if (!clear_file(path))
        return false;
    if (rename(tmp, path) == 0)
    {
        if (receipt) *receipt = checked;
        return true;
    }
    if (valid) rename(bak, path);
    return false;
}

bool store_save_record(const char *path, const void *prefix, size_t first, const void *data,
                       size_t len, uint32_t keep, uint32_t *receipt)
{
    if (!data || !len || first > 64 || (first && !prefix) || len > MAX_STORE - first)
        return false;
    record_t r = {prefix, data, first, len};
    return save_stream(path, generate_record, &r, keep, receipt);
}

bool store_save_generated(const char *path, store_generate_t generate, const void *context)
{
    return save_stream(path, generate, context, 0, NULL);
}
