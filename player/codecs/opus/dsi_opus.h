// Decoder-only ARM9 build. The caller owns the bounded scratch arena.
#define OPUS_BUILD 1
#define FIXED_POINT 1
#define DISABLE_FLOAT_API 1
#define DISABLE_DEBUG_FLOAT 1
#define ENABLE_HARDENING 1
#define NONTHREADSAFE_PSEUDOSTACK 1
#define OVERRIDE_celt_fatal 1
// dsi_mdct.c
#define OVERRIDE_clt_mdct_backward 1
#define HAVE_STDINT_H 1
#define HAVE_LRINT 1
#define HAVE_LRINTF 1
#define PACKAGE_VERSION "1.6.1"
#ifdef __ARM_ARCH_5TE__
// Use the upstream exact small-divisor table on the ARM9.
#define USE_SMALL_DIV_TABLE
#define OPUS_ARM_INLINE_ASM 1
#define OPUS_ARM_INLINE_EDSP 1
#endif
