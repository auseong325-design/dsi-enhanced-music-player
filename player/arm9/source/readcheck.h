#ifndef READCHECK_H__
#define READCHECK_H__
#include <stdbool.h>
#include <stdint.h>
typedef enum { READ_NONE, READ_OK, READ_CRC_ERROR, READ_IO_ERROR } read_state_t;
typedef struct {
    uint32_t kib_s, p95_ms, max_us, crc;
    read_state_t state;
} read_result_t;
typedef struct {
    read_result_t rows[4];
    uint32_t bytes, reference;
    bool pc, ok, cancelled, no_memory;
} read_report_t;
// Callback returns false to cancel before the next aligned read.
typedef bool (*readcheck_progress)(int pass, uint32_t done, uint32_t total);
bool readcheck_run(const char *path, read_report_t *report, readcheck_progress progress);
void readcheck_format(const read_report_t *report, char *out, int len);
#endif
