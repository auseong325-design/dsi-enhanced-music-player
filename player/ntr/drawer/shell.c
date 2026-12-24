// The drawer's frame as on the DSi. Its upper picture is the DS player's own
// one, long work feeds the DS's sound buffer, big pieces of memory leave
// enough for the next song, and an unfinished page is kept in a file of its
// own: the DSi's may belong to a page that the DS cannot continue.
#include "ds.h"
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "host.h"
#include "../../arm9/source/storage.h"
static void *shell_alloc(size_t align, size_t n) { return host_screen(0); }     // the only one: top_buffer
static void shell_free(void *p) { if (p != host_screen(0)) free(p); }

__attribute__((unused)) static uint32_t fifo_level(void) { return 48000; }
__attribute__((unused)) static bool no_pump(void) { return false; }
#define aligned_alloc shell_alloc
#define free shell_free
#define DRAFT_NAME "draft-ds"
#define audio_fifo_level fifo_level
#define player_pump no_pump
#define pump pump_dsi
#define big_alloc big_alloc_dsi
#define go go_dsi
#define studio_open studio_open_dsi
#include "../../arm9/source/studio/shell.twl.c"
#undef aligned_alloc
#undef free
#undef pump
#undef big_alloc
#undef go
#undef studio_open

void pump(void) { host_pump(); }

void *big_alloc(size_t n)
{
    void *p = memalign(32, (n + 31) & ~(size_t)31);
    if (p && !host_spare()) { free(p); p = NULL; }
    return p;
}

// Flipbooks, recordings and photos are made on the DSi. The tiles of the
// first page lead to those there are.
bool go(int page, const char *arg)
{
    const int kind = page == STUDIO_VOICE ? NOTE_VOICE : page == STUDIO_PHOTO ? NOTE_PHOTO : page == STUDIO_FLIP ? NOTE_FLIP : -1;
    if (kind < 0 || arg) return go_dsi(page, arg);
    browse_kind(kind);
    if (!go_dsi(STUDIO_BROWSE, NULL)) return false;
    toast(kind == NOTE_VOICE ? TX("녹음은 들을 수만 있어요", "Recordings: listen only") :
          kind == NOTE_PHOTO ? TX("사진은 볼 수만 있어요", "Photos: view only") : TX("플립북은 볼 수만 있어요", "Flipbooks: view only"));
    return true;
}

bool studio_open(const app_model_t *m, int page, const char *arg)
{
    mkdir("fat:/_dsimusic", 0777);
    return studio_open_dsi(m, page, arg);
}
