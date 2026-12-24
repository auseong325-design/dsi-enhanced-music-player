// The list of notes on songs that the player keeps.
#include "ds.h"
#include <stdlib.h>
#include <string.h>
#include "../../arm9/source/studio/shell.h"
#include "module.h"
#include "pins.h"

static bool counts(const note_rec_t *r) { return r->pin == PIN_SONG && !(r->flags & NOTE_TRASHED); }

drawer_pins_t *pins_make(void)
{
    if (!notes_ready()) return NULL;
    int n = 0;
    size_t text = 0;
    for (int i = 0; i < notes_count() && n < DRAWER_PINS; i++)
        if (counts(notes_at(i))) { n++; text += strlen(notes_name(notes_at(i))) + 1; }
    drawer_pins_t *p = malloc(sizeof(*p) + n * sizeof(p->pin[0]) + text);
    if (!p) return NULL;
    char *names = (char *)(p->pin + n), *t = names;
    *p = (drawer_pins_t){.show = sp.note_show, .names = names};
    for (int i = 0; i < notes_count() && p->count < n; i++)
    {
        const note_rec_t *r = notes_at(i);
        if (!counts(r)) continue;
        p->pin[p->count++] = (drawer_pin_t){r->song, r->tag, r->at, (uint16_t)(t - names), r->color};
        strcpy(t, notes_name(r));
        t += strlen(t) + 1;
    }
    return p;
}
