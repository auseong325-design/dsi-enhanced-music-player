// Timer, stopwatch and alarm (desk_time.twl.c). While the drawer is closed
// their state waits in the player's memory, which also looks at the time.
#include "ds.h"
#include "../../arm9/source/studio/desk_time.twl.c"
#include "module.h"

typedef struct {
    uint64_t ticks, nap_until;
    typeof(timer) timer;
    typeof(watch) watch;
    uint32_t alarm_seen;
    uint8_t naps;
} away_t;
_Static_assert(sizeof(away_t) <= sizeof(((host_away_t *)0)->room), "module.h: room");

void clock_leave(host_away_t *a)
{
    away_t s;
    memset(a, 0, sizeof(*a));
    memset(&s, 0, sizeof(s));
    const uint64_t t = desk_ms();
    alarm_load();
    alarm_store();
    s.ticks = ticks;
    s.nap_until = nap_until;
    s.timer = timer;
    s.watch = watch;
    s.alarm_seen = alarm_seen;
    s.naps = ringing.naps;
    memcpy(a->room, &s, sizeof(s));
    a->kept = true;
    a->due = timer.on || nap_until;
    uint64_t end = timer.on ? timer.end : nap_until;
    if (timer.on && nap_until && nap_until < end) end = nap_until;
    a->left_ms = a->due && end > t ? (uint32_t)(end - t) : 0;
    a->alarm = wake.on;
    a->minute = wake.hour * 60 + wake.minute;
    a->days = wake.days;
}

// away_ms: since clock_leave(). True if something rings now.
bool clock_come(const host_away_t *a, uint32_t away_ms, bool alarm_due)
{
    if (a->kept)
    {
        away_t s;
        memcpy(&s, a->room, sizeof(s));
        ticks = s.ticks + (uint64_t)away_ms * BUS_CLOCK / 1000;
        nap_until = s.nap_until;
        timer = s.timer;
        watch = s.watch;
        alarm_seen = s.alarm_seen;
        ringing.naps = s.naps;
    }
    else ticks = BUS_CLOCK;     // desk_beat() looks once a second
    desk_ms();
    const uint32_t minute = clock_minutes();
    if (alarm_due && minute) alarm_seen = minute - 1;
    else if (alarm_seen && minute > alarm_seen) alarm_seen = minute;    // the player looked meanwhile
    return desk_tick();
}
