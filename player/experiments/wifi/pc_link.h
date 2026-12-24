#ifndef MUSIC_PC_LINK_H
#define MUSIC_PC_LINK_H
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    PC_READY, PC_STARTING, PC_SEARCH, PC_SELECT, PC_JOIN, PC_DHCP, PC_DISCOVER,
    PC_MANUAL, PC_CALL, PC_TLS, PC_SIGNIN, PC_LIVE, PC_ENDING,
    PC_NO_CARD, PC_NO_RADIO, PC_NO_SAVED, PC_NO_AP, PC_NO_JOIN, PC_NO_IP,
    PC_NO_LAN, PC_NO_SERVER, PC_NO_TCP, PC_NO_TLS, PC_NO_TOKEN, PC_NO_SEED,
    PC_CLOSED, PC_NO_RAM, PC_IDLE, PC_USB
} pc_phase;

typedef struct {
    pc_phase phase;
    unsigned choice, choices, octet;
    char ssid[33], filename[241];
    uint32_t ip, peer, done, size, rate, revision;
    bool transfer, receiving, invalid_ip;
    int result; // -1 before first transfer
} pc_view;

// The button on the page of a connected PC that opens its remote control.
enum { PC_REMOTE_X=68, PC_REMOTE_Y=130, PC_REMOTE_W=120 };
const pc_view *pc_status(void);
bool pc_visible(void);
bool pc_waiting(void);
bool pc_transferring(void);
void pc_open(void);
void pc_input(uint32_t down, uint32_t repeat);
void pc_tick(void);
void pc_shutdown(void);
void app_wifi_refresh(void);
int app_wifi_volume(void);
#endif
