// Files with several songs through the production browser, queue, player and session.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "audio_out.h"
#include "formats.h"
#include "player.h"
#include "session.h"

#include "test_sink.h"

int fatInitLookupCache(int fd, uint32_t maximum) { (void)fd; (void)maximum; return -1; }

static void run(int steps)
{
    while (steps-- && !(eos && played == written))
    {
        for (int i = 0; i < 64 && player_pump(); i++) {}
        played += audio_fifo_level() > 2048 ? 2048 : audio_fifo_level();
        player_tick();
    }
}

static int row(const browser_t *b, const char *name)
{
    for (int i = 0; i < b->count; i++) if (!strcmp(b->entries[i].name, name)) return i;
    assert(!"file in the folder");
    return -1;
}

int main(void)
{
    static browser_t b;
    static config_t c;
    now_playing_t np;
    config_set_root("sd:/");
    // Labels
    assert(!strcmp(format_label("sd:/a/b.mp3"), "b.mp3") && !strcmp(format_label("c.flac"), "c.flac"));
    assert(!strcmp(format_label("sd:/a/Game One.nsf*12"), "Game One #12"));
    assert(format_find("x.SDAT*3") && !format_find("x.sdat*") && !format_find("x*3") && format_known("a.WV"));

    assert(browser_open(&b, "sd:/songs/"));
    assert(b.count == 5);
    assert(player_open_folder(&b, row(&b, "2 game.sdat"), 0, false));
    // One entry each for the others. The archive with one song stays whole.
    static const char *const names[] = {"1 first.mp3", "2 game #1", "2 game #2", "2 game #3", "3 single.sdat", "4 last.flac", "wrong.wav"};
    assert(player_queue_len() == 7 && player_queue_pos() == 1);
    for (int i = 0; i < 7; i++) assert(!strcmp(player_queue_name(i), names[i]));
    player_now(&np);
    assert(np.valid && !strcmp(np.path, "sd:/songs/2 game.sdat*1") && !strcmp(np.info.tags.title, "SEQ_ONE") && np.info.songs == 3);
    player_play_queue(2);
    player_now(&np);
    assert(player_queue_pos() == 2 && !strcmp(np.info.tags.title, "SEQ_TWO"));
    // Stop here and start again.
    uint8_t level[DECODER_LEVELS];
    int loud = 0, silent = 0;
    for (int i = 0; i < 40; i++)
    {
        run(1);
        assert(player_channels(level) == 1);
        if (level[0] > loud) loud = level[0];
        silent += !level[0];
    }
    assert(loud > 90 && loud <= 127 && silent > 1 && silent < 30);     // Notes with gaps
    player_now(&np);
    uint32_t ms = np.source_ms;
    assert(ms > 500);
    assert(session_snapshot(&c) && c.queue_track == 2 && c.queue_crc);
    strcpy(c.path, np.path);
    c.pos_ms = ms;
    assert(config_save(&c));
    assert(player_open_folder(&b, row(&b, "1 first.mp3"), 0, true) && player_queue_len() == 5);
    assert(!strcmp(player_queue_name(1), "2 game.sdat"));
    assert(config_load(&c) && session_restore(&c));
    player_now(&np);
    assert(player_queue_len() == 7 && player_queue_pos() == 2 && np.source_ms + 60 > ms && np.source_ms < ms + 60);
    assert(!strcmp(np.info.tags.title, "SEQ_TWO"));
    // Through the end of the list. The last file is FLAC with the wrong name.
    player_toggle_pause();
    player_play_queue(3);
    run(4000);
    player_now(&np);
    assert(!player_channels(level));
    assert(eos && np.index == 6 && !strcmp(np.info.codec, "FLAC"));
    printf("Songs PASS: archive in a folder, labels, titles, session, wrong file name, end of the list\n");
    return 0;
}
