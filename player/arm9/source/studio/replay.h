// A drawing drawn again, stroke by stroke. Opened with a picture's path, or
// with NULL for the sheet the paint page holds.
#ifndef STUDIO_REPLAY_H
#define STUDIO_REPLAY_H
#include "shell.h"
#include "../../../studio.twl/canvas.h"

typedef struct {
    const canvas_t *cv;         // NULL = nothing to show
    const uint8_t *trail;
    uint32_t bytes;
    const note_t *note;
} replay_from_t;
extern replay_from_t replay_from;
#endif
