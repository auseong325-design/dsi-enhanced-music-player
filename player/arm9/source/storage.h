// All filesystem transfers use aligned buffers. This module runs only on the main thread.
#ifndef MUSIC_STORAGE_H
#define MUSIC_STORAGE_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

void store_set_pump(void (*pump)(void));
uint32_t store_crc(uint32_t crc, const void *data, size_t n);
// The payload is preceded by an ASCII length + CRC header. Try the last
// committed copy, a fully written pending copy, then the previous one.
size_t store_load(const char *path, void *data, size_t cap, bool legacy_config);
// Optional expected CRC pairs application state with the matching backup.
void *store_read(const char *path, size_t cap, size_t *size, uint32_t expected);
// If a valid copy has this CRC, retain it until its referring config commits.
bool store_save_record(const char *path, const void *prefix, size_t first, const void *data,
                       size_t len, uint32_t keep, uint32_t *receipt);
bool store_save(const char *path, const void *data, size_t len);
// What can be made again at any time: one copy, written over where it is. One
// that a power cut has torn does not pass its CRC and is as good as none.
size_t store_load_spare(const char *path, void *data, size_t cap);
bool store_save_spare(const char *path, const void *data, size_t len);
// The record with its pending and its previous copy, for good.
bool store_remove(const char *path);     // false: something of it is still there
// A new plain file. A taken name is never opened: false with errno EEXIST.
// Every other failure leaves another errno and no file of this call.
bool store_create(const char *path, const void *data, size_t len);
// Locate the first free 4-digit suffix with one scan, then use O_EXCL.
int store_first_number(const char *directory, const char *prefix, const char *extension);
// A whole plain file in a new buffer with a zero behind it (free() it).
void *store_read_file(const char *path, size_t cap, size_t *size);
// Replace one of the user's own files. The new text is written beside it
// (.dsnew) and read back before the old file gives up its name (.dsold), so
// at every moment one of the two is complete. A new name is simply created.
bool store_replace(const char *path, const void *data, size_t len);
// After a power cut inside store_replace: finish it or take it back.
// Nothing happens, and nothing is written, for a file in order.
void store_recover(const char *path);
// No nested storage I/O from a generator. The callback is called once for
// a new plain file, twice (measure, write) for a recoverable DSM1 record.
typedef struct store_stream store_stream_t;
typedef bool (*store_generate_t)(store_stream_t *stream, const void *context);
bool store_append(store_stream_t *stream, const void *data, size_t size);
bool store_create_generated(const char *path, store_generate_t generate, const void *context);
bool store_replace_generated(const char *path, store_generate_t generate, const void *context);
bool store_save_generated(const char *path, store_generate_t generate, const void *context);
#endif
