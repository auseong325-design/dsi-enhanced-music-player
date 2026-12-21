#include "music_queue.h"
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t count, bytes, first; } queue_plan_t;
_Static_assert(sizeof(music_slot_t) == 8 && offsetof(music_slot_t, order) == 4, "Rust Slot");
_Static_assert(sizeof(queue_plan_t) == 12, "Rust Plan");
_Static_assert(sizeof(bool) == 1 && offsetof(entry_t, dir) == sizeof(char *)
               && sizeof(entry_t) == 2 * sizeof(char *), "Rust Entry");

extern int32_t mq_build(const entry_t *, uint32_t, uint32_t, const char *,
                        queue_plan_t *, void *, uint32_t, uint32_t);

int music_queue_replace(music_queue_t *q, const browser_t *b, int selected, uint32_t seed)
{
    queue_plan_t plan;
    if (selected < 0 || selected >= b->count ||
        !mq_build(b->entries, b->count, selected, b->cwd, &plan, NULL, 0, seed))
        return -1;
    music_slot_t *slots = calloc(1, plan.bytes);
    if (!slots)
        return -1;
    if (!mq_build(b->entries, b->count, selected, b->cwd, &plan, slots, plan.bytes, seed))
    {
        free(slots);
        return -1;
    }
    free(q->slots);
    *q = (music_queue_t){slots, (const char *)(slots + plan.count), (int)plan.count, plan.bytes, NULL};
    return (int)plan.first;
}

void music_queue_path(const music_queue_t *q, int index, char path[512])
{
    // mq_build validated the combined length including the terminator.
    size_t prefix = strlen(q->text);
    memcpy(path, q->text, prefix);
    strcpy(path + prefix, q->text + q->slots[index].offset);
}
