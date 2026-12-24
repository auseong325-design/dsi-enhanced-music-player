#ifndef NTR_DRAWER_PORT_H
#define NTR_DRAWER_PORT_H
#include <stdbool.h>
#include <stdint.h>
bool port_rows(int s, int *y0, int *y1);    // rows drawn since the last call
void port_row(int s, int x, int y, int w, int h);
void port_theme(void);                      // the player's theme changed, or the drawer opened
void port_model(void);                      // the player as of this frame
#endif
