// Playlists of other players: WPL, ASX and PLS, next to M3U and CUE.
#include "playlist.h"
#include <assert.h>
#include <iconv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern int music_list_format(const char *);
enum { M3U, M3U8, CUE, WPL, ASX, PLS };
static unsigned seed = 3, loaded;
static unsigned rnd(unsigned n)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed % n;
}

// "path (title, artist, album); " for every song
static const char *show(const music_queue_t *q)
{
    static char out[8192], path[512];
    char *p = out;
    *p = 0;
    for (int i = 0; i < q->count && p - out < 7000; i++)
    {
        song_t s;
        song_at(q, i, &s, path);
        p += sprintf(p, "%s", s.path);
        if (s.title || s.artist || s.album)
            p += sprintf(p, " (%s, %s, %s)", s.title ? s.title : "", s.artist ? s.artist : "", s.album ? s.album : "");
        p += sprintf(p, "; ");
    }
    return out;
}

static void damage(const char *data, size_t n, int format)
{
    char *copy = malloc(n + 1);
    for (int i = 0; i < 400; i++)
    {
        size_t size = i % 5 ? n : 1 + rnd(n);
        memcpy(copy, data, n);
        for (int k = rnd(6); k >= 0; k--) copy[rnd(size)] = rnd(2) ? rnd(256) : "<>&;\"'=/\\\n"[rnd(10)];
        music_queue_t q = {0};
        if (playlist_parse("sd:/Music/lists/", copy, size, format, &q))
        {
            loaded++;
            show(&q);
        }
        free(q.slots);
    }
    free(copy);
}

static void check(const char *text, int format, const char *want)
{
    static const char *const codes[] = {"UTF-8", "CP949", "UTF-16LE", "UTF-16BE"};
    static const char *const marks[] = {"\xEF\xBB\xBF", "", "\xFF\xFE", "\xFE\xFF"};
    char *out = malloc(strlen(text) * 2 + 8);
    for (int c = 0; c < 4; c++)
    {
        size_t left = strlen(text), room = left * 2, m = strlen(marks[c]);
        char *from = (char *)text, *to = out + m;
        memcpy(out, marks[c], m);
        iconv_t cd = iconv_open(codes[c], "UTF-8");
        assert(iconv(cd, &from, &left, &to, &room) != (size_t)-1);
        iconv_close(cd);
        music_queue_t q = {0};
        bool ok = playlist_parse("sd:/Music/lists/", out, to - out, format, &q);
        if (!ok || strcmp(show(&q), want))
        {
            printf("%s %d\nwant %s\ngot  %s\n", codes[c], ok, want, show(&q));
            abort();
        }
        free(q.slots);
        damage(out, to - out, format);
    }
    free(out);
}

int main(void)
{
    setbuf(stdout, NULL);
    assert(music_list_format("a.WPL") == WPL && music_list_format("b.asx") == ASX && music_list_format("c.Pls") == PLS);
    assert(music_list_format("a.m3u") == M3U && music_list_format("a.wpl.txt") == -1);
    check("<?wpl version=\"1.0\"?>\r\n<smil>\r\n    <head>\r\n"
          "        <meta name=\"Generator\" content=\"Microsoft Windows Media Player -- 12.0\"/>\r\n"
          "        <meta name=\"ItemCount\" content=\"3\"/>\r\n        <title>내 목록</title>\r\n    </head>\r\n"
          "    <body>\r\n        <seq>\r\n"
          "            <media src=\"..\\Rock &amp; Roll\\01 - Don&apos;t.mp3\" albumTitle=\"A &lt;1&gt;\" "
          "albumArtist=\"X\" trackTitle=\"Don&apos;t\" trackArtist=\"가수\" duration=\"2340\"/>\r\n"
          "            <media src=\"C:\\Users\\a\\Music\\b.mp3\" trackTitle=\"딴 곳\"/>\r\n"
          "            <media src=\"\\음악\\노래.flac\" cid=\"{1}\"/>\r\n"
          "            <media src=\"사진.jpg\"/><media src='같은 폴더.wma'/>\r\n"
          "        </seq>\r\n    </body>\r\n</smil>\r\n", WPL,
          "sd:/Music/Rock & Roll/01 - Don't.mp3 (Don't, 가수, A <1>); sd:/음악/노래.flac (, , ); "
          "sd:/Music/lists/같은 폴더.wma (, , ); ");
    check("<asx version = \"3.0\">\n<TITLE>목록</TITLE>\n<Entry>\n<Title>첫 곡\n</Title><Author>가수</Author>\n"
          "<Ref href = \"a.mp3\" />\n</Entry>\n<entry><ref HREF='mms://x/live.wma'/></entry>\n"
          "<entry>\n<ref href=\"sd:/b/c.ogg\"/><title>뒤</title></entry><entry><ref href=\"d.mp3\"/></entry></asx>\n", ASX,
          "sd:/Music/lists/a.mp3 (첫 곡, 가수, ); sd:/b/c.ogg (, , ); sd:/Music/lists/d.mp3 (, , ); ");
    check("[playlist]\r\nFile1=..\\한 곡.mp3\r\nTitle1=한 곡 = 하나\r\nLength1=183\r\n"
          "File2=http://example.com/stream.mp3\r\nTitle2=방송\r\nfile3 = b.flac\r\nTitle3=\r\n"
          "File4=b.flac\r\nTitle4=넷\r\nNumberOfEntries=4\r\nVersion=2\r\n", PLS,
          "sd:/Music/한 곡.mp3 (한 곡 = 하나, , ); sd:/Music/lists/b.flac (, , ); sd:/Music/lists/b.flac (넷, , ); ");
    check("#EXTM3U\n#EXTINF:1,<제목>\na.mp3\n", M3U, "sd:/Music/lists/a.mp3 (<제목>, , ); ");

    // A list in one line, with elements longer than the line buffer
    char *text = malloc(1 << 20), *p = text;
    p += sprintf(p, "<smil><meta content=\"%*s\"/>", 5000, "x");
    for (int i = 0; i < 3000; i++) p += sprintf(p, "<media src=\"%04d.mp3\" trackTitle=\"T%d\"/>", i, i);
    p += sprintf(p, "<media src=\"%*s.mp3\"/><media src=\"last.mp3\"/></smil>", 3000, "y");
    music_queue_t q = {0};
    assert(playlist_parse("fat:/", text, p - text, WPL, &q) && q.count == 3001);
    char path[512];
    song_t s;
    song_at(&q, 2999, &s, path);
    assert(!strcmp(path, "fat:/2999.mp3") && !strcmp(s.title, "T2999"));
    song_at(&q, 3000, &s, path);
    assert(!strcmp(path, "fat:/last.mp3"));
    free(q.slots);
    q = (music_queue_t){0};
    assert(!playlist_parse("fat:/", "<smil></smil>", 13, WPL, &q) && !playlist_parse("fat:/", "a.mp3", 5, 6, &q));
    FILE *f = fopen("mix.wpl", "wb");
    assert(f && fwrite(text, 1, p - text, f) == (size_t)(p - text) && !fclose(f));
    assert(playlist_load("./mix.wpl", &q, NULL) && q.count == 3001 && !unlink("mix.wpl"));
    free(q.slots);
    free(text);
    printf("WPL, ASX, PLS and M3U in 4 encodings, %u damaged lists opened PASS\n", loaded);
}
