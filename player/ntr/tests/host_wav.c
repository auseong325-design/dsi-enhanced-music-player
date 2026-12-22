// A memory-backed RIFF file exercises both output paths and invalid inputs.
#include <assert.h>
#include <string.h>
#include "decoder.h"

extern const decoder_ops_t wav_ops;
static uint8_t file[128];

size_t dio_read(decoder_t *d, void *out, size_t n)
{
    size_t remain = d->file_size - d->io_pos;
    if (n > remain) n = remain;
    memcpy(out, file + d->io_pos, n);
    d->io_pos += n;
    return n;
}

int dio_seek(decoder_t *d, long pos, int whence)
{
    assert(whence == SEEK_SET);
    if (pos < 0 || pos > d->file_size) return -1;
    d->io_pos = pos;
    return 0;
}

long dio_tell(decoder_t *d) { return d->io_pos; }

static void put(unsigned offset, uint32_t n, unsigned bytes)
{
    for (unsigned i = 0; i < bytes; i++) file[offset+i] = n >> (8*i);
}

static decoder_t make(unsigned bytes, unsigned channels)
{
    unsigned size = 54 + bytes*4;
    memset(file, 0, sizeof(file));
    memcpy(file, "RIFF", 4);
    put(4, size-8, 4);
    memcpy(file+8, "WAVEJUNK", 8);
    put(16, 1, 4); // odd chunk with a pad byte
    memcpy(file+22, "fmt ", 4);
    put(26, 16, 4);
    put(30, 1, 2);
    put(32, channels, 2);
    put(34, 48000, 4);
    put(38, 48000*bytes*channels, 4);
    put(42, bytes*channels, 2);
    put(44, bytes*8, 2);
    memcpy(file+46, "data", 4);
    put(50, bytes*4, 4);
    for (unsigned i = 0; i < 4; i++)
        file[54 + (i+1)*bytes - 1] = (i*64) ^ (bytes == 1 ? 128 : 0);
    return (decoder_t){.file_size = size};
}

int main(void)
{
    track_info_t info = {0};
    for (unsigned bytes = 1; bytes <= 4; bytes++)
    for (unsigned ch = 1; ch <= 2; ch++)
    {
        decoder_t d = make(bytes, ch);
        assert(wav_ops.open(&d, &info));
        assert(info.total_frames == 4/ch && info.rate == 48000);
        int32_t out[4];
        assert(wav_ops.read(&d, out, 64) == (int)(4/ch));
        for (unsigned i = 0; i < 4; i++) assert((uint32_t)out[i] == i<<30);
        assert(wav_ops.read(&d, out, 1) == 0);
        assert(wav_ops.seek(&d, UINT64_MAX) == 4/ch);
        assert(wav_ops.seek(&d, 2/ch) == 2/ch);
        assert(wav_ops.read(&d, out, 1) == 1 && out[0] == INT32_MIN);
        if (bytes <= 2)
        {
            int16_t pcm[4];
            assert(wav_ops.seek(&d, 0) == 0);
            assert(wav_ops.read16(&d, pcm, 64) == (int)(4/ch));
            for (unsigned i = 0; i < 4; i++) assert((uint16_t)pcm[i] == i<<14);
        }
        wav_ops.close(&d);
    }
    const unsigned invalid[][2] = {
        {0, 0}, {4, UINT32_MAX}, {16, UINT32_MAX}, {26, 15}, {30, 3}, {32, 4},
        {34, 0}, {38, 0}, {42, 0}, {44, 17}, {50, 0}, {50, 7}, {50, 9},
    };
    for (unsigned i = 0; i < sizeof(invalid)/sizeof(*invalid); i++)
    {
        decoder_t d = make(2, 2);
        put(invalid[i][0], invalid[i][1], 4);
        assert(!wav_ops.open(&d, &info) && !d.priv);
    }
    for (long len = 0; len < 62; len++)
    {
        decoder_t d = make(2, 2);
        d.file_size = len;
        assert(!wav_ops.open(&d, &info) && !d.priv);
    }
    puts("WAV: 8 PCM layouts, seeks, 13 invalid headers and all truncations passed");
}
