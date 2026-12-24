// How a picture came to be: every stroke in order, so that it can be drawn
// again. What was undone is not in it. A few bytes a point; goes into the
// PNG file next to the layers.
#ifndef STUDIO_TRAIL_H
#define STUDIO_TRAIL_H

#include "canvas.h"

// Drawings start on an empty sheet, or go on from a trail read from a file.
typedef struct {
    uint8_t *data;
    uint32_t cap, at, end;      // at: what is on the sheet, end: with what can be redone
    uint32_t start;             // of the open step
    int missed, missed_redo;    // steps that found no room, on top of the others
    bool open, bad, stroke;
    int x, y;                   // the last point
    canvas_step_t held;         // a picture being placed: written when it stays
} trail_t;

// data: cap bytes, kept by the caller. used: bytes of an earlier trail there.
void trail_start(trail_t *t, canvas_t *c, void *data, uint32_t cap, uint32_t used);

typedef struct {
    const uint8_t *data;
    uint32_t size, at, step_end;
    uint32_t cost, total;       // so far and in all, about one per point
    int x, y;                   // the pen, Q4 pixels
    bool down;
    pen_t pen;                  // in use now, or last; ink INK_COUNT: a fill
    int step, steps;            // begun so far, and all
    uint16_t line[1024];
} replay_t;

// False if the trail is empty or damaged. Changes nothing on a sheet.
bool replay_open(replay_t *r, const void *data, uint32_t size);
void replay_rewind(replay_t *r);
// Draws on until about cost more is done; c starts as an empty sheet of the
// same size, NULL draws nothing. False at the end.
bool replay_run(replay_t *r, canvas_t *c, uint32_t cost, void (*pump)(void));

#endif
