// Film subtitles: every format in every encoding, the choice of the file,
// lines and languages, and damaged copies. Runs in an empty directory.
// usage: test_subtitle [damaged copies of each file] [seed]
#include "subtitle.h"
#include "preferences.h"
#include "utext.h"
#include "view_stream.h"
#include <assert.h>
#include <iconv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

bool language_en;
static unsigned seed = 7, pumps, opened;
static int rounds = 60;
static unsigned rnd(unsigned n)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed % n;
}
static void pump(void) { pumps++; }

// Half-width letters are 6 pixels wide, all others 12.
static int one(const char **s)
{
    unsigned char c = *(*s)++;
    while ((**s & 0xC0) == 0x80) ++*s;
    return c < 0x80 ? 6 : 12;
}
int utext_width_font(int font, const char *s)
{
    int w = 0;
    while (*s) w += one(&s);
    return w + font;
}
int utext_fit(int font, const char *s, int w)
{
    const char *p = s, *q = s;
    int x = font;
    while (*q && (x += one(&q)) <= w) p = q;
    return p - s;
}

static void put(const char *name, const void *data, size_t n)
{
    FILE *f = fopen(name, "wb");
    assert(f && fwrite(data, 1, n, f) == n && !fclose(f));
}

static bool valid(const char *s)
{
    iconv_t cd = iconv_open("UTF-16LE", "UTF-8");
    char out[4096], *to = out, *from = (char *)s;
    size_t left = strlen(s), room = sizeof(out);
    bool ok = iconv(cd, &from, &left, &to, &room) != (size_t)-1;
    iconv_close(cd);
    return ok;
}

// "1000 text|second line; 2000 -; " for every change up to a time.
static const char *timeline(uint32_t end, unsigned step)
{
    static char out[1 << 16];
    char *p = out;
    int last = -1;
    *p = 0;
    for (uint32_t t = 0; t <= end; t += step)
    {
        int cue = subtitle_find(t);
        if (cue == last) continue;
        last = cue;
        const char *s = cue < 0 ? "-" : subtitle_text(cue);
        assert(cue >= -1 && *s && valid(s) && strlen(s) < 1000);
        if (p - out > (int)sizeof(out) - 1200) p = out;
        p += sprintf(p, "%u ", t);
        int rows = 1, start = p - out;
        for (; *s; s++)
        {
            *p++ = *s == '\n' ? '|' : *s;
            rows += *s == '\n';
        }
        *p = 0;
        char line[1000];
        for (char *q = out + start, *e; q; q = e ? e + 1 : NULL)
        {
            e = strchr(q, '|');
            int n = e ? e - q : (int)strlen(q);
            memcpy(line, q, n);
            line[n] = 0;
            if (rows > 2 || utext_width_font(0, line) > SUBTITLE_WIDTH)
            {
                printf("%d rows, too wide: %s\n", rows, out + start);
                abort();
            }
        }
        strcpy(p, "; ");
        p += 2;
    }
    return out;
}

static void expect(const char *what, const char *want)
{
    const char *got = timeline(30000, 10);
    if (strcmp(got, want))
    {
        printf("%s\nwant %s\ngot  %s\n", what, want, got);
        abort();
    }
}

static size_t convert(const char *to, const char *s, size_t n, char *out, size_t cap)
{
    iconv_t cd = iconv_open(to, "UTF-8");
    assert(cd != (iconv_t)-1);
    char *from = (char *)s, *at = out;
    assert(iconv(cd, &from, &n, &at, &cap) != (size_t)-1);
    iconv_close(cd);
    return at - out;
}

// Damaged copies must open or fail, never crash, hang or show a broken line.
static void damage(const char *name, const char *data, size_t n)
{
    char *copy = malloc(n + 64);
    for (int i = 0; i < rounds; i++)
    {
        size_t size = n;
        memcpy(copy, data, n);
        for (int k = rnd(8); k >= 0; k--)
        {
            size_t at = rnd(size), len = rnd(40);
            switch (rnd(5))
            {
            case 0: copy[at] = rnd(256); break;
            case 1: size = at + 1; break;
            case 2:                                     // Lost bytes
                if (at + len < size) { memmove(copy + at, copy + at + len, size - at - len); size -= len; }
                break;
            case 3: copy[at] = "<>&;{}\\:-.,\n\r /!\"0"[rnd(19)]; break;
            case 4:                                     // Doubled bytes
                if (at + len < size) memcpy(copy + at, copy + rnd(size - len), len);
                break;
            }
        }
        put(name, copy, size);
        if (subtitle_open("./film.avi", rnd(4) ? pump : NULL))
        {
            opened++;
            assert(subtitle_languages() >= 1 && subtitle_languages() <= 8);
            for (int l = 0; l < subtitle_languages(); l++)
            {
                subtitle_language(l);
                timeline(30000, 130);
                for (int k = 0; k < 10; k++) subtitle_text(subtitle_find(rnd(400000000)));
            }
        }
    }
    free(copy);
}

static void check(const char *name, const char *text, const char *want)
{
    static const char *const codes[] = {"UTF-8", "CP949", "UTF-16LE", "UTF-16BE"};
    static const char *const marks[] = {"\xEF\xBB\xBF", "", "\xFF\xFE", "\xFE\xFF"};
    size_t n = strlen(text);
    char *lines = malloc(2 * n + 1), *out = malloc(6 * n + 8);
    for (int ends = 0; ends < 3; ends++)
    {
        size_t len = 0;
        for (const char *p = text; *p; p++)
        {
            if (*p == '\n' && ends) lines[len++] = '\r';
            if (*p != '\n' || ends < 2) lines[len++] = *p;
        }
        for (int c = 0; c < 4; c++)
            for (int mark = 0; mark < 2; mark++)
            {
                size_t m = mark ? strlen(marks[c]) : 0;
                memcpy(out, marks[c], m);
                m += convert(codes[c], lines, len, out + m, 6 * n);
                put(name, out, m);
                char what[80];
                sprintf(what, "%s %s ends %d mark %d", name, codes[c], ends, mark);
                if (!subtitle_open("./film.avi", pump)) { puts(what); abort(); }
                expect(what, want);
                damage(name, out, m);
            }
    }
    subtitle_close();
    assert(!unlink(name));
    free(lines);
    free(out);
}

static const char sami[] =
    "<SAMI>\n<HEAD>\n<TITLE>제목 1</TITLE>\n<STYLE TYPE=\"text/css\">\n<!--\n"
    "P { margin-left:8pt; font-size:14pt; }\n.KRCC { Name:한국어; lang:ko-KR; SAMIType:CC; }\n"
    ".ENCC { name: 'English subs' ; Lang : en-US ;}\n#STDPrn { Name:Standard; }\n-->\n</STYLE>\n</HEAD>\n<BODY>\n"
    "<!-- made by <SYNC Start=1> nobody -->\n"
    "<SYNC Start=1000><P Class=KRCC>\n첫 번째 줄<br>두 번째&nbsp;줄\n"
    "<SYNC Start=3000><P Class=KRCC>&nbsp;\n"
    "<sync start=\"4000\" ><p class='krcc' id=x><font color=#ff0000>빨간 <b>글자</b></font> &lt;3 &amp; &#44032;\n"
    "<SYNC Start=8000><P Class=KRCC>시간이 앞선 줄\n"        // Not in order
    "<SYNC Start=6000><P Class=KRCC>- 누구?\n<P Class=KRCC>- 나야\n"
    "<SYNC Start=9500><P Class=KRCC\n닫지 않은 태그 < 3 <나>\n"
    "<SYNC Start=11000><P>&nbsp\n"
    "<SYNC Start=12000><P Class=KRCC>\n</P></SYNC>\n"
    "<SYNC Start=1200><P Class=ENCC>First line\n<SYNC Start=2500><P Class=ENCC>&nbsp;\n"
    "<SYNC Start=9000 End=9400><P Class=ENCC>Short<BR><BR>\n"
    "<SYNC Start=x><P Class=ENCC>lost\n<SYNC Start=99999999999><P Class=ENCC>lost\n"
    "</BODY>\n</SAMI>\n";

static void formats(void)
{
    language_en = false;
    check("film.smi", sami,
          "1000 첫 번째 줄|두 번째 줄; 3000 -; 4000 빨간 글자 <3 & 가; 6000 - 누구?|- 나야; "
          "8000 시간이 앞선 줄; 9500 닫지 않은 태그 < 3 <나>; 11000 -; ");
    language_en = true;
    check("film.smi", sami, "1200 First line; 2500 -; 9000 Short; 9400 -; ");
    language_en = false;
    // No classes, no header, a comment and tags that never end
    check("film.smi", "<SYNC Start=500>하나<SYNC Start=1500>둘<!-- 끝없는 설명\n<SYNC Start=2000><P>셋<br\n",
          "500 하나; 1500 둘; 2000 셋; 12000 -; ");
    check("film.srt",
          "1\n00:00:01,000 --> 00:00:02,500\n<i>기울임</i> {\\an8}글자\n둘째 줄\n\n"
          "2\n00:00:03.000 --> 00:00:04.000 X1:10 X2:20\n<웃음> a < b &amp; c\n"
          "3\n0:00:05,5 -> 0:00:06,0\n\n첫 줄 비움\n\n1984\n\n"
          "4\n00:00:06,900 --> 00:00:06,100\n<font color=\"red\">끝이 앞섬\n\n"
          "00:00:12,000 --> 00:00:13,000\n번호 없음",
          "1000 기울임 글자|둘째 줄; 2500 -; 3000 <웃음> a < b & c; 4000 -; 5500 첫 줄 비움|1984; 6000 -; "
          "6900 끝이 앞섬; 9900 -; 12000 번호 없음; 13000 -; ");
    check("film.ass",
          "[Script Info]\nTitle: x\n[V4+ Styles]\nFormat: Name, Fontname\nStyle: Default,Arial\n[Events]\n"
          "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
          "Dialogue: 0,0:00:05.00,0:00:06.00,Default,,0,0,0,,뒤, 쉼표\n"
          "Comment: 0,0:00:01.00,0:00:09.00,Default,,0,0,0,,설명\n"
          "Dialogue: 0,0:00:01.00,0:00:02.50,Default,,0,0,0,,{\\pos(1,2)\\fad(3,4)}첫 줄\\N둘째\\h줄\n"
          "Dialogue: 1,0:00:01.00,0:00:02.50,Default,,0,0,0,,{\\p1}m 0 0 l 1 1{\\p0}\n"
          "Dialogue: 1,0:00:01.00,0:00:02.50,Default,,0,0,0,,첫 줄\\N둘째 줄\n"
          "Dialogue: 0,0:00:07.00,0:00:07.00,Default,,0,0,0,,없음\nDialogue: 0,oops\n"
          "Dialogue: 0,0:00:08.00,0:00:09.00,Default,,0,0,0,,{열린 괄호 \\x\n",
          "1000 첫 줄|둘째 줄; 2500 -; 5000 뒤, 쉼표; 6000 -; 8000 {열린 괄호 \\x; 9000 -; ");
    check("film.ssa",
          "[Script Info]\nScriptType: v4.00\n[Events]\nFormat: Marked, End, Start, Text\n"
          "Dialogue: Marked=0,0:00:02.00,0:00:01.00,가,나\n",
          "1000 가,나; 2000 -; ");
    check("film.vtt",
          "WEBVTT - 제목\n\nSTYLE\n::cue { color: red }\n\nNOTE 00:01\n설명\n\nintro\n"
          "00:01.000 --> 00:02.000 align:start\n<v 지민>안녕<00:00:01.500><c.loud> 모두</c>\n&lrm;둘째&nbsp;줄\n\n"
          "NOTE\n숨은 글\n\n00:00:03.000 --> 00:00:04.000\n끝\n",
          "1000 안녕 모두|둘째 줄; 2000 -; 3000 끝; 4000 -; ");
    // The contents decide when the extension is wrong
    check("film.smi", "1\n00:00:01,000 --> 00:00:02,000\n바뀐 이름\n", "1000 바뀐 이름; 2000 -; ");
    // One damaged character does not change the encoding
    const char *broken = "1\n00:00:01,000 --> 00:00:02,000\n가나다라마바사아자차카타\xEA\xB0 끝\n";
    put("film.srt", broken, strlen(broken));
    assert(subtitle_open("./film.avi", NULL));
    expect("broken", "1000 가나다라마바사아자차카타?? 끝; 2000 -; ");
    const char *latin = "1\n00:00:01,000 --> 00:00:02,000\nD\xE9j\xE0 vu, l\x92\xE9t\xE9\n";
    put("film.srt", latin, strlen(latin));
    assert(subtitle_open("./film.avi", NULL));
    expect("latin", "1000 Déjà vu, l’été; 2000 -; ");
    assert(!unlink("film.srt"));
}

static void lines(void)
{
#define SRT(text) "1\n00:00:01,000 --> 00:00:09,000\n" text "\n"
    static const struct { const char *text, *want; } cases[] = {
        // 39 letters fit. Two lines of similar width
        {SRT("The quick brown fox jumps over the lazy dogs."),
         "1000 The quick brown fox jumps|over the lazy dogs.; 9000 -; "},
        {SRT("짧은 첫 줄\n그리고 화면보다 넓어서 다시 나누어야 하는 둘째 줄"),
         "1000 짧은 첫 줄 그리고 화면보다 넓어서|다시 나누어야 하는 둘째 줄; 9000 -; "},
        // Speakers keep their lines, the rest follows on the next page
        {SRT("- 이 사람의 말은 한 줄에 다 들어가지 않습니다 그래서\n- 다음 쪽"),
         "1000 - 이 사람의 말은 한 줄에 다|들어가지 않습니다 그래서; 5000 - 다음 쪽; 9000 -; "},
        {SRT("one\ntwo\nthree"), "1000 one two three; 9000 -; "},
        {SRT("three lines that all fit\nbut not as one line\nor as a pair"),
         "1000 three lines that all fit but|not as one line or as a pair; 9000 -; "},
        // No spaces at all
        {SRT("日本語字幕日本語字幕日本語字幕日本語字幕"), "1000 日本語字幕日本語字幕日本語字幕日本語字|幕; 9000 -; "},
        // Overlap: two at a time, the new one alone when there is no room
        {"1\n00:00:01,000 --> 00:00:05,000\nA\n\n2\n00:00:02,000 --> 00:00:03,000\nB\n\n"
         "3\n00:00:02,500 --> 00:00:04,000\nC\n",
         "1000 A; 2000 A|B; 2500 B|C; 3000 A|C; 4000 A; 5000 -; "},
        {"1\n00:00:01,000 --> 00:00:05,000\nA\nB\n\n2\n00:00:02,000 --> 00:00:03,000\nC\n\n",
         "1000 A|B; 2000 C; 3000 A|B; 5000 -; "},
        {"1\n00:00:01,000 --> 00:00:05,000\nA\nB\n\n2\n00:00:01,000 --> 00:00:05,000\nC\n\n",
         "1000 A|B; 3000 C; 5000 -; "},
        // Careless ends
        {"1\n00:00:01,000 --> 00:00:03,100\nA\n\n2\n00:00:03,000 --> 00:00:04,000\nB\n\n",
         "1000 A; 3000 B; 4000 -; "},
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(*cases); i++)
    {
        put("film.srt", cases[i].text, strlen(cases[i].text));
        assert(subtitle_open("./film.avi", NULL));
        expect(cases[i].text, cases[i].want);
        // Any order of times gives the same answers
        for (int k = 0; k < 300; k++)
        {
            uint32_t t = rnd(10000);
            int cue = subtitle_find(t);
            char *want = strdup(cue < 0 ? "" : subtitle_text(cue));
            for (int back = 0; back < 3; back++) subtitle_find(rnd(10000));
            if (rnd(2)) subtitle_layout(FONT_12, SUBTITLE_WIDTH);
            assert(subtitle_find(t) == cue && (cue < 0 || !strcmp(subtitle_text(cue), want)));
            free(want);
        }
    }
    subtitle_shift(400);
    subtitle_shift(100);
    assert(subtitle_offset() == 500);
    expect("later", "1500 A; 3500 B; 4500 -; ");
    subtitle_shift(-2000);
    expect("earlier", "0 A; 1500 B; 2500 -; ");
    subtitle_shift(-900000);
    assert(subtitle_offset() == -60000 && subtitle_find(0xFFFFFFFF) == -1);
    assert(subtitle_open("./film.avi", NULL) && !subtitle_offset());
    // A narrow box still ends
    char text[2000] = "1\n00:00:01,000 --> 00:00:09,000\n";
    for (int i = 0; i < 300; i++) strcat(text, i % 3 ? "가" : "i");
    put("film.srt", text, strlen(text));
    assert(subtitle_open("./film.avi", NULL));
    for (int w = 0; w < 300; w += 7)
    {
        subtitle_layout(FONT_16, w);
        for (uint32_t t = 0; t < 10000; t += 100)
            if (subtitle_find(t) >= 0) assert(valid(subtitle_text(subtitle_find(t))));
    }
    subtitle_layout(FONT_12, SUBTITLE_WIDTH);
    assert(!unlink("film.srt"));
}

static void names(void)
{
    static const char *const order[] = {    // Best first with a Korean interface
        "Film.KOR.smi", "film_ko.srt", "film [Korean].vtt", "film.smi", "FILM.SRT", "film.ass", "film.ssa",
        "film.vtt", "film.en.smi", "film-eng.srt", "film.forced.srt",
    };
    static const char *const never[] = {
        "film.2.smi", "film2.smi", "film-2.smi", "film.txt", "fil.smi", "film", "film.a.b.c.smi", "other.smi",
    };
    enum { N = sizeof(order) / sizeof(*order) };
    char body[100];
    for (unsigned i = 0; i < sizeof(never) / sizeof(*never); i++)
    {
        int n = sprintf(body, "1\n00:00:01,000 --> 00:00:02,000\nwrong %u\n", i);
        put(never[i], body, n);
    }
    assert(!subtitle_open("./film.avi", pump) && subtitle_find(1500) == -1 && !subtitle_languages());
    for (int i = N - 1; i >= 0; i--)
    {
        int n = sprintf(body, "1\n00:00:01,000 --> 00:00:02,000\n%s\n", order[i]);
        put(order[i], body, n);
        language_en = false;
        assert(subtitle_open("./film.avi", pump) && !strcmp(subtitle_text(subtitle_find(1500)), order[i]));
        assert(subtitle_languages() == 1);
        language_en = true;
        assert(subtitle_open("./film.avi", pump));
        if (i < 9) assert(!strcmp(subtitle_text(subtitle_find(1500)), "film.en.smi"));
    }
    language_en = false;
    // A damaged or empty best file gives way to the next one
    put(order[0], "\0\1\2", 3);
    assert(subtitle_open("./film.avi", pump) && !strcmp(subtitle_text(subtitle_find(1500)), order[1]));
    view_set_cancelled(true);
    assert(!subtitle_open("./film.avi", pump));
    view_set_cancelled(false);
    assert(!subtitle_open("film.avi", pump) && !subtitle_open("./", pump) && !subtitle_open("./.avi", pump));
    assert(!subtitle_open("./no folder/film.avi", pump));
    for (int i = 0; i < N; i++) assert(!unlink(order[i]));
    for (unsigned i = 0; i < sizeof(never) / sizeof(*never); i++) assert(!unlink(never[i]));
}

static void languages(void)
{
    put("film.smi", sami, strlen(sami));
    assert(subtitle_open("./film.avi", pump) && subtitle_languages() == 2 && subtitle_current() == 0);
    assert(!strcmp(subtitle_language_name(0), "한국어") && !strcmp(subtitle_language_name(1), "English subs"));
    assert(!*subtitle_language_name(2) && !*subtitle_language_name(-1));
    subtitle_language(1);
    assert(subtitle_current() == 1 && !strcmp(subtitle_text(subtitle_find(1500)), "First line"));
    subtitle_language(5);
    assert(subtitle_current() == 1);
    assert(!unlink("film.smi"));
}

// Two languages one behind the other, close to the largest file.
static void large(void)
{
    char *text = malloc(3 << 20), *p = text;
    int cues = 0;
    for (int part = 0; part < 2; part++)
    {
        p += sprintf(p, "<P Class=X%d>", part);
        for (int i = 0; p - text < (part + 1) * 1000000; i++, cues++)
            p += sprintf(p, "<SYNC Start=%d><P Class=X%d>자막 %d<SYNC Start=%d><P>&nbsp;\n", i * 1000, part, i,
                         i * 1000 + 700);
    }
    put("film.smi", text, p - text);
    unsigned before = pumps;
    assert(subtitle_open("./film.avi", pump) && subtitle_languages() == 2 && pumps - before > 500);
    int shown = 0;
    char want[40];
    for (int l = 0; l < 2; l++)
    {
        subtitle_language(l);
        for (int i = 0; i < cues / 2 - 2000; i += 97, shown++)
        {
            sprintf(want, "자막 %d", i);
            assert(!strcmp(subtitle_text(subtitle_find(i * 1000 + 300)), want));
            assert(subtitle_find(i * 1000 + 800) == -1);
        }
    }
    // Shorter than its table: the second pass has the exact size
    p = text;
    for (int i = 0; i < 20000; i++) p += sprintf(p, "0:%d->0:%d\na\n", i, i + 1);
    put("film.smi", text, p - text);
    assert(!subtitle_open("./film.avi", pump) || subtitle_find(5500) >= 0);
    put("film.srt", text, p - text);
    assert(!unlink("film.smi") && subtitle_open("./film.avi", pump) && subtitle_find(5500) >= 0);
    memset(text, ' ', 2 << 20);
    put("film.srt", text, (2 << 20) + 1);
    assert(!subtitle_open("./film.avi", pump));
    assert(!unlink("film.srt"));
    free(text);
    printf("%d cues in one file, %d looked up\n", cues, shown);
}

int main(int argc, char **argv)
{
    setbuf(stdout, NULL);
    if (argc > 1) rounds = atoi(argv[1]);
    if (argc > 2) seed = atoi(argv[2]);
    formats();
    lines();
    names();
    languages();
    large();
    subtitle_close();
    assert((rounds < 20 || opened > 1000) && subtitle_find(0) == -1 && !*subtitle_text(3));
    printf("Subtitles in 4 formats and 5 encodings, %u damaged files opened PASS\n", opened);
}
