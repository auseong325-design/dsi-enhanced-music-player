#ifndef WIFI_TEST_BUS_H
#define WIFI_TEST_BUS_H
#include <stdint.h>
#define BUS_MAGIC 0x31544c57u
typedef struct {
    volatile uint32_t magic, outgoing, incoming, eof;
    uint8_t tx[4096], rx[4096];
    // Bytes from malloc now and at most, and the largest block that could be
    // had, at its smallest.
    volatile uint32_t used, most, block;
    // The song of the PC: what is known here (words, picture and place), the
    // longest turn of LINK_SONG in ticks of the bus, turns, and bytes from
    // malloc when the last connection began. say: a key, see song.h.
    volatile uint32_t known, picture, lines, place, turn, turns, before, say, value;
    // Seconds until an unused link closes, 0: as always.
    volatile uint32_t idle;
    // The page of the remote control: 1 when it is open, and the mode of the
    // player (app.h) in the bits above.
    volatile uint32_t page;
} test_bus;
#endif
