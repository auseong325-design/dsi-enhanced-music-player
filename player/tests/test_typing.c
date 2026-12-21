// Stylus keyboard line editing: two-set Hangul composition, jamo-aware
// deletion, UTF-8 caret, buffer limits and the live search fold.
#include "typing.h"
#include "keycaps.h"
#include "catalog.h"
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static char text[97];
static type_edit_t e;
static int checks;

static void reset(size_t cap)
{
    memset(text, 0, sizeof(text));
    e = (type_edit_t){text, cap, 0, false};
}

// Every UTF-8 character of keys is one keycap.
static bool keys(const char *k)
{
    bool ok = true;
    while (*k)
    {
        char one[5] = {0};
        int n = 1;
        while (((uint8_t)k[n] & 0xc0) == 0x80) n++;
        memcpy(one, k, n);
        ok &= type_put(&e, one);
        k += n;
    }
    return ok;
}

static void expect(const char *typed, const char *shown)
{
    reset(sizeof(text));
    assert(keys(typed));
    if (strcmp(text, shown)) { fprintf(stderr, "%s -> %s, expected %s\n", typed, text, shown); assert(0); }
    assert(e.caret == (int)strlen(shown));
    checks++;
}

static void erase_to(const char *shown, bool composing)
{
    assert(type_erase(&e));
    if (strcmp(text, shown) || e.composing != composing)
    {
        fprintf(stderr, "erase -> %s (%d), expected %s\n", text, e.composing, shown);
        assert(0);
    }
    checks++;
}

static void encode(uint32_t c, char *out)
{
    out[0] = (char)(0xe0 | c >> 12);
    out[1] = (char)(0x80 | (c >> 6 & 63));
    out[2] = (char)(0x80 | (c & 63));
    out[3] = 0;
}

static void composition(void)
{
    expect("ㅎㅏㄴㄱㅡㄹ", "한글");
    assert(e.composing);
    expect("ㄱㅗㅏ", "과");
    expect("ㄱㅗㅐ", "괘");
    expect("ㅇㅗㅣ", "외");
    expect("ㅁㅜㅓ", "뭐");
    expect("ㅇㅜㅔ", "웨");
    expect("ㅇㅜㅣ", "위");
    expect("ㅇㅡㅣ", "의");
    expect("ㄱㅏㄱㅅ", "갃");
    expect("ㅇㅏㄴㅈ", "앉");
    expect("ㅁㅏㄴㅎ", "많");
    expect("ㄷㅏㄹㄱ", "닭");
    expect("ㅅㅏㄹㅁ", "삶");
    expect("ㅇㅕㄹㅂ", "엷");
    expect("ㄱㅗㄹㅅ", "곬");
    expect("ㅎㅏㄹㅌ", "핥");
    expect("ㅇㅡㄹㅍ", "읊");
    expect("ㅇㅏㄹㅎ", "앓");
    expect("ㄱㅏㅂㅅ", "값");
    // A final moves before a vowel, a double final splits.
    expect("ㄷㅏㄹㄱㅏ", "달가");
    expect("ㅇㅣㄹㄱㅇㅓ", "읽어");
    expect("ㄱㅏㅂㅅㅣ", "갑시");
    expect("ㅂㅏㄹㅏㅁ", "바람");
    expect("ㄲㅏㄲㅏ", "까까");
    expect("ㅇㅣㅆㅇㅓ", "있어");
    expect("ㅇㅣㅆㅓ", "이써");
    expect("ㄱㅏㄸㅏ", "가따");    // ㄸ ㅃ ㅉ are never finals
    expect("ㅂㅏㅃ", "바ㅃ");
    expect("ㅎㅏㄴㄱㅜㄱㅇㅓ", "한국어");
    // Initials stay apart for initial searches, also pairs that make a final.
    expect("ㅇㄹ", "ㅇㄹ");
    expect("ㄱㅅ", "ㄱㅅ");
    expect("ㄹㄱ", "ㄹㄱ");
    expect("ㅇㄹㅏ", "ㅇ라");
    // Lone vowels.
    expect("ㅗㅏ", "ㅘ");
    expect("ㅏㅏ", "ㅏㅏ");
    expect("ㅏㄱ", "ㅏㄱ");
    expect("ㅘㅏ", "ㅘㅏ");
    // A vowel after a complex vowel starts again.
    expect("ㄱㅘㅏ", "과ㅏ");
    expect("ㄱㅏㅏ", "가ㅏ");
    // Anything other than a jamo closes the syllable.
    expect("ㅎㅏ1ㅏ", "하1ㅏ");
    expect("ㅎㅏ ㄴㅏ", "하 나");
    expect("ab", "ab");
    expect("ㄱa", "ㄱa");
    expect("·", "·");
}

static void deletion(void)
{
    reset(sizeof(text));
    assert(keys("ㄷㅏㄹㄱ"));
    erase_to("달", true);
    erase_to("다", true);
    erase_to("ㄷ", true);
    erase_to("", false);
    assert(!type_erase(&e) && !e.composing);
    reset(sizeof(text));
    assert(keys("ㄱㅗㅏ"));
    erase_to("고", true);
    erase_to("ㄱ", true);
    reset(sizeof(text));
    assert(keys("ㅗㅏ"));
    erase_to("ㅗ", true);
    erase_to("", false);
    reset(sizeof(text));
    assert(keys("ㄲㅏㅆ"));
    erase_to("까", true);
    erase_to("ㄲ", true);
    // A closed syllable is removed whole, then the next one too.
    reset(sizeof(text));
    assert(keys("ㅎㅏㄴㄱㅡㄹ"));
    type_commit(&e);
    erase_to("한", false);
    erase_to("", false);
    // After the open syllable is gone, older syllables are closed.
    reset(sizeof(text));
    assert(keys("ㅎㅏㄴㅎ") && !strcmp(text, "핞"));
    erase_to("한", true);
    erase_to("하", true);
    erase_to("ㅎ", true);
    erase_to("", false);
    reset(sizeof(text));
    assert(keys("ㅎㅏㄴㄱㅡ"));
    erase_to("한ㄱ", true);
    erase_to("한", false);
    erase_to("", false);
    reset(sizeof(text));
    assert(keys("a·b"));
    erase_to("a·", false);
    erase_to("a", false);
}

// Every syllable is reachable from its keys and leaves one jamo per erase.
static void every_syllable(void)
{
    static const char *const initial[19] = {"ㄱ","ㄲ","ㄴ","ㄷ","ㄸ","ㄹ","ㅁ","ㅂ","ㅃ","ㅅ","ㅆ","ㅇ","ㅈ","ㅉ","ㅊ","ㅋ","ㅌ","ㅍ","ㅎ"};
    static const char *const vowel[21] = {"ㅏ","ㅐ","ㅑ","ㅒ","ㅓ","ㅔ","ㅕ","ㅖ","ㅗ","ㅗㅏ","ㅗㅐ","ㅗㅣ","ㅛ","ㅜ","ㅜㅓ","ㅜㅔ","ㅜㅣ","ㅠ","ㅡ","ㅡㅣ","ㅣ"};
    static const char *const final[28] = {"","ㄱ","ㄲ","ㄱㅅ","ㄴ","ㄴㅈ","ㄴㅎ","ㄷ","ㄹ","ㄹㄱ","ㄹㅁ","ㄹㅂ","ㄹㅅ","ㄹㅌ","ㄹㅍ","ㄹㅎ","ㅁ","ㅂ","ㅂㅅ","ㅅ","ㅆ","ㅇ","ㅈ","ㅊ","ㅋ","ㅌ","ㅍ","ㅎ"};
    int count = 0;
    for (int l = 0; l < 19; l++)
        for (int v = 0; v < 21; v++)
            for (int t = 0; t < 28; t++)
            {
                char typed[32], want[4];
                snprintf(typed, sizeof(typed), "%s%s%s", initial[l], vowel[v], final[t]);
                encode(0xac00 + (l * 21 + v) * 28 + t, want);
                reset(sizeof(text));
                assert(keys(typed) && !strcmp(text, want) && e.composing && e.caret == 3);
                int steps = 0;
                for (const char *p = typed; *p; p += 3) steps++;
                for (int i = 0; i < steps; i++) assert(type_erase(&e));
                assert(!*text && !e.caret && !e.composing);
                // Before a vowel the last consonant starts the next syllable.
                if (t)
                {
                    reset(sizeof(text));
                    assert(keys(typed) && keys("ㅏ") && strlen(text) == 6);
                }
                count++;
            }
    assert(count == 11172);
    checks += count;
}

static void caret(void)
{
    reset(sizeof(text));
    assert(keys("ㅎㅏㄴㄱㅡㄹ"));
    assert(type_step(&e, -1) && e.caret == 3 && !e.composing);
    assert(keys("ㄴㅏ") && !strcmp(text, "한나글") && e.caret == 6 && e.composing);
    assert(keys("ㄹ") && !strcmp(text, "한날글"));
    // The final moves only inside the open syllable, never into the tail.
    assert(keys("ㅏ") && !strcmp(text, "한나라글") && e.caret == 9);
    erase_to("한나ㄹ글", true);
    erase_to("한나글", false);
    assert(e.caret == 6);
    assert(type_step(&e, 1) && e.caret == 9);
    assert(!type_step(&e, 1) && e.caret == 9);
    assert(keys(" A") && !strcmp(text, "한나글 A"));
    assert(type_step(&e, -1) && type_step(&e, -1) && type_step(&e, -1) && e.caret == 6);
    erase_to("한글 A", false);
    assert(e.caret == 3);
    assert(type_step(&e, -1) && !type_step(&e, -1) && !e.caret);
    assert(!type_erase(&e) && !strcmp(text, "한글 A")); // nothing before the caret
    // Seek snaps to a character start and closes the syllable.
    reset(sizeof(text));
    assert(keys("ㄱㅏㄴㅏ"));
    type_seek(&e, 4);
    assert(e.caret == 3 && !e.composing);
    type_seek(&e, 99);
    assert(e.caret == 6);
    type_seek(&e, -5);
    assert(e.caret == 0);
    // A caret left inside a character by a caller is repaired first.
    e.caret = 5;
    e.composing = true;
    assert(keys("x") && !strcmp(text, "가x나"));
    checks++;
}

static void limits(void)
{
    // Two syllables and the NUL.
    reset(7);
    assert(keys("ㄱㅏㄴㅏ") && !strcmp(text, "가나"));
    assert(keys("ㄷ") && !strcmp(text, "가낟"));      // same length
    assert(!keys("ㅏ") && !strcmp(text, "가낟") && e.caret == 6 && e.composing);
    assert(!type_put(&e, "a") && !strcmp(text, "가낟"));
    assert(!keys("ㄱ") && !strcmp(text, "가낟"));     // ㄷ+ㄱ: no double final, no room
    reset(7);
    assert(keys("ㄱㅏ") && keys("ㄴ") && !strcmp(text, "간"));
    assert(keys("ㅏ") && !strcmp(text, "가나"));
    reset(7);
    assert(keys("ㄱㅏ") && keys("ㄴ") && keys("ㅎ") && !strcmp(text, "갆"));
    assert(keys("ㅏ") && !strcmp(text, "간하"));
    // 96 bytes: the last free byte takes an ASCII key, not a jamo.
    reset(sizeof(text));
    for (int i = 0; i < 95; i++) assert(type_put(&e, "a"));
    assert(!type_put(&e, "ㄱ") && type_put(&e, "a") && !type_put(&e, "a"));
    assert(strlen(text) == 96 && e.caret == 96);
    assert(type_step(&e, -1) && !type_put(&e, "b") && text[95] == 'a');
    assert(!type_put(&e, "") && !type_put(&e, NULL) && !type_put(NULL, "a"));
    checks++;
}

static void legends(void)
{
    // Each Korean keycap is one compatibility jamo or ASCII punctuation, each
    // Latin and symbol keycap commits its text unchanged.
    for (int page = KBD_KO; page <= KBD_SYMBOL; page++)
        for (int shifted = 0; shifted < 2; shifted++)
            for (int id = 0; id < CAP_COUNT; id++)
            {
                const char *g = keycap_glyph(page, shifted, id);
                bool printable = id < CAP_DEL && id != CAP_SHIFT;
                assert(printable == (*g != 0) || id == CAP_SPACE);
                if (!*g) continue;
                reset(sizeof(text));
                assert(type_put(&e, g) && !strcmp(text, g));
                bool jamo = (uint8_t)g[0] == 0xe3 && strlen(g) == 3;
                assert(e.composing == jamo);
                assert(!jamo || (page == KBD_KO && id >= 10));
                checks++;
            }
    // Geometry: 45 keys, no overlap, edge to edge per row.
    for (int i = 0; i < CAP_COUNT; i++)
    {
        keycap_box_t a = keycap_box(i);
        assert(a.w > 0 && a.h > 0 && a.x >= 0 && a.x + a.w <= 256 && a.y >= CAP_INPUT_BOTTOM && a.y + a.h <= 192);
        for (int j = i + 1; j < CAP_COUNT; j++)
        {
            keycap_box_t b = keycap_box(j);
            assert(a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y);
        }
    }
}

static int hits(const char *typed, bool live, const char *const *titles, int count)
{
    music_query_t q;
    int (*compile)(music_query_t *, const char *) = live ? music_query_live : music_query;
    assert(compile(&q, typed));
    int n = 0;
    for (int i = 0; i < count; i++) n += music_match(&q, titles[i]) != 0;
    return n;
}

// While a syllable is open the search keeps every title it may become.
static void live_search(void)
{
    static const char *const titles[] = {"봄 바람", "바다", "Rainy Day", "어린 왕자", "달걀", "닭", "MP3 제목", "보람"};
    const int n = sizeof(titles) / sizeof(*titles);
    reset(sizeof(text));
    const char *word = "ㅂㅏㄹㅏㅁ";
    for (const char *p = word; *p; p += 3)
    {
        char one[4] = {p[0], p[1], p[2], 0};
        assert(type_put(&e, one));
        music_query_t q;
        assert(music_query_live(&q, text) && music_match(&q, "봄 바람"));
        checks++;
    }
    assert(hits("바람", true, titles, n) == 1 && hits("발", true, titles, n) == 1);
    assert(hits("발", false, titles, n) == 0);
    assert(hits("바", true, titles, n) == 2 && hits("바", false, titles, n) == 2);
    assert(hits("달", true, titles, n) == 2 && hits("닭", true, titles, n) == 2 && hits("닭", false, titles, n) == 1);
    assert(hits("ㅇㄹ", true, titles, n) == 1 && hits("ㅂㄹ", false, titles, n) == 2);
    assert(hits("rain", true, titles, n) == 1 && hits("ㅈㅁ", true, titles, n) == 1);
    assert(hits("mp3 제", true, titles, n) == 1 && hits("mp3 젬", true, titles, n) == 1 && hits("mp3 젬", false, titles, n) == 0 &&
           hits("mp3 젝", true, titles, n) == 0);
    assert(hits("", true, titles, n) == n);
    // A closed final is exact again.
    assert(hits("바람 ", true, titles, n) == 1 && hits("발 ", true, titles, n) == 0);
    // 48 folded letters are the search limit; the keyboard keeps the last line.
    char longest[97] = {0};
    memset(longest, 'a', 48);
    music_query_t q;
    assert(music_query_live(&q, longest));
    longest[48] = 'a';
    assert(!music_query_live(&q, longest));
    checks += 12;
}

int main(void)
{
    composition();
    deletion();
    every_syllable();
    caret();
    limits();
    legends();
    live_search();
    printf("Typing PASS: %d checks, 11172 syllables composed and erased jamo by jamo, live Hangul search\n", checks);
    return 0;
}
