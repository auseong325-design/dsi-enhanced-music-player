#include <string.h>
#include "phone_text.h"

static const struct { const char *s, *v; } vowel[] = {
    {"l", "ㅣ"}, {"_", "ㅡ"}, {".", "ㆍ"}, {"..", "‥"}, {"l.", "ㅏ"}, {"l..", "ㅑ"}, {"l.l", "ㅐ"}, {"l..l", "ㅒ"}, {".l", "ㅓ"}, {"..l", "ㅕ"}, {".ll", "ㅔ"}, {"..ll", "ㅖ"},
    {"._", "ㅗ"}, {".._", "ㅛ"}, {"._l", "ㅚ"}, {"._l.", "ㅘ"}, {"._l.l", "ㅙ"}, {"_.", "ㅜ"}, {"_..", "ㅠ"}, {"_.l", "ㅟ"}, {"_l", "ㅢ"}, {"_..l", "ㅝ"}, {"_..ll", "ㅞ"},
};
static const char *const group[10][4] = {
    {"ㅇ", "ㅁ"}, {0}, {0}, {0}, {"ㄱ", "ㅋ", "ㄲ"}, {"ㄴ", "ㄹ"}, {"ㄷ", "ㅌ", "ㄸ"}, {"ㅂ", "ㅍ", "ㅃ"}, {"ㅅ", "ㅎ", "ㅆ"}, {"ㅈ", "ㅊ", "ㅉ"},
};
static const char *const latin[10] = {" 0", ".,?'-1", "abc2", "def3", "ghi4", "jkl5", "mno6", "pqrs7", "tuv8", "wxyz9"};
static const char *const marks[] = {".", "?", "!", ",", "~", "^", "♥"};

void sms_start(sms_t *c, int mode)
{
    memset(c, 0, sizeof(*c));
    c->e = (type_edit_t){c->text, SMS_CAP, 0, false};
    c->key = -1;
    c->mode = mode;
}

int sms_bytes(const sms_t *c)
{
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)c->text; *p; p++) if ((*p & 0xC0) != 0x80) n += *p < 0x80 ? 1 : 2;
    return n;
}

bool sms_dots(const sms_t *c) { return c->strokes[0] == '.' && !strpbrk(c->strokes, "l_"); }

static void keep(sms_t *c) { memcpy(c->before, c->text, SMS_CAP); c->e0 = c->e; }
static void back(sms_t *c) { memcpy(c->text, c->before, SMS_CAP); c->e = c->e0; }

static bool room(sms_t *c)
{
    if (sms_bytes(c) <= SMS_BYTES) return true;
    back(c);
    c->key = -1;
    c->strokes[0] = 0;
    return false;
}

static const char *find(const char *s)
{
    for (unsigned i = 0; i < sizeof(vowel) / sizeof(*vowel); i++) if (!strcmp(vowel[i].s, s)) return vowel[i].v;
    return NULL;
}

// The same key again within a second: the next of its letters in the same place.
static bool turn(sms_t *c, char key, int count)
{
    const bool again = c->key == key;
    if (again) { back(c); c->turn = (c->turn + 1) % count; }
    else { if (c->mode != SMS_KOREAN || key == '*') type_commit(&c->e); keep(c); c->turn = 0; }
    c->key = key;
    return again;
}

static bool put(sms_t *c, const char *s, bool shut)
{
    type_put(&c->e, s);
    if (shut) type_commit(&c->e);
    return room(c);
}

static bool stroke(sms_t *c, char key)
{
    char s[8];
    const size_t n = strlen(c->strokes);
    memcpy(s, c->strokes, n);
    s[n] = key == '1' ? 'l' : key == '2' ? '.' : '_';
    s[n + 1] = 0;
    const char *v = n && n < 6 ? find(s) : NULL;
    if (!v)
    {
        if (sms_dots(c)) back(c);
        keep(c);
        s[0] = s[n];
        s[1] = 0;
        v = find(s);
    }
    else back(c);
    strcpy(c->strokes, s);
    c->key = -1;
    if (!sms_dots(c)) return put(c, v, false);
    // Only dots yet: show them, but leave the syllable open.
    const int at = c->e.caret;
    const size_t len = strlen(v), all = strlen(c->text);
    if (all + len < SMS_CAP) { memmove(c->text + at + len, c->text + at, all - at + 1); memcpy(c->text + at, v, len); }
    return room(c);
}

bool sms_key(sms_t *c, char key)
{
    c->idle = 0;
    if (c->mode == SMS_123) { const char s[2] = {key, 0}; type_commit(&c->e); keep(c); c->key = -1; return put(c, s, true); }
    if (key == '#')
    {
        if (sms_dots(c)) back(c);
        type_commit(&c->e);
        keep(c);
        c->key = -1;
        c->strokes[0] = 0;
        return put(c, " ", true);
    }
    if (c->mode == SMS_KOREAN && key >= '1' && key <= '3') return stroke(c, key);
    if (sms_dots(c)) back(c);
    c->strokes[0] = 0;
    if (key == '*') { turn(c, key, sizeof(marks) / sizeof(*marks)); return put(c, marks[c->turn], true); }
    const int g = key - '0';
    if (g < 0 || g > 9) return true;
    if (c->mode == SMS_ABC)
    {
        turn(c, key, (int)strlen(latin[g]));
        char s[2] = {latin[g][c->turn], 0};
        if (c->e.caret == 0 && s[0] >= 'a' && s[0] <= 'z') s[0] -= 32;      // a message begins with a capital
        return put(c, s, true);
    }
    int count = 0;
    while (count < 4 && group[g][count]) count++;
    if (!count) return true;
    turn(c, key, count);
    return put(c, group[g][c->turn], false);
}

bool sms_erase(sms_t *c)
{
    c->key = -1;
    c->idle = 0;
    const bool dots = sms_dots(c);
    c->strokes[0] = 0;
    if (dots) { back(c); return true; }
    return type_erase(&c->e);
}

void sms_mode(sms_t *c, int mode)
{
    if (sms_dots(c)) back(c);
    type_commit(&c->e);
    c->strokes[0] = 0;
    c->key = -1;
    c->mode = mode % SMS_MODES;
}

void sms_tick(sms_t *c)
{
    if (c->idle < 1000) c->idle++;
    if (c->idle == 66) c->key = -1;
    if (c->idle == 150 && c->strokes[0] != '.') c->strokes[0] = 0;
}
