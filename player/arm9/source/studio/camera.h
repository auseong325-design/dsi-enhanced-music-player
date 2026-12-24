// The cameras of the DSi: a view of 256 x 192 while the music plays, and
// pictures of 640 x 480. Nothing here waits: camera_tick() goes one step on,
// once a frame, and every step has a limit.
#ifndef STUDIO_CAMERA_H
#define STUDIO_CAMERA_H
#include <stdbool.h>
#include <stdint.h>

enum { CAMERA_W = 256, CAMERA_H = 192, PICTURE_W = 640, PICTURE_H = 480, PICTURE_BYTES = PICTURE_W * PICTURE_H * 2 };
enum { CAMERA_OFF, CAMERA_STARTS, CAMERA_LIVE, CAMERA_SHOOTS, CAMERA_FAILED };
enum { CAMERA_FINE, CAMERA_NO_DSI, CAMERA_LOCKED,   // no access to its registers
       CAMERA_SILENT,                               // the ARM7 does not answer
       CAMERA_BUS, CAMERA_WAITS, CAMERA_CHIP,       // detail: see camera_ipc.h
       CAMERA_NO_PICTURE, CAMERA_NO_MEMORY };

// Does this console have cameras that work? Tried once, up to three seconds;
// pump is called meanwhile. The answer is kept, the cameras are off again.
bool camera_there(void (*pump)(void));
int camera_known(void);             // 1 yes, 0 no, -1 not tried yet
bool camera_start(int which);       // 0 the inner one, 1 the outer one; also changes over
void camera_stop(void);             // gives power and memory back
int camera_tick(void);              // the state
int camera_state(void);
int camera_error(unsigned *detail);
int camera_which(void);
const uint16_t *camera_view(void);  // a new frame, or NULL. BGR555, good until the next call
// Takes a picture into PICTURE_BYTES of memory, 32-byte aligned: Y U Y V.
// The state is CAMERA_SHOOTS until it is there, then CAMERA_LIVE again.
bool camera_shoot(void *yuv);
bool camera_shot(void);             // the last picture is complete
#endif
