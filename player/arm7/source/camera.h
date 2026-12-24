#ifndef ARM7_CAMERA_H
#define ARM7_CAMERA_H
void camera_init(void);
void camera_frame(void);    // from the VBlank handler: time for the limits
void camera_step(void);     // from the main loop, at least once a frame
void camera_halt(void);     // the light off, the cameras asleep
#endif
