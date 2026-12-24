// A picture that another page wants drawn: the page fills this in, opens
// STUDIO_PAINT with "@job", and finds the result here when it is back.
#ifndef STUDIO_PAINT_H
#define STUDIO_PAINT_H
#include <stdbool.h>
#include <stdint.h>
#include "shell.h"

enum { JOB_NONE, JOB_PICTURE, JOB_STAMP, JOB_COVER, JOB_PAGE };
typedef struct {
    int kind, w, h, paper;
    uint16_t *layer[2];     // w * h each, from malloc, or NULL; JOB_PAGE gets them back
    bool changed;
    char path[128];         // JOB_STAMP: the file to replace, or empty
    bool (*done)(void);     // JOB_PAGE: the layers are back, keep them on the card
    void (*draft)(void);    // JOB_PAGE: the same, but only for the next time; or NULL
} paint_job_t;
extern paint_job_t paint_job;
void paint_job_free(void);
// A cover for the song that plays (or its whole folder), drawn by hand.
bool paint_cover(bool folder);
int paint_ink_icon(int ink);            // IC_T_* of an INK_*
#endif
