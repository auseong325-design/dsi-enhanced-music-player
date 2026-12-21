#pragma once
#include <nds.h>
typedef struct {
    unsigned long ioType, features;
    bool (*startup)(void);
    bool (*isInserted)(void);
    bool (*readSectors)(sec_t sector, sec_t count, void *buffer);
    bool (*writeSectors)(sec_t sector, sec_t count, const void *buffer);
    bool (*clearStatus)(void);
    bool (*shutdown)(void);
} DISC_INTERFACE;
typedef struct { char friendlyName[48]; DISC_INTERFACE ioInterface; } DLDI_INTERFACE;
extern const DLDI_INTERFACE *io_dldi_data;
