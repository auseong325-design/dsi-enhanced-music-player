#ifndef WIFI_TEST_BUS_H
#define WIFI_TEST_BUS_H
#include <stdint.h>
#define BUS_MAGIC 0x31544c57u
typedef struct {
    volatile uint32_t magic, outgoing, incoming, eof;
    uint8_t tx[4096], rx[4096];
} test_bus;
#endif
