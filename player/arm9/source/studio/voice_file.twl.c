// Recordings on the card: written in whole sectors while the sound comes in,
// read from any place, with the effects on the way.
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "shell.h"
#include "voice.h"

static bool put_all(rec_t *r, const void *p, int n)
{
    if (!r->failed && write(r->fd, p, n) != n) r->failed = true;
    return !r->failed;
}

bool rec_open(rec_t *r, const char *path, bool pcm)
{
    memset(r, 0, sizeof(*r));
    r->fd = -1;
    r->pcm = pcm;
    r->io = big_alloc(WAV_HEAD + REC_IO);
    if (!r->io) { errno = ENOMEM; return false; }
    r->fd = open(path, O_CREAT | O_TRUNC | O_RDWR, 0644);
    if (r->fd < 0) { free(r->io); r->io = NULL; return false; }
    // The header opens the first piece of the file.
    wav_head(r->io + WAV_HEAD, pcm, 0);
    r->fill = WAV_HEAD;
    return true;
}

static bool flush(rec_t *r)
{
    if (!put_all(r, r->io + WAV_HEAD, r->fill)) return false;
    r->written += r->fill;
    r->fill = 0;
    return true;
}

bool rec_blocks(rec_t *r, const uint8_t *p, int count)
{
    while (count-- && !r->failed)
    {
        memcpy(r->io + WAV_HEAD + r->fill, p, IMA_BLOCK);
        p += IMA_BLOCK;
        r->fill += IMA_BLOCK;
        r->frames += IMA_FRAMES;
        if (r->fill == REC_IO) flush(r);
    }
    return !r->failed;
}

static void encode(rec_t *r)
{
    ima_encode(&r->ima, r->block, r->io + WAV_HEAD + r->fill);
    r->fill += IMA_BLOCK;
    r->part = 0;
    if (r->fill == REC_IO) flush(r);
}

bool rec_put(rec_t *r, const int16_t *s, int n)
{
    while (n && !r->failed)
    {
        int k;
        if (r->pcm)
        {
            k = (REC_IO - r->fill) / 2;
            if (k > n) k = n;
            memcpy(r->io + WAV_HEAD + r->fill, s, k * 2);
            r->fill += k * 2;
            if (r->fill == REC_IO) flush(r);
        }
        else
        {
            k = IMA_FRAMES - r->part;
            if (k > n) k = n;
            memcpy(r->block + r->part, s, k * 2);
            r->part += k;
            if (r->part == IMA_FRAMES) encode(r);
        }
        s += k;
        n -= k;
        r->frames += k;
    }
    return !r->failed;
}

static bool head(rec_t *r, uint32_t frames)
{
    // The sound first, then the header that promises it.
    wav_head(r->io, r->pcm, frames);
    if (fsync(r->fd) || lseek(r->fd, 0, SEEK_SET) || !put_all(r, r->io, WAV_HEAD) || fsync(r->fd) ||
        lseek(r->fd, 0, SEEK_END) < 0) r->failed = true;
    r->synced = r->written;
    return !r->failed;
}

bool rec_sync(rec_t *r)
{
    if (r->failed) return false;
    if (r->written == r->synced || r->written <= WAV_HEAD) return true;
    const uint32_t bytes = r->written - WAV_HEAD;
    return head(r, r->pcm ? bytes / 2 : bytes / IMA_BLOCK * IMA_FRAMES);
}

bool rec_close(rec_t *r)
{
    if (r->fd < 0 || !r->io) return false;
    const uint32_t frames = r->frames;
    if (r->part)
    {
        for (int i = r->part; i < IMA_FRAMES; i++) r->block[i] = r->block[r->part - 1];
        encode(r);
    }
    if (!r->failed && r->fill) flush(r);
    bool ok = !r->failed && head(r, frames);
    const int why = errno;
    if (!ok && r->synced)
    {
        // A full card: what was there at the last header stays readable.
        const uint32_t bytes = r->synced - WAV_HEAD;
        r->frames = r->pcm ? bytes / 2 : bytes / IMA_BLOCK * IMA_FRAMES;
    }
    if (close(r->fd)) ok = false;
    free(r->io);
    r->io = NULL;
    r->fd = -1;
    errno = why;
    return ok;
}

// ---------------------------------------------------------------------------

bool wavin_open(wavin_t *t, const char *path)
{
    memset(t, 0, sizeof(*t));
    struct stat st;
    t->fd = stat(path, &st) || st.st_size < 44 || (uint64_t)st.st_size > 0x7fffffff ? -1 : open(path, O_RDONLY);
    if (t->fd < 0) return false;
    t->size = st.st_size;
    t->io = big_alloc(TAPE_IO);
    t->block = big_alloc(4096 * 2);
    t->block_at = UINT32_MAX;
    if (t->io && t->block)
    {
        const int n = read(t->fd, t->io, TAPE_IO);
        t->have = n > 0 ? n : 0;
        if (wav_read(t->io, t->have, t->size, &t->w) && t->w.frames) return true;
    }
    wavin_close(t);
    return false;
}

void wavin_close(wavin_t *t)
{
    if (t->io || t->block) close(t->fd);
    free(t->io);
    free(t->block);
    memset(t, 0, sizeof(*t));
    t->fd = -1;
}

// n bytes of the file, n at most half the buffer.
static const uint8_t *window(wavin_t *t, uint32_t at, int n)
{
    if (at > t->size || (uint32_t)n > t->size - at) return NULL;
    if (at < t->at || at + n > t->at + t->have)
    {
        t->at = at & ~511u;
        t->have = 0;
        if (lseek(t->fd, t->at, SEEK_SET) != (off_t)t->at) return NULL;
        const int k = read(t->fd, t->io, TAPE_IO);
        t->have = k > 0 ? k : 0;
        if (at + n > t->at + t->have) return NULL;
    }
    return t->io + (at - t->at);
}

const uint8_t *wavin_raw(wavin_t *t, uint32_t at, int n) { return window(t, t->w.start + at, n); }

// The reading direction is unknown (FX_BACK), so the last block stays.
int wavin_read(wavin_t *t, uint32_t at, int16_t *out, int n)
{
    int done = 0;
    if (at >= t->w.frames) return 0;
    if ((uint32_t)n > t->w.frames - at) n = t->w.frames - at;
    while (done < n)
    {
        int k;
        if (t->w.pcm)
        {
            k = n - done > 1024 ? 1024 : n - done;
            const uint8_t *p = window(t, t->w.start + at * 2, k * 2);
            if (!p) break;
            for (int i = 0; i < k; i++) out[done + i] = p[2 * i] | p[2 * i + 1] << 8;
        }
        else
        {
            const uint32_t b = at / t->w.per_block, off = at % t->w.per_block;
            if (b != t->block_at)
            {
                const uint32_t start = b * t->w.block, rest = t->w.bytes - start;
                const int bytes = rest < (uint32_t)t->w.block ? (int)rest : t->w.block;
                const uint8_t *p = window(t, t->w.start + start, bytes);
                t->block_at = UINT32_MAX;
                if (!p) break;
                t->made = ima_decode(p, bytes, t->block);
                t->block_at = b;
            }
            k = t->made - (int)off;
            if (k <= 0) break;
            if (k > n - done) k = n - done;
            memcpy(out + done, t->block + off, k * 2);
        }
        done += k;
        at += k;
    }
    return done;
}

// ---------------------------------------------------------------------------

void reel_open(reel_t *r, wavin_t *t, uint32_t from, uint32_t to, uint32_t skip, int fx, int gain, uint32_t rate_q8)
{
    r->tape = t;
    r->from = from;
    r->to = to;
    r->start = r->done = skip;
    r->fx = fx;
    r->gain = gain;
    r->ended = false;
    robot_open(&r->robot);
    conv_open(&r->conv, t->w.rate * effect_speed(fx), rate_q8);
}

int reel_pull(reel_t *r, int16_t *out, int max)
{
    int n = 0;
    while (n < max)
    {
        n += conv_get(&r->conv, out + n, max - n);
        if (n == max) break;
        if (r->ended) break;
        int16_t s[128];
        const uint32_t rest = r->to - r->from - r->done;
        int k = rest < 128 ? (int)rest : 128;
        if (k > conv_room(&r->conv)) k = conv_room(&r->conv);
        const uint32_t at = r->fx == FX_BACK ? r->to - r->done - k : r->from + r->done;
        if (k) k = wavin_read(r->tape, at, s, k);
        if (!k)
        {
            conv_flush(&r->conv);
            r->ended = true;
            continue;
        }
        if (r->fx == FX_BACK)
            for (int i = 0; i < k / 2; i++) { int16_t x = s[i]; s[i] = s[k - 1 - i]; s[k - 1 - i] = x; }
        // Cut in the middle of a sound, both ends would click: 4 ms of slope.
        for (int i = 0; i < k; i++)
        {
            const uint32_t in = r->done - r->start + i, out = rest - 1 - i, m = in < out ? in : out;
            if (m < 64) s[i] = s[i] * (int)m >> 6;
        }
        r->done += k;
        voice_scale(s, k, r->gain);
        if (r->fx == FX_ROBOT) robot_run(&r->robot, s, k);
        conv_put(&r->conv, s, k);
    }
    return n;
}
