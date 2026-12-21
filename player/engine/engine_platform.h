// Platform glue so the engine builds both for the DSi ARM9 and for host tests.
#ifndef ENGINE_PLATFORM_H__
#define ENGINE_PLATFORM_H__

#ifdef __NDS__
#include <nds/ndstypes.h>
// Inner loops run from ITCM: no instruction cache misses, single-cycle fetch.
#define ENGINE_HOT ITCM_CODE
// Hot read-only tables copied into ITCM (single-cycle loads, never cached out).
#define ENGINE_FAST_DATA ITCM_DATA
#else
#define ENGINE_HOT
#define ENGINE_FAST_DATA
#endif

#endif // ENGINE_PLATFORM_H__
