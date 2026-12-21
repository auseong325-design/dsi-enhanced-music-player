// Timing source for engine/profile.h (cpuStartTiming(0) runs in main()).
#include <nds.h>

#include "profile.h"

volatile unsigned int prof_acc[PROF_COUNT];
unsigned int prof_max_io, prof_max_decode, prof_max_ui, prof_window_ui;

unsigned int prof_ticks(void)
{
    return cpuGetTiming();
}
