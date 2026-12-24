// dr_flac implementation unit: scalar code only (the ARM9 has no SIMD), no
// Ogg, no stdio wrappers (the player supplies its own I/O callbacks).
// CRC checking stays enabled so corrupted frames are detected.
#include "decoder.h"
// Count frames dr_flac drops on a CRC mismatch (it skips them silently).
#define DRFLAC_ON_CORRUPT_FRAME() (decoder_bad_frames++)
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_SIMD
#define DR_FLAC_NO_OGG
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_WCHAR
#include "flac_config.h"
#include "../formats.twl/alac/mix.h"

// The input moved to the start of a frame somewhere else in the stream.
void flac_restart(drflac *f, uint64_t frame)
{
    drflac__reset_cache(&f->bs);
    memset(&f->currentFLACFrame, 0, sizeof(f->currentFLACFrame));
    f->currentPCMFrame = frame;
}

int flac_mixed(drflac *f, uint32_t mask, int32_t *out, int max)
{
    // FLAC names the speakers of seven channels differently from the others.
    static mix_t mix;
    static uint32_t made;
    enum { PART = 16 };
    int32_t pcm[PART * MIX_MAX];
    unsigned channels = f->channels;
    if (!mask && channels == 7) mask = 0x70f;
    if (made != (mask << 4 | channels))
    {
        mix_setup(&mix, channels, mask);
        made = mask << 4 | channels;
    }
    int done = 0;
    while (done < max)
    {
        int n = drflac_read_pcm_frames_s32(f, max - done < PART ? max - done : PART, (drflac_int32 *)pcm);
        if (n <= 0) break;
        for (int i = 0; i < n; i++) mix_frame(&mix, pcm + i * channels, channels, out + 2 * (done + i));
        done += n;
    }
    return done;
}
