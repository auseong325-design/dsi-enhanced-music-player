// A picture from the camera for any page.
//
// 1. Without a page of its own (a toy, a 3D scene): snap_quick_*
//
//      snap_quick_open(SNAP_LAST);             // the camera warms up, about a second
//      ... every frame:
//      switch (snap_quick_tick()) { ... }      // SNAP_*; never waits, except while it saves
//      const uint16_t *v = snap_quick_view();  // for a viewfinder, or not used at all
//      ... the shutter:
//      snap_quick_shoot(FILM_NONE, done);      // clicks, takes 640 x 480, saves a photo note
//      ... when it is put away, and in the page's close():
//      snap_quick_close();
//
//    A press before the camera is ready is kept until it is. done() comes
//    from inside snap_quick_tick(), once for each true of snap_quick_shoot():
//    with the file below Drawer/, or with NULL if there is no picture.
//    Writing the JPEG takes about a second; pump() keeps the music going, the
//    screens stand still. The camera sleeps while the lid is closed or the
//    screens are off, and wakes by itself. Memory: 192 KB for the view and
//    614 KB for the picture, 250 KB more while it saves; without that much
//    the picture is taken from the view, 256 x 192.
//
// 2. With the viewfinder of the drawer: ask_photo(). Works like ask_text():
//    the page stays open with all its memory, the answer arrives when it is
//    back on screen. Its title(), action() and inside() are lost, as after
//    open(): set them in every draw, or again in the answer.
//
// Only one of the two at a time.
#ifndef STUDIO_SNAP_H
#define STUDIO_SNAP_H
#include <stdbool.h>
#include <stdint.h>
#include "camera.h"
#include "shell.h"
#include "../../../studio.twl/photo.h"

enum { SNAP_INNER, SNAP_OUTER, SNAP_LAST };         // as camera_start(); SNAP_LAST: the side used last, on any page
enum { SNAP_OFF, SNAP_STARTS, SNAP_READY, SNAP_TAKES, SNAP_ASLEEP, SNAP_FAILED };

// ---- 1. No page
typedef void (*snap_saved_t)(const char *file);     // below Drawer/, or NULL
bool snap_quick_open(int side);                     // false: no camera; snap_failed() says why
int snap_quick_tick(void);                          // once a frame
int snap_quick_side(int side);                      // changes over; -1 only asks. The side in use
const uint16_t *snap_quick_view(void);              // a new view of 256 x 192, BGR555, or NULL. Good until the next tick
bool snap_quick_shoot(int film, snap_saved_t done); // film: FILM_* of photo.h, into the JPEG. false: one is being taken
void snap_quick_close(void);                        // also when it never opened; done() is not called any more
const char *snap_failed(void);                      // the words for a camera that does not work

// ---- 2. The viewfinder
typedef struct {
    const char *title;      // what the picture is for
    int w, h;               // the size of the answer, up to 640 x 480. Its shape is shown in the view
    bool keep;              // offers to save the picture of 640 x 480 as well
} snap_want_t;
// The answer: w x h pixels, BGR555 with bit 15 set, yours to free(). NULL = B, or no camera.
typedef void (*snap_done_t)(uint16_t *px);
bool ask_photo(const snap_want_t *want, snap_done_t done);  // false: no memory (says so), and no answer

// ---- 3. Parts, for pages with a view of their own (the booth, the flipbook)
// The side for camera_start() that every page shares: sp.cam_side, where 0 is
// the outer one. change: the other one from now on.
int snap_side(bool change);
// Sounds of the shutter and the timer. False: no memory. A second open is fine.
bool snap_sounds(bool on);
void snap_click(void);
void snap_beep(void);
// The number of the timer in the middle of w x h pixels.
void snap_digit(int n, uint16_t *px, int w, int h);
// Calls camera_stop() when the lid closes or the screens go off, and
// camera_start(side) after that. 0 = go on, 1 = asleep, 2 = just started
// again. Once a frame, before camera_tick(). snap_sounds() makes it forget.
int snap_sleeps(int side);
// Lines for thirds inside a part of 192 x 144 pixels, and the rest darker.
void snap_frame(uint16_t *px, const slot_t *part, bool grid);
// 640 x 480 Y U Y V (or any w and h that photo_jpeg takes) as a photo note in
// the drawer. file: NOTE_PATH bytes, or NULL. False: errno as store_replace().
bool snap_keep(const uint8_t *yuv, int w, int h, char *file);
bool snap_write(const char *path, const uint8_t *yuv, int w, int h);    // the JPEG alone, to a full path
// The picture as a print to stick somewhere: a white border and a strip of
// tape above it, clear around that. From malloc; NULL: no memory.
enum { PRINT_MORE_W = 8, PRINT_MORE_H = 12 };       // larger than the picture by this
uint16_t *snap_print(const uint16_t *px, int w, int h);
void print_draw(int screen, const uint16_t *print, int w, int h, int x, int y);     // w, h of the print

#endif
