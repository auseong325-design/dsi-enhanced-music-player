// Mock hardware clock and FIFO sink shared by host integration tests.
static int16_t sample_window[2*PCM_FIFO_FRAMES];
#ifdef MUSIC_UI_TEST
bool audio_peek_stereo(int16_t *out, int n)
{
    if (n <= 0 || (unsigned)n > audio_fifo_level()) return false;
    for (int i=0; i<n; i++)
        memcpy(out+i*2,sample_window+2*((audio_frames_played()+i)&(PCM_FIFO_FRAMES-1)),4);
    return true;
}
#endif
static uint64_t written, played, flushed_from;
static unsigned flushes, intervals;
static int16_t capture[2200000];
static size_t captured, compare_to;
static bool collecting;
static bool running, eos, fail_alloc;
static unsigned alloc_calls;
#ifndef MUSIC_UI_TEST
// Count the player's allocator calls, excluding allocations inside libc.
unsigned heap_requests;
void *__real_malloc(size_t size);
void *__wrap_malloc(size_t size) { heap_requests++; return __real_malloc(size); }
void *__real_realloc(void *p, size_t size);
unsigned refuse_realloc;    // the next calls fail
void *__wrap_realloc(void *p, size_t size)
{
    heap_requests++;
    if (refuse_realloc) { refuse_realloc--; return NULL; }
    return __real_realloc(p,size);
}
#endif
void *__real_calloc(size_t n, size_t size);
void *__wrap_calloc(size_t n, size_t size)
{
    ++alloc_calls;
#ifndef MUSIC_UI_TEST
    ++heap_requests;
#endif
    return fail_alloc ? NULL : __real_calloc(n, size);
}

uint64_t audio_frames_written(void) { return written; }
uint64_t audio_frames_played(void) { return played; }
uint32_t audio_fifo_level(void) { return written - played; }
uint32_t audio_fifo_space(void) { return PCM_FIFO_FRAMES - audio_fifo_level(); }
void audio_fifo_write(const int16_t *pcm, uint32_t n)
{
    assert(pcm && n && n <= audio_fifo_space());
    if (collecting)
    {
        assert(captured + 2*n <= sizeof(capture) / sizeof(*capture));
        if (compare_to) assert(captured + 2*n <= compare_to && !memcmp(capture + captured, pcm, n * 4));
        else memcpy(capture + captured, pcm, n * 4);
        captured += 2*n;
    }
    for (unsigned i=0; i<n; i++)
        memcpy(sample_window+2*((written+i)&(PCM_FIFO_FRAMES-1)),pcm+i*2,4);
    written += n;
}
void audio_reset_min(void) { intervals++; }
void audio_set_eos(bool on) { eos = on; }
void audio_play(void) { running = true; }
void audio_pause(void) { running = false; }
bool audio_flush(void)
{
    flushes++;
    running = false;
    flushed_from = played;
    played = written;
    return true;
}

struct audio_pending {
    uint64_t first;
    unsigned count;
    int16_t data[];
};

audio_pending_t *audio_retain(uint64_t end)
{
    if (end <= flushed_from || end - flushed_from > PCM_FIFO_FRAMES) return NULL;
    size_t count = end - flushed_from;
    audio_pending_t *s = calloc(1, sizeof(*s) + 4*count);
    if (!s) return NULL;
    s->first = flushed_from;
    s->count = count;
    for (unsigned i=0; i<count; ++i)
        memcpy(s->data+2*i, sample_window+2*((flushed_from+i)&(PCM_FIFO_FRAMES-1)), 4);
    return s;
}

bool audio_requeue(const audio_pending_t *s, uint64_t *advance)
{
    if (!s) return false;
    assert(!running && written == played && written >= s->first);
    *advance = written - s->first;
    audio_fifo_write(s->data, s->count);
    return true;
}

static void fill(void)
{
    for (int i = 0; i < 1000; i++)
        if (!player_pump()) return;
    assert(0 && "pump did not yield");
}
