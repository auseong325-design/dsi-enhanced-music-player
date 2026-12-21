#pragma once
typedef struct { unsigned long ioType; } DISC_INTERFACE;
typedef struct { char friendlyName[48]; DISC_INTERFACE ioInterface; } DLDI_INTERFACE;
extern const DLDI_INTERFACE *io_dldi_data;
