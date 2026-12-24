// The cameras of the DSi. The ARM9 powers them and takes the pictures with
// its NDMA; their registers hang on the ARM7's I2C bus. One order at a time,
// always answered: a wait that does not end comes back as an error with the
// step it happened in.
#ifndef MUSIC_CAMERA_IPC_H
#define MUSIC_CAMERA_IPC_H
#include <stdint.h>

#define CAMERA_FIFO_CHANNEL FIFO_USER_06    // value32 both ways: number << 24 | what << 16 | value

enum { CAM_OPEN = 1,        // sets both up and lets them sleep
       CAM_SELECT,          // value: 0 inner, 1 outer, 2 none
       CAM_MODE,            // value: 1 = 256 x 192, 2 = 640 x 480
       CAM_PEEK };          // value: camera << 15 | register; answered with what it holds
enum { CAM_OK, CAM_NO_ANSWER,       // the bus stays silent; value: camera << 15 | step
       CAM_NEVER_READY,             // a wait ran out; value: camera << 15 | step
       CAM_LOCKED,                  // no access to the bus
       CAM_UNKNOWN };

#define CAM_WORD(number, what, value) ((uint32_t)(number) << 24 | (uint32_t)(what) << 16 | ((value) & 0xffff))
enum { CAM_CHIP = 0x2280 };         // what register 0 of a DSi camera holds

#endif
