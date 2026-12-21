// Coarse CPU profiling of the decode path (ARM9 only; no-ops elsewhere).
// PROF_START() opens a timing span in the current function; each
// PROF_MARK(i) adds the time since the previous mark to prof_acc[i]. The UI
// turns the totals into percentages once per second.
#ifndef PROFILE_H__
#define PROFILE_H__

enum {
    PROF_MP3_HEADER,     // Frame header, side info, bit reservoir copy
    PROF_MP3_SCALEFACT,
    PROF_MP3_HUFFMAN,
    PROF_MP3_DEQUANT,    // Dequantize + stereo processing
    PROF_MP3_IMDCT,      // Alias reduction, IMDCT, overlap-add
    PROF_MP3_SUBBAND,    // FDCT32 + polyphase synthesis
    PROF_IO,             // read() from storage
    PROF_DECODE,         // Whole decoder_read() call (all of the above + glue)
    PROF_SRC_PULL,       // resampler_pull: filter + dither + quantize
    PROF_SRC_PUSH,       // resampler_push: input packing
    PROF_FIFO,           // audio_fifo_write: copy + cache flush
    PROF_COUNT
};

extern unsigned int prof_max_io, prof_max_decode, prof_max_ui, prof_window_ui;
#ifdef __NDS__
extern volatile unsigned int prof_acc[PROF_COUNT];
// Main thread only. The compiler eliminates the peak check in other spans.
static inline void prof_peak(unsigned int *peak, unsigned int elapsed)
{
    if (elapsed > *peak)
        *peak = elapsed;
}
unsigned int prof_ticks(void);
#define PROF_START() unsigned int prof_t_ = prof_ticks()
#define PROF_MARK(i) \
    do { unsigned int n_ = prof_ticks(), dt_ = n_ - prof_t_; \
         prof_acc[i] += dt_; prof_t_ = n_; \
         if ((i) == PROF_IO) prof_peak(&prof_max_io, dt_); \
         if ((i) == PROF_DECODE) prof_peak(&prof_max_decode, dt_); \
    } while (0)
#else
#define PROF_START() do { } while (0)
#define PROF_MARK(i) do { } while (0)
#endif

#endif // PROFILE_H__
