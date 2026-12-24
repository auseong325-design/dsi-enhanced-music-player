#include <string.h>
#include "qr_text.h"

static char low(char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

// word in small letters.
static bool begins(const char *p, const char *end, const char *word)
{
    for (; *word; word++, p++) if (p >= end || low(*p) != *word) return false;
    return true;
}

static int digit16(char c) { return c >= '0' && c <= '9' ? c - '0' : low(c) >= 'a' && low(c) <= 'f' ? low(c) - 'a' + 10 : -1; }

// Bytes of the character at p, 0 = not UTF-8.
static int letter(const char *s, const char *end)
{
    const uint8_t *p = (const uint8_t *)s;
    const int n = *p < 0x80 ? 1 : *p >= 0xc2 && *p < 0xe0 ? 2 : *p >= 0xe0 && *p < 0xf0 ? 3 : *p >= 0xf0 && *p < 0xf5 ? 4 : 0;
    if (!n || end - s < n) return 0;
    for (int i = 1; i < n; i++) if ((p[i] & 0xc0) != 0x80) return 0;
    if ((*p == 0xe0 && p[1] < 0xa0) || (*p == 0xed && p[1] > 0x9f) || (*p == 0xf0 && p[1] < 0x90) || (*p == 0xf4 && p[1] > 0x8f)) return 0;
    return n;
}

// Copies whole characters, without control codes; lines only if `lines`.
static size_t take(char *out, size_t size, const char *p, const char *end, bool lines)
{
    size_t n = 0;
    while (p < end && (*p == ' ' || *p == '\n')) p++;
    while (p < end)
    {
        const int l = letter(p, end);
        if (n + (l ? l : 1) >= size) break;
        if (!l) out[n++] = '?';
        else if ((uint8_t)*p >= ' ' && *p != 0x7f) { memcpy(out + n, p, l); n += l; }
        else if (*p == '\n' || *p == '\t') out[n++] = lines && *p == '\n' ? '\n' : ' ';
        p += l ? l : 1;
    }
    while (n && (out[n - 1] == ' ' || out[n - 1] == '\n')) n--;
    out[n] = 0;
    return n;
}

static void line(said_t *s, const char *label, const char *p, size_t n)
{
    const size_t l = strlen(label), left = sizeof(s->sheet) - s->size;
    if (!n || left < l + 8) return;
    char *o = s->sheet + s->size;
    if (s->size) *o++ = '\n';
    memcpy(o, label, l); o += l;
    *o++ = ':'; *o++ = ' ';
    const size_t got = take(o, s->sheet + sizeof(s->sheet) - o, p, p + n, true);
    if (got) s->size = o + got - s->sheet;
    s->sheet[s->size] = 0;
}

// ---------------------------------------------------------------------------
// WIFI:T:WPA;S:name;P:password;H:true;;  and  MECARD:N:..;TEL:..;;

// The next "KEY:value;" with its backslashes taken away. The value goes to out.
static const char *field(const char *p, const char *end, char key[8], char *out, size_t size, size_t *n)
{
    size_t k = 0;
    while (p < end && (*p == ';' || *p == ' ' || *p == '\r' || *p == '\n')) p++;
    while (p < end && *p != ':' && *p != ';') { if (k < 7) key[k++] = low(*p); p++; }
    key[k] = 0;
    *n = 0;
    if (p >= end || *p == ';') return p;
    for (p++; p < end && *p != ';'; p++)
    {
        if (*p == '\\' && p + 1 < end) p++;
        if (*n + 1 < size) out[(*n)++] = *p;
    }
    // Not half a character at the end.
    if (*n + 1 == size) while (*n && ((uint8_t)out[*n - 1] & 0xc0) == 0x80) --*n;
    out[*n] = 0;
    return p;
}

static void wifi(said_t *s, const char *p, const char *end)
{
    char key[8];
    size_t n;
    s->kind = SAID_WIFI;
    s->safety = WIFI_OPEN;
    bool told = false;
    while (p < end)
    {
        const char *const was = p;
        p = field(p, end, key, s->work, sizeof(s->work), &n);
        char *v = s->work;
        if (!strcmp(key, "t"))
        {
            told = true;
            s->safety = !n || begins(v, v + n, "nopass") ? WIFI_OPEN : begins(v, v + n, "wep") ? WIFI_WEP :
                        begins(v, v + n, "wpa2-eap") || begins(v, v + n, "eap") ? WIFI_OTHER : begins(v, v + n, "wpa") || begins(v, v + n, "sae") ? WIFI_WPA : WIFI_OTHER;
        }
        // Names of letters a to f and digits may stand in quotes.
        else if (!strcmp(key, "s") || !strcmp(key, "p"))
        {
            if (n > 2 && v[0] == '"' && v[n - 1] == '"') { v++; n -= 2; }
            char *to = key[0] == 's' ? s->name : s->secret;
            if (n < sizeof(s->name)) { memcpy(to, v, n); to[n] = 0; }
        }
        else if (!strcmp(key, "h")) s->hidden = begins(v, v + n, "true");
        if (p == was) break;
    }
    if (!told && s->secret[0]) s->safety = WIFI_WPA;
    if (!s->name[0]) s->kind = SAID_TEXT;
}

static bool east(const char *p, size_t n)
{
    for (size_t i = 0; i < n; i++) if ((uint8_t)p[i] >= 0xe3 && (uint8_t)p[i] <= 0xed) return true;
    return false;
}

// "Kim,Haneul" or "Kim;Haneul;;;": Korean, Chinese and Japanese names keep
// their order, others begin with the given name.
static size_t name(char *v, size_t n, char between, char *out, size_t size)
{
    const char *cut = memchr(v, between, n);
    if (!cut) return take(out, size, v, v + n, false);
    const char *second = cut + 1, *stop = memchr(second, between, v + n - second);
    const size_t a = cut - v, b = (stop ? stop : v + n) - second;
    if (east(v, a) || !a || !b)
    {
        const size_t got = take(out, size, v, v + a, false);
        return got + take(out + got, size - got, second, second + b, false);
    }
    size_t got = take(out, size, second, second + b, false);
    if (got + 2 < size) out[got++] = ' ';
    return got + take(out + got, size - got, v, v + a, false);
}

// Parts between separators that are not empty, with ", " or a space.
static size_t parts(char *v, size_t n, char between, const char *glue)
{
    size_t o = 0;
    bool any = false, open = false;
    for (size_t i = 0; i < n; i++)
    {
        if (v[i] == between) { open = any; continue; }
        if (v[i] == ' ' && (open || !any)) continue;
        if (open) for (const char *g = glue; *g && o < i; g++) v[o++] = *g;
        open = false;
        any = true;
        v[o++] = v[i];
    }
    v[o] = 0;
    return o;
}

static int label_of(const char *key)
{
    static const struct { char key[9]; uint8_t line; } known[] = {
        {"tel", LINE_PHONE}, {"tel-av", LINE_PHONE}, {"email", LINE_MAIL}, {"adr", LINE_ADDRESS}, {"url", LINE_LINK}, {"org", LINE_COMPANY},
        {"title", LINE_JOB}, {"bday", LINE_BIRTHDAY}, {"note", LINE_NOTE}, {"location", LINE_PLACE}, {"to", LINE_MAIL}, {"sub", LINE_SUBJECT},
        {"body", LINE_MESSAGE}};
    for (unsigned i = 0; i < sizeof(known) / sizeof(*known); i++) if (!strcmp(key, known[i].key)) return known[i].line;
    return -1;
}

// 20261223 or 20261223T193000Z
static size_t date(char *v, size_t n)
{
    int digits = 0;
    while (digits < (int)n && v[digits] >= '0' && v[digits] <= '9') digits++;
    if (digits != 8) return n;
    char d[24];
    memcpy(d, v, 4); d[4] = '-'; memcpy(d + 5, v + 4, 2); d[7] = '-'; memcpy(d + 8, v + 6, 2);
    size_t o = 10;
    if (n >= 13 && v[8] == 'T')
    {
        d[10] = ' '; memcpy(d + 11, v + 9, 2); d[13] = ':'; memcpy(d + 14, v + 11, 2);
        o = 16;
        if (v[n - 1] == 'Z') { memcpy(d + 16, " UTC", 4); o = 20; }
    }
    memcpy(v, d, o);
    v[o] = 0;
    return o;
}

static void short_card(said_t *s, const char *p, const char *end, const char *const *labels, int kind)
{
    char key[8];
    size_t n;
    while (p < end)
    {
        const char *const was = p;
        p = field(p, end, key, s->work, sizeof(s->work), &n);
        if (!strcmp(key, "n"))
        {
            char out[160];
            const size_t l = name(s->work, n, ',', out, sizeof(out));
            line(s, labels[LINE_NAME], out, l);
        }
        else
        {
            const int l = label_of(key);
            if (l == LINE_ADDRESS) n = parts(s->work, n, ',', ", ");
            if (l == LINE_BIRTHDAY) n = date(s->work, n);
            if (l >= 0) line(s, labels[l], s->work, n);
        }
        if (p == was) break;
    }
    if (s->size) s->kind = kind;
}

// ---------------------------------------------------------------------------
// BEGIN:VCARD and BEGIN:VEVENT: lines, some of them folded.

// One value into work[], unfolded, out of quoted printable, without backslashes.
// `between`: this separator stays, an escaped one turns into a comma.
static const char *value(said_t *s, const char *p, const char *end, bool quoted, bool list, size_t *n)
{
    size_t o = 0;
    while (p < end)
    {
        char c = *p++;
        if (c == '\r') continue;
        if (c == '\n')
        {
            if (p < end && (*p == ' ' || *p == '\t') && !quoted) { p++; continue; }
            break;
        }
        if (quoted && c == '=')
        {
            if (p < end && *p == '\r') p++;
            if (p < end && *p == '\n') { p++; continue; }
            if (end - p >= 2 && digit16(p[0]) >= 0 && digit16(p[1]) >= 0) { c = digit16(p[0]) * 16 + digit16(p[1]); p += 2; if (c == '\r') continue; }
        }
        else if (c == '\\' && p < end)
        {
            c = *p++;
            if (c == 'n' || c == 'N') c = '\n';
            else if (list && c == ';') c = ',';
        }
        if (o + 1 < sizeof(s->work)) s->work[o++] = c;
    }
    s->work[o] = 0;
    *n = o;
    return p;
}

static void long_card(said_t *s, const char *p, const char *end, const char *const *labels)
{
    char named[160] = "";
    const bool event = s->kind == SAID_EVENT;
    size_t first = 0;
    for (int pass = 0; pass < 2; pass++)
    {
        // The name first, wherever it stands.
        const char *q = p;
        while (q < end)
        {
            char key[12];
            size_t k = 0, n;
            bool quoted = false;
            const char *const was = q;
            while (q < end && *q != ':' && *q != ';' && *q != '\n')
            {
                if (*q == '.') k = 0;       // item1.TEL
                else if (k < 11) key[k++] = low(*q);
                q++;
            }
            key[k] = 0;
            while (q < end && *q != ':' && *q != '\n') { if (begins(q, end, "quoted-printable")) quoted = true; q++; }
            if (q >= end || *q == '\n') { q += q < end; if (q == was) break; continue; }
            const bool several = !strcmp(key, "n") || !strcmp(key, "adr") || !strcmp(key, "org");
            q = value(s, q + 1, end, quoted, several, &n);
            if (!pass)
            {
                if (!strcmp(key, event ? "summary" : "fn")) { take(named, sizeof(named), s->work, s->work + n, false); first = 1; }
                else if (!event && !first && !strcmp(key, "n")) name(s->work, n, ';', named, sizeof(named));
                continue;
            }
            if (event && (!strcmp(key, "dtstart") || !strcmp(key, "dtend")))
            {
                n = date(s->work, n);
                line(s, labels[key[2] == 's' ? LINE_FROM : LINE_TO], s->work, n);
                continue;
            }
            const int l = !strcmp(key, "description") ? LINE_NOTE : label_of(key);
            if (l < 0 || (event && l != LINE_PLACE && l != LINE_NOTE && l != LINE_LINK)) continue;
            char *v = s->work;
            if (l == LINE_PHONE && begins(v, v + n, "tel:")) { v += 4; n -= 4; }
            if (l == LINE_ADDRESS) n = parts(v, n, ';', ", ");
            if (l == LINE_COMPANY) n = parts(v, n, ';', " ");
            if (l == LINE_BIRTHDAY) n = date(v, n);
            line(s, labels[l], v, n);
        }
        if (!pass) line(s, labels[event ? LINE_SUBJECT : LINE_NAME], named, strlen(named));
    }
}

// ---------------------------------------------------------------------------

// a%20b to work[]
static size_t plain(said_t *s, const char *p, const char *end)
{
    size_t o = 0;
    for (; p < end && o + 1 < sizeof(s->work); p++)
    {
        if (*p == '%' && end - p > 2 && digit16(p[1]) >= 0 && digit16(p[2]) >= 0) { s->work[o++] = digit16(p[1]) * 16 + digit16(p[2]); p += 2; }
        else s->work[o++] = *p;
    }
    s->work[o] = 0;
    return o;
}

static const char *until(const char *p, const char *end, char c) { const char *q = memchr(p, c, end - p); return q ? q : end; }

static void letter_to(said_t *s, const char *p, const char *end, const char *const *labels)
{
    const char *q = until(p, end, '?');
    size_t n = plain(s, p, q);
    s->kind = SAID_MAIL;
    line(s, labels[LINE_MAIL], s->work, n);
    while (q < end)
    {
        const char *const key = ++q, *const stop = until(q, end, '&'), *const is = until(q, stop, '=');
        const int l = begins(key, is, "subject") ? LINE_SUBJECT : begins(key, is, "body") ? LINE_MESSAGE : -1;
        if (is < stop && l >= 0) { n = plain(s, is + 1, stop); line(s, labels[l], s->work, n); }
        q = stop;
    }
}

void said_read(said_t *s, const char *text, size_t n, const char *const labels[LINES])
{
    memset(s, 0, sizeof(*s));
    const char *p = text, *end = text + n;
    while (p < end && (*p == ' ' || *p == '\r' || *p == '\n')) p++;
    while (end > p && (end[-1] == ' ' || end[-1] == '\r' || end[-1] == '\n')) end--;
    if (begins(p, end, "wifi:")) wifi(s, p + 5, end);
    else if (begins(p, end, "mecard:")) short_card(s, p + 7, end, labels, SAID_CONTACT);
    else if (begins(p, end, "matmsg:")) short_card(s, p + 7, end, labels, SAID_MAIL);
    else if (begins(p, end, "begin:vcard")) { long_card(s, until(p, end, '\n'), end, labels); if (s->size) s->kind = SAID_CONTACT; }
    else if (begins(p, end, "begin:vevent") || begins(p, end, "begin:vcalendar")) { s->kind = SAID_EVENT; long_card(s, until(p, end, '\n'), end, labels); if (!s->size) s->kind = SAID_TEXT; }
    else if (begins(p, end, "tel:")) { const size_t l = plain(s, p + 4, end); line(s, labels[LINE_PHONE], s->work, l); if (s->size) s->kind = SAID_PHONE; }
    else if (begins(p, end, "mailto:")) { letter_to(s, p + 7, end, labels); if (!s->size) s->kind = SAID_TEXT; }
    else if (begins(p, end, "smsto:") || begins(p, end, "sms:"))
    {
        p = until(p, end, ':') + 1;
        const char *q = p;
        while (q < end && *q != ':' && *q != '?') q++;
        size_t l = plain(s, p, q);
        line(s, labels[LINE_PHONE], s->work, l);
        if (q < end)
        {
            const bool asked = *q++ == '?';
            if (asked && begins(q, end, "body=")) q += 5;
            if (asked) l = plain(s, q, end);
            line(s, labels[LINE_MESSAGE], asked ? s->work : q, asked ? l : (size_t)(end - q));
        }
        if (s->size) s->kind = SAID_MESSAGE;
    }
    else if (begins(p, end, "geo:"))
    {
        const char *q = p + 4;
        while (q < end && *q != ';' && *q != '?') q++;
        if (q < end && begins(q, end, "?q=")) { const size_t l = plain(s, q + 3, end); line(s, labels[LINE_PLACE], s->work, l); }
        line(s, labels[LINE_ADDRESS], p + 4, q - p - 4);
        if (s->size) s->kind = SAID_PLACE;
    }
    else if (begins(p, end, "http://") || begins(p, end, "https://"))
    {
        // The server only: what stands before an @ is there to deceive.
        const char *a = until(p, end, ':') + 3, *b = a;
        while (b < end && *b != '/' && *b != '?' && *b != '#' && *b != '\\') b++;
        for (const char *q = a; q < b; q++) if (*q == '@') a = q + 1;
        if (b > a && !memchr(p, '\n', end - p) && (size_t)(b - a) < sizeof(s->name)) { take(s->name, sizeof(s->name), a, b, false); s->kind = SAID_LINK; }
    }
}
