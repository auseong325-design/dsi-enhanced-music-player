// Production browser, queue, player, decoder, EQ and SRC. Only the sink is simulated.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "audio_out.h"
#include "player.h"
#include "resampler.h"
#include "session.h"
#include "lyrics.h"
#include <unistd.h>
#include <sys/stat.h>

#include "test_sink.h"

static int map_attempts;
int fatInitLookupCache(int fd, uint32_t maximum)
{
    // Exercise the worst postcondition even on failure: the underlying file
    // position has moved while the aligned decoder cache is still populated.
    assert(maximum==4096 && lseek(fd, 512, SEEK_SET)==512);
    return map_attempts++ == 0 ? -1 : 0;
}

static void lookup_tests(void)
{
    track_info_t info;
    char err[96];
    static int32_t expected[8192], found[8192];
    assert(!map_attempts);
    for (int i=0; i<2; ++i)
    {
        decoder_t *d=decoder_open("build/media/f24_96k.flac",&info,err,sizeof err);
        assert(d && !d->lookup_tried && info.channels==2);
        assert(decoder_read(d,found,4096)==4096);
        assert(decoder_read(d,expected,4096)==4096);
        assert(decoder_seek(d,4096)==4096);
        assert(decoder_read(d,found,4096)==4096 && !memcmp(found,expected,sizeof found));
        assert(decoder_seek(d,0)==0 && d->lookup_tried && map_attempts==i+1);
        assert(decoder_read(d,found,4096)==4096);
        assert(decoder_read(d,found,4096)==4096 && !memcmp(found,expected,sizeof found));
        decoder_close(d);
    }
    assert(decoder_lookup_ok==1 && decoder_lookup_miss==1);
}

static void drain(int last)
{
    now_playing_t np;
    player_now(&np);
    int seen = np.index;
    uint64_t start = played;
    unsigned positions=0, drift=0;
    for (int i = 0; i < 4096 && (!eos || played != written); i++)
    {
        fill();
        player_now(&np);
        assert(np.valid);
        if (collecting)
        {
            assert(np.info.rate==44100 && np.src_L==95 && np.src_M==88);
            uint64_t source=(played-start)*88/95;
            uint64_t origin=(uint64_t)np.first_cd*44100/75;
            positions++;
            if (source<origin || np.source_ms!=source*1000/44100 ||
                np.pos_ms!=(source-origin)*1000/44100) drift++;
        }
        if (np.index > seen)
        {
            assert(np.pos_ms <= 50);
            assert(np.source_ms >= np.pos_ms);
            seen = np.index;
        }
        played += audio_fifo_level() > 2048 ? 2048 : audio_fifo_level();
        player_tick();
    }
    if (collecting) fprintf(stderr,"Clock %d segments: %u of %u times drifted\n",last+1,drift,positions);
    assert(!drift && eos && played == written && seen == last);
}

// While the music FIFO already contains a second CUE track, let a movie
// overwrite the entire ring twice. Compare even the post-resume decoder
// output with the uninterrupted recording, including the last short tail.
static void movie_handoff(void)
{
    static const int16_t movie[2*2048] = {123, -456};
    now_playing_t np;
    player_play_queue(0);
    uint32_t offset = 0;
    unsigned resumes = 0;
    while (!eos || played < written)
    {
        fill();
        uint32_t n = audio_fifo_level();
        assert(n && 2*(offset+n) <= compare_to);
        if (!offset || offset == 32768 || (eos && resumes == 2))
        {
            bool paused = resumes == 1;
            if (paused) player_toggle_pause();
            player_now(&np);
            int track = np.index;
            uint64_t sample = np.source_frame;
            bool last = eos;
            assert(player_borrow_output() && !player_borrow_output());
            for (int i=0; i<65; i++)
            {
                audio_fifo_write(movie, 2048);
                played += 2048;
                player_tick();
                assert(!player_pump() && player_index_status() == SEEK_SCAN_UNAVAILABLE);
            }
            player_now(&np);
            assert(np.index == track && np.source_frame == sample && np.state == PS_PAUSED);
            player_return_output();
            player_now(&np);
            assert(np.index == track && np.source_frame == sample && running == !paused);
            assert(audio_fifo_level() == n && eos == last);
            if (paused) player_toggle_pause();
            ++resumes;
        }
        if (n > 2048) n = 2048;
        for (uint32_t i=0; i<n; i++)
            assert(!memcmp(sample_window+2*((played+i)&(PCM_FIFO_FRAMES-1)),
                           capture+2*(offset+i), 4));
        offset += n;
        played += n;
        player_tick();
    }
    assert(resumes == 3 && 2*offset == compare_to);
    // No space to retain PCM: seek back and prime output as before.
    player_play_queue(0);
    played += 1234;
    player_now(&np);
    uint64_t sample = np.source_frame;
    fail_alloc = true;
    assert(player_borrow_output());
    fail_alloc = false;
    audio_fifo_write(movie, 2048);
    played += 2048;
    player_return_output();
    player_now(&np);
    assert(np.source_frame == sample && running && audio_fifo_level() > 0);
    fprintf(stderr, "Movie return PASS: %u unchanged stereo frames, pause, EOS, low memory\n", offset);
}

static void list_audio(const char *name)
{
    now_playing_t np;
    char cue[1024];
    const char *dir = "build/album/";
    entry_t entry = {(char *)name,false};
    browser_t br = {.cwd="build/album/", .entries=&entry, .count=1};
    captured = compare_to = 0;
    collecting = true;
    assert(player_open_folder(&br, 0, 0, false));
    drain(0);
    compare_to = captured;
    assert(captured > 250000);
    captured = 0;
    snprintf(cue, sizeof(cue),
        "PERFORMER \"가수\"\r\nTITLE \"앨범\"\r\nFILE \"%s\" WAVE\n"
        "  TRACK 01 AUDIO\n    TITLE \"시작\"\n    INDEX 01 00:00:00\n"
        "  TRACK 02 AUDIO\n    TITLE \"중간\"\n    INDEX 00 00:01:01\n    INDEX 01 00:01:02\n"
        "  TRACK 03 AUDIO\n    TITLE \"끝\"\n    INDEX 01 00:02:74", name);
    music_queue_t q = {0};
    assert(playlist_parse(dir, cue, strlen(cue), 2, &q) && q.count == 3 && q.clips);
    assert(q.clips[1].first == 77 && q.clips[1].end == 224 && q.clips[2].end == 0);
    assert(player_open_queue(&q, 0, 0, false, true) && !q.slots);
    player_now(&np);
    assert(!strcmp(np.info.tags.title, "시작") && !strcmp(np.info.tags.artist, "가수") && np.len_ms == 1026);
    drain(2);
    assert(captured == compare_to);
    fprintf(stderr, "%s split CUE matches whole track: %zu samples\n", name, captured);
    collecting = false;
    movie_handoff();

    player_play_queue(1);
    player_now(&np);
    assert(np.first_cd == 77 && np.end_cd == 224 && np.pos_ms == 0 && np.source_ms == 1026);
    assert(np.info.tags.track == 2 && !strcmp(np.info.tags.album, "앨범"));
    for (int i=0; i<3; ++i)
    {
        player_seek_ms(i ? np.pos_ms : 123);
        player_now(&np);
        assert(np.pos_ms==123);
    }
    player_seek_relative(1);
    player_now(&np);
    assert(np.pos_ms==1123);
    player_seek_relative(-1);
    player_now(&np);
    assert(np.pos_ms==123);
    player_seek_ms(350);
    player_now(&np);
    assert(np.pos_ms == 350 && np.source_ms == 1376);
    assert(player_mark_loop() == 1);
    assert(player_mark_loop() == -1);
    player_seek_ms(1050);
    assert(player_mark_loop() == 2);
    int wraps = 0;
    uint32_t prior = 0;
    for (int i = 0; i < 250; i++)
    {
        fill();
        assert(audio_fifo_level() >= 1024 && !eos);
        played += 1024;
        player_now(&np);
        assert(np.index == 1 && np.loop_phase == 2 && np.loop_a == 350 && np.loop_b == 1050);
        assert(np.pos_ms >= 350 && np.pos_ms <= 1050);
        if (np.pos_ms < prior) wraps++;
        prior = np.pos_ms;
    }
    assert(wraps >= 6 && player_mark_loop() == 0);
    drain(2);
}

static void lists(void)
{
    now_playing_t np;
    player_set_repeat(REPEAT_OFF);
    list_audio("1.flac");
    list_audio("2.mp3");
    char body[] = "\xef\xbb\xbf#EXTM3U\r\nhttp://ignored/x.mp3\n#EXTINF:5,노래 한 곡\r\n../album/1.flac\n2.mp3\nfolder.cue";
    FILE *pl = fopen("build/album/test.m3u8", "wb");
    assert(pl && fwrite(body, 1, strlen(body), pl) == strlen(body) && !fclose(pl));
    assert(player_load_list("build/album/test.m3u8"));
    assert(!remove("build/album/test.m3u8"));
    assert(player_queue_len() == 2 && !strcmp(player_queue_name(0), "노래 한 곡"));
    assert(!player_load_list("build/album/missing.cue") && running);
    const char *bad = "FILE 1.flac WAVE\nTRACK 01 AUDIO\nINDEX 01 01:00:00\nTRACK 02 AUDIO\nINDEX 01 00:00:00";
    music_queue_t q = {0};
    assert(!playlist_parse("build/album/", bad, strlen(bad), 2, &q));
    const char *multi = "FILE 1.flac WAVE\nTRACK 01 AUDIO\nINDEX 01 00:00:00\nFILE 2.mp3 MP3\nTRACK 02 AUDIO\nINDEX 01 00:00:32";
    assert(playlist_parse("build/album/", multi, strlen(multi), 2, &q));
    assert(q.count == 2 && q.clips[0].end == 0 && q.clips[1].first == 32);
    free(q.slots);
    q = (music_queue_t){0};
    const char *unsafe_range = "#DSI-CUE:100,50\nsd:/bad.mp3";
    assert(!playlist_parse("sd:/", unsafe_range, strlen(unsafe_range), 1, &q));
    const unsigned char wide[] = {0xFE,0xFF, 0xAC,0x00, 0,'.',0,'m',0,'p',0,'3',0,'\r',0,'\n'};
    assert(playlist_parse("sd:/", wide, sizeof(wide), 0, &q));
    char canonical[512];
    music_queue_path(&q,0,canonical);
    assert(!strcmp(canonical,"sd:/가.mp3"));
    free(q.slots); q = (music_queue_t){0};
    assert(!playlist_parse("sd:/", wide, sizeof(wide)-1, 0, &q));
    const char *cue16 = "FILE 2.mp3 MP3\r\nTRACK 12 AUDIO\nINDEX 01 00:02:01";
    unsigned char le[256] = {0xFF,0xFE};
    for (size_t i=0; cue16[i]; ++i) le[2+2*i] = cue16[i];
    assert(playlist_parse("sd:/", le, 2+2*strlen(cue16), 2, &q) && q.count==1 &&
           q.clips[0].first == 151 && q.clips[0].track == 12);
    free(q.slots); q = (music_queue_t){0};
    const char *encoded = "#EXTM3U\n#EXTINF:-1,테스트\n#DSI-TRACK:9\n#DSI-CUE:100,300\nsd:/음악/노래.mp3\nfat:/다음.flac";
    assert(playlist_parse("sd:/", encoded, strlen(encoded), 1, &q));
    const char *export = "build/encoded.m3u8";
    unlink(export);
    assert(playlist_export(export, &q) && !playlist_export(export, &q));
    FILE *f = fopen(export, "rb");
    char out[1024];
    size_t len = strlen(encoded);
    assert(f && fread(out, 1, sizeof(out), f) == len+1 && !memcmp(out,encoded,len) &&
           out[len] == '\n' && !fclose(f) && !unlink(export));
    free(q.slots);
    unsigned before = flushes;
    assert(player_move(0, 1) && player_queue_pos() == 1 && !strcmp(player_queue_name(1),"노래 한 곡"));
    song_t extra = {.path = "build/album/1.flac", .title = "추가", .first = 15, .end = 60};
    fail_alloc = true;
    assert(!player_add_song(&extra, true) && player_queue_len() == 2);
    fail_alloc = false;
    assert(player_add_song(&extra, true));
    assert(player_queue_len() == 3 && !strcmp(player_queue_name(2),"추가"));
    assert(player_remove(0) && player_queue_pos() == 0 && flushes == before);
    assert(!player_remove(-1) && !player_move(10,0));
    assert(player_remove(0));
    player_now(&np);
    assert(np.valid && np.len_ms == 600 && np.source_ms == 200 && np.state == PS_PLAYING);
    assert(player_remove(0) && !running && !player_queue_len());
    player_now(&np);
    assert(!np.valid && np.state == PS_STOPPED);
}

static void missing_tracks(void)
{
    const char *path = "build/album/missing.m3u8";
    FILE *out=fopen(path,"wb");
    assert(out);
    for(int i=0;i<400;i++) fprintf(out,"lost/%d.mp3\n",i);
    fputs("2.mp3\n1.flac\n",out);
    assert(!fclose(out));
    song_t first={.path="build/album/1.flac"};
    assert(player_add_song(&first,false) && running);
    fill();
    unsigned revision=player_queue_revision(), before=flushes;
    assert(player_load_list(path) && player_loading());
    for(int i=0;i<8;i++) player_tick();
    player_cancel_load();
    assert(!player_loading() && player_queue_revision()==revision && running && flushes==before);
    assert(player_load_list(path) && player_loading());
    for(int i=0;i<399;i++)
    {
        player_tick();
        assert(player_loading() && player_queue_revision()==revision && flushes==before);
    }
    player_tick();
    assert(!player_loading() && player_queue_pos()==400 && player_queue_len()==402 && running);
    before=flushes;
    player_play_queue(53);
    assert(!player_loading() && player_queue_pos()==400 && flushes==before && running);
    assert(player_take_load_failure() && !player_take_load_failure());
    player_prev();
    assert(player_loading());
    player_cancel_load();
    assert(player_queue_pos()==400 && running);
    assert(!player_take_load_failure());
    out=fopen(path,"wb");
    assert(out && fputs("lost/1.mp3\nlost/2.flac\nlost/3.mp3\n",out)>=0 && !fclose(out));
    revision=player_queue_revision();
    fill();
    assert(player_load_list(path) && player_loading());
    player_tick();
    player_tick();
    assert(!player_loading() && player_take_load_failure() && !player_take_load_failure());
    assert(player_queue_revision()==revision && running && flushes==before);
    assert(!unlink(path));
    // Natural advance skips one missing candidate per pump, including
    // the prebuffer loop after a very short first track.
    song_list_t list={0};
    song_t tiny={.path="build/album/small/tiny.flac"};
    song_t missing={.path="build/absent.mp3"};
    assert(song_add(&list,&tiny));
    for (int i=0;i<400;i++) assert(song_add(&list,&missing));
    assert(song_add(&list,&first));
    music_queue_t candidate={0};
    assert(song_finish(&list,&candidate));
    song_free(&list);
    assert(player_open_queue(&candidate,0,0,false,true));
    assert(audio_fifo_level()<1000);
    for(int i=0;i<300;i++) assert(player_pump() && audio_fifo_level()<1000);
    fill();
    assert(!eos && audio_fifo_level()>24000);
    played+=1024;
    assert(player_queue_pos()==401 && running);
    puts("Missing files: cancel, preserve current playback, 400 deferred skips OK");
}

static void lyric_tests(void)
{
    lyrics_t l = {0};
    char *text = strdup("\xef\xbb\xbf[00:05.300][00:01.0]  한글\n[00:11.12]ABC\r\n[offset:+120]");
    assert(lyrics_parse(&l, text, strlen(text)) && l.count == 3);
    assert(l.lines[0].ms == 880 && l.lines[1].ms == 5180 && l.lines[2].ms == 11000);
    assert(!strcmp(l.lines[0].text,"한글") && !strcmp(l.lines[1].text,"한글"));
    assert(lyrics_find(&l,879) == -1 && lyrics_find(&l,880) == 0 && lyrics_find(&l,11000) == 2);
    lyrics_free(&l);
    text = strdup("[00:01.03]\xc7\xd1\xb1\xdb\n[00:02.04]test");
    assert(lyrics_parse(&l, text, strlen(text)) && l.count == 2 && !strcmp(l.lines[0].text,"한글"));
    lyrics_free(&l);
    unsigned char le[]={0xff,0xfe,'[',0,'0',0,':',0,'1',0,']',0,0x00,0xac,13,0,10,0};
    text = memcpy(malloc(sizeof(le)),le,sizeof(le));
    assert(lyrics_parse(&l, text, sizeof(le)) && !strcmp(l.lines[0].text,"가"));
    lyrics_free(&l);
    text = strdup("[00:64]bad\n[9999999999999:23]bad");
    assert(!lyrics_parse(&l, text, strlen(text)) && l.count == 0);
}

static void sessions(void)
{
    assert(chdir("build") == 0);
    config_set_root("sd:/");
    config_t c = {0};
    song_t a = {.path = "sd:/a.flac", .title = "시작", .first = 12, .end = 200};
    song_t b = {.path = "sd:/b.mp3", .title = "다음", .first = 64, .end = 150};
    assert(player_add_song(&a, false) && player_add_song(&b, false));
    player_play_queue(1);
    player_seek_ms(300);
    now_playing_t np;
    player_now(&np);
    strcpy(c.path, np.path);
    c.pos_ms = np.pos_ms;
    player_capture(&np,&c.point);
    assert(session_snapshot(&c) && c.queue_track == 1 && c.queue_crc && config_save(&c));
    char one[64], two[64];
    assert(session_export(one, sizeof(one)) && session_export(two, sizeof(two)) && strcmp(one,two));
    // Typed playlist names stay in _dsimusic and never replace a file.
    static const char *const refused[] = {
        "a/b", "a\\b", "..", ".", "abc.", "   ", "CON", "con.txt", "Nul ", "COM1", "lpt9.m3u8",
        "COM\xc2\xb9", "CONIN$", "a:b", "a*b", "a?b", "a|b", "a\"b", "<a>", "tab\there", "\x7f",
        ".m3u8", "x\xff", "x\xe3\x84", "dot .", "a.M3U8."
    };
    char file[112];
    for (size_t i = 0; i < sizeof(refused) / sizeof(*refused); i++)
    {
        assert(!session_name(refused[i], file, sizeof(file)));
        assert(session_export_as(refused[i], file, sizeof(file)) == EXPORT_NAME && !*file);
    }
    static const char *const allowed[][2] = {
        {"  봄 노래 ", "봄 노래.m3u8"}, {"Mix.M3U8", "Mix.m3u8"}, {"CONSOLE", "CONSOLE.m3u8"},
        {"COM10", "COM10.m3u8"}, {"a.b", "a.b.m3u8"}, {".hidden", ".hidden.m3u8"},
        {"[1] #+=·~", "[1] #+=·~.m3u8"}, {"LPT", "LPT.m3u8"}
    };
    for (size_t i = 0; i < sizeof(allowed) / sizeof(*allowed); i++)
        assert(session_name(allowed[i][0], file, sizeof(file)) && !strcmp(file, allowed[i][1]));
    assert(!session_name("abc", file, 8) && session_name("ab", file, 8));
    assert(session_export_as("봄 노래", file, sizeof(file)) == EXPORT_SAVED && !strcmp(file, "봄 노래.m3u8"));
    assert(session_export_as(" 봄 노래", file, sizeof(file)) == EXPORT_EXISTS && !*file);
    FILE *taken = fopen("sd:/_dsimusic/Taken.m3u8", "wb");
    assert(taken && fputs("keep\n", taken) >= 0 && !fclose(taken));
    assert(session_export_as("Taken", file, sizeof(file)) == EXPORT_EXISTS);
    char kept[8] = {0};
    taken = fopen("sd:/_dsimusic/Taken.m3u8", "rb");
    assert(taken && fread(kept, 1, sizeof(kept), taken) == 5 && !fclose(taken) && !strcmp(kept, "keep\n"));
    char longest[97];
    memset(longest, 'n', 96);
    longest[96] = 0;
    assert(session_export_as(longest, file, sizeof(file)) == EXPORT_SAVED && strlen(file) == 101);
    char three[64];
    assert(session_export_as("", three, sizeof(three)) == EXPORT_SAVED && !strncmp(three, "DSi-", 4) &&
           strcmp(three, one) && strcmp(three, two));
    struct stat saved;
    assert(!stat("sd:/_dsimusic/봄 노래.m3u8", &saved) && saved.st_size > 20);
    char made[160];
    const char *const made_names[] = {"봄 노래.m3u8", "Taken.m3u8", file, three};
    for (int i = 0; i < 4; i++)
    {
        snprintf(made, sizeof(made), "sd:/_dsimusic/%s", made_names[i]);
        assert(!unlink(made));
    }
    assert(player_remove(1));
    config_t other = c;
    assert(session_snapshot(&other) && other.queue_crc != c.queue_crc);
    // Another edit and another interrupted commit must preserve the
    // last config's queue even if it now lives only in queue.dat.bak.
    song_t extra = {.path = "sd:/b.mp3", .title = "편집"};
    assert(player_add_song(&extra, false));
    other = c;
    assert(session_snapshot(&other) && other.queue_crc != c.queue_crc);
    // Power loss between writing queue and settings: pick the matching backup.
    assert(config_load(&c) && session_restore(&c));
    player_now(&np);
    assert(np.valid && np.pos_ms == 300 && np.state == PS_PAUSED && np.index == 1 && np.first_cd == 64);
    assert(!strcmp(np.info.tags.title,"다음") && player_queue_len() == 2);
    player_set_shuffle(true);
    c.shuffle = 1;
    assert(player_queue_pos()==0 && !strcmp(player_queue_name(0),"다음"));
    assert(session_snapshot(&c) && c.queue_track==0 && config_save(&c));
    assert(!player_move(3,1));
    assert(player_move(0,1));
    assert(config_load(&c) && session_restore(&c));
    assert(player_queue_pos()==0 && !strcmp(player_queue_name(0),"다음"));
    player_set_shuffle(false);
    assert(player_queue_pos()==1 && !strcmp(player_queue_name(0),"시작"));
    // Invalid display position is rejected before any slot lookup.
    c.queue_track = 500;
    assert(!session_restore(&c) && player_queue_pos() == 1);
    char path[96];
    snprintf(path,sizeof(path),"sd:/_dsimusic/%s",one);
    assert(player_load_list(path));
    assert(!unlink(path));
    snprintf(path,sizeof(path),"sd:/_dsimusic/%s",two);
    assert(!unlink(path));
    assert(player_remove(1) && player_remove(0));
    assert(session_export_as("Empty", file, sizeof(file)) == EXPORT_EMPTY);
    assert(!chdir(".."));
}

static unsigned folder_pumps;
static void folder_audio(void)
{
    ++folder_pumps;
    assert(running && audio_fifo_level() >= 96);
    played += 96;
    if (audio_fifo_level() < 48000) player_pump();
}

static void large_folder(void)
{
    browser_t b = {0};
    char dir[] = "build/browseXXXXXX";
    assert(mkdtemp(dir));
    for (int i = 10000; i >= 1; i--)
    {
        char name[128];
        snprintf(name, sizeof name, "%s/track-%d.mp3", dir, i);
        FILE *f = fopen(name, "wb");
        assert(f && !fclose(f));
    }
    unsigned before = flushes;
    fill();
    uint64_t first = written;
    unsigned allocations = alloc_calls;
    browser_set_pump(folder_audio);
    assert(browser_open(&b, dir) && b.count == 10000);
    browser_set_pump(NULL);
    allocations = alloc_calls - allocations;
    assert(allocations < 42 && folder_pumps >= 390);
    assert(first < written && flushes == before && running && audio_fifo_level() > 30000);
    uint32_t revision = b.revision;
    b.cursor = 499;
    fail_alloc = true;
    assert(!browser_open(&b, "build/album"));
    fail_alloc = false;
    assert(b.count == 10000 && b.cursor == 499 && revision == b.revision);
    for (int i = 0; i < 10000; ++i)
    {
        char name[64];
        snprintf(name, sizeof name, "track-%d.mp3", i + 1);
        assert(!strcmp(b.entries[i].name, name));
        assert(!unlink(browser_path(&b, i)));
    }
    assert(browser_open(&b, dir) && !b.count && b.revision != revision);
    browser_close(&b);
    assert(!rmdir(dir));
    printf("Browser: 10000 numbered files, %u name blocks, %u audio callbacks, rollback OK\n",
           allocations, folder_pumps);
}

int main(void)
{
    browser_t b = {0};
    player_init();
    lookup_tests();
    replaygain_t gain = {RG_TRACK | RG_ALBUM, 602, -600, 0, 1000000};
    assert(replaygain_q15(&gain, RG_OFF) == 32768);
    assert(replaygain_q15(&gain, RG_TRACK) == 32768); // no peak, no boost
    gain.track_peak = 800000;
    assert(replaygain_q15(&gain, RG_TRACK) == 40960);
    assert(replaygain_q15(&gain, RG_ALBUM) == 16423);
    gain.flags = RG_TRACK;
    assert(replaygain_q15(&gain, RG_ALBUM) == 40960);
    track_info_t probe, opened;
    assert(decoder_probe("build/media/rg-m128_44k.mp3", &probe));
    decoder_t *tagged = decoder_open("build/media/rg-m128_44k.mp3", &opened, NULL, 0);
    assert(tagged && !memcmp(&probe.tags, &opened.tags, sizeof(probe.tags)));
    assert(probe.tags.rg.track_db100 == -457);
    decoder_close(tagged);
    assert(decoder_probe("build/media/rg-f16_44k.flac", &probe));
    assert(probe.tags.rg.album_db100 == 100 && !strcmp(probe.tags.genre, "가요"));
    assert(browser_open(&b, "build/album"));
    assert(b.count == 3 && b.entries[0].dir);
    assert(!browser_open(&b, "build/album/does-not-exist"));
    assert(b.count == 3 && !strcmp(b.cwd, "build/album/"));
    assert(player_open_folder(&b, 1, 2000, true));
    now_playing_t np;
    player_now(&np);
    assert(np.valid && np.state == PS_PAUSED && !running && np.pos_ms == 2000);
    assert(!strcmp(np.path, "build/album/1.flac"));
    assert(player_queue_len() == 2 && player_queue_pos() == 0);
    player_toggle_pause();
    assert(running);
    unsigned before = flushes;
    uint64_t buffered = written;
    player_set_replaygain(RG_ALBUM);
    player_set_headroom(32768);
    assert(flushes == before && running && written == buffered);
    player_set_headroom(29205);
    player_set_replaygain(RG_OFF);
    fail_alloc = true;
    assert(!player_open_folder(&b, 2, 0, false));
    player_set_shuffle(true);
    assert(player_queue_pos() == 0 && !strcmp(player_queue_name(0), "1.flac"));
    player_set_shuffle(false);
    fail_alloc = false;
    player_now(&np);
    assert(np.error && running && flushes == before && written == buffered);
    assert(np.state == PS_PLAYING && np.pos_ms == 2000 && !strcmp(np.path, "build/album/1.flac"));
    assert(browser_open(&b, "build/album/small"));
    assert(b.count == 1 && !strcmp(player_queue_name(1), "2.mp3"));
    entry_t bad = {"bad.mp3", false};
    browser_t damaged = {.cwd="build/", .entries=&bad, .count=1};
    for (int i = 0; i < 100; i++)
        assert(!player_open_folder(&damaged, 0, 0, false));
    player_now(&np);
    assert(np.error && np.index == 0 && np.count == 2 && running && flushes == before);
    assert(written == buffered && !strcmp(np.path, "build/album/1.flac"));
    // Keep STREAMINFO intact while removing every actual FLAC frame.
    FILE *good_header = fopen("build/album/1.flac","rb");
    uint8_t header[42];
    assert(good_header && fread(header,1,sizeof(header),good_header)==sizeof(header) && !fclose(good_header));
    header[4] |= 0x80;
    FILE *stub=fopen("build/header-only.flac","wb");
    assert(stub && fwrite(header,1,sizeof(header),stub)==sizeof(header) && !fclose(stub));
    assert(decoder_probe("build/header-only.flac",&probe));
    bad.name="header-only.flac";
    assert(!player_open_folder(&damaged,0,0,false) && running && flushes==before && written==buffered);
    assert(!unlink("build/header-only.flac"));
    large_folder();
    player_next();
    player_now(&np);
    assert(np.valid && !strcmp(np.path, "build/album/2.mp3") && player_queue_pos() == 1);
    entry_t good = {"2.mp3", false};
    browser_t mp3 = {.cwd="build/album/", .entries=&good, .count=1};
    assert(player_open_folder(&mp3, 0, 1200, false));
    player_now(&np);
    assert(np.valid && np.pos_ms == 1200 && running);
    // Seek on the same decoder and compare two independent decodes of its start.
    track_info_t info;
    char err[80];
    decoder_t *d = decoder_open(np.path, &info, err, sizeof(err));
    assert(d);
    int16_t first[8192], again[8192];
    assert(decoder_read16(d, first, 4096) == 4096);
    assert(decoder_seek(d, 0) == 0 && decoder_read16(d, again, 4096) == 4096);
    assert(!memcmp(first, again, sizeof(first)));
    decoder_close(d);
    assert(browser_open(&b, "build/album"));
    assert(player_open_folder(&b, 2, 0, false));
    assert(browser_open(&b, "build/album/small"));
    player_prev();
    player_now(&np);
    assert(np.valid && np.index == 0);
    player_set_low_latency(true);
    player_seek_ms(3000);
    assert(audio_fifo_level() >= 12288 && audio_fifo_level() < 16384 && !player_audio_low());
    played = written - 6000;
    assert(player_audio_low());
    fill();
    assert(!player_audio_low());
    player_set_low_latency(false);
    assert(player_audio_low());
    fill();
    assert(!player_audio_low());

    // Artificial stalls alter both the block limit and the safe UI margin.
    decoder_observe_io(300000);
    assert(decoder_margin() == 24000 && decoder_block_kib() == 16);
    played = written - 35000;
    assert(player_audio_low() && !player_background_ready());
    fill();
    assert(!player_audio_low() && player_background_ready());
    for (unsigned mode = 1; mode <= 4; mode++)
    {
        decoder_set_block(mode);
        d = decoder_open("build/album/2.mp3", &info, err, sizeof(err));
        assert(d && d->capacity == (16384U << (mode - 1)) && !((uintptr_t)d->iobuf & 31));
        assert(decoder_read16(d, again, 4096) == 4096);
        assert(!memcmp(first, again, sizeof(first)));
        decoder_close(d);
    }
    decoder_set_block(0);
    for (int tick = 0; tick < 512; tick++) decoder_observe_io(1000);
    assert(decoder_block_kib() == 32 && decoder_margin() == 0);

    // Cross the FLAC -> MP3 boundary while pumping ahead, then drain normally.
    unsigned start = intervals;
    bool saw_second = false;
    for (int i = 0; i < 2000 && (!eos || played < written); i++)
    {
        fill();
        played += audio_fifo_level() > 2048 ? 2048 : audio_fifo_level();
        player_tick();
        player_now(&np);
        if (np.index == 1) saw_second = true;
        assert(!strcmp(np.path, np.index == 0 ? "build/album/1.flac" : "build/album/2.mp3"));
        assert(intervals == start + (np.index == 1));
    }
    assert(eos && saw_second && np.state == PS_STOPPED);

    // A different sample rate restarts the FIR without adding a block of
    // padding. The lengths are rounded up independently at each boundary.
    entry_t mixed[] = {{"f16_44k.flac",false},{"f24_48k.flac",false}};
    browser_t rates = {.cwd="build/media/", .entries=mixed, .count=2};
    uint64_t base = written;
    assert(player_open_folder(&rates, 0, 0, false));
    uint64_t expected = 0;
    for (int i = 0; i < 2; i++)
    {
        decoder_t *check = decoder_open(browser_path(&rates, i), &opened, err, sizeof(err));
        assert(check);
        const src_table_t *t = resampler_find(opened.rate);
        expected += (opened.total_frames * t->L + t->M - 1) / t->M;
        decoder_close(check);
    }
    for (int i = 0; i < 2000 && !eos; i++)
    {
        fill();
        played = written;
        player_tick();
    }
    assert(eos && written - base == expected);

    // More than 16 consecutive short tracks must not evict the audible segment.
    player_set_repeat(REPEAT_ONE);
    assert(player_open_folder(&b, 0, 0, false));
    fill();
    assert(!eos && audio_fifo_level() > 0 && audio_fifo_level() < 24000);
    start = intervals;
    player_now(&np);
    assert(np.pos_ms == 0 && intervals == start);
    for (int i = 0; i < 200; i++)
    {
        assert(audio_fifo_level() >= 512);
        played += 512;
        fill();
        player_now(&np);
        assert(np.valid && np.pos_ms <= 12 && !eos);
    }
    assert(intervals > start + 100);
    assert(browser_open(&b, "build/empty"));
    lists();
    sessions();
    player_set_repeat(REPEAT_OFF);
    missing_tracks();
    lyric_tests();
    extern void catalog_tests(void);
    catalog_tests();
    puts("Player integration PASS: resume, allocation failure, corrupt MP3, EQ, mixed formats, short repeats, CUE, A-B, queue edits");
    return 0;
}
