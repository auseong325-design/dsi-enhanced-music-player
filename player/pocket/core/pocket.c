#include "pocket.h"
#include <string.h>

// Packets: 6.5 won each while a page is read, 2.5 for a game. In half won, so that they stay whole.
enum { TEXT = 13, DATA = 5, CAP = POCKET_CAP * 2, KB_STEP = 256 * 48 / POCKET_SECOND };
enum { LINK_TIME = POCKET_SECOND * 32 / 10, LINK_PACKET = 58, CUT_TIME = POCKET_SECOND * 13 / 10, CUT_HITS = 6 };
enum { DOWNLOAD = POCKET_KB * 2 * DATA, LINES = 2 };

static int32_t base(void) { return (POCKET_BASE + POCKET_NOTES * POCKET_NOTE) * 2; }
int pocket_won(int32_t half) { return (int)((half + 1) / 2); }

static void sound(pocket_t *p, unsigned what) { p->sounds |= what; }
static void go(pocket_t *p, int screen)
{
    p->screen = screen;
    p->since = p->at = 0;
    p->message = PM_NONE;
    p->fresh++;
}

static void pay(pocket_t *p, int32_t half)
{
    if (half > CAP - p->money) half = CAP - p->money;
    if (half <= 0) return;
    p->money += half;
    p->session += half;
    p->changed = true;
    p->fresh++;
}
static void packets(pocket_t *p, int n, int each) { p->packets += n; pay(p, n * each); }

static void message(pocket_t *p, int what)
{
    go(p, PS_IDLE);
    p->message = what;
    p->message_time = POCKET_SECOND * 28 / 10;
}

// ---------------------------------------------------------------------------
// The flight

int pocket_best(const pocket_t *p, uint32_t song)
{
    for (int i = 0; i < POCKET_BESTS; i++) if (p->best[i].best && p->best[i].song == song) return p->best[i].best;
    return 0;
}

static void remember(pocket_t *p, uint32_t song, int score)
{
    int i = 0;
    p->record = false;
    if (score < 1) return;
    while (i < POCKET_BESTS - 1 && !(p->best[i].best && p->best[i].song == song)) i++;
    const bool known = p->best[i].best && p->best[i].song == song;
    const int before = known ? p->best[i].best : 0;
    memmove(p->best + 1, p->best, i * sizeof(p->best[0]));      // the one flown longest ago makes room
    p->best[0].song = song;
    p->best[0].best = (uint16_t)(score > before ? score > 65535 ? 65535 : score : before);
    p->record = score > before;
    if (score > p->top) p->top = score;
    p->changed = true;
}

static void lay(pocket_t *p)
{
    if (p->lying) return;
    p->pose = 1;
    p->by_itself = true;
}

static void fly(pocket_t *p)
{
    go(p, PS_PLAY);
    p->paused = p->record = p->by_itself = false;
    p->flying = p->song;
    plane_new(&p->plane, p->song);
    sound(p, PZ_START);
    lay(p);
}

static void leave_game(pocket_t *p)
{
    if (p->plane.state == PLANE_FLIES || p->plane.state == PLANE_FALLS) remember(p, p->flying, p->plane.passed);
    if (p->by_itself) p->pose = 0;
    p->by_itself = p->paused = false;
    go(p, PS_IDLE);
}

static void play_key(pocket_t *p)
{
    if (!p->open) return;
    if (!p->lying) { lay(p); return; }
    if (p->paused) { p->paused = false; p->fresh++; }
    const int was = p->plane.state;
    if (was == PLANE_OVER && p->song != p->flying && p->plane.since > POCKET_SECOND / 3)
    {
        p->flying = p->song;                    // another song by now: another way through the town
        plane_new(&p->plane, p->song);
        p->fresh++;
        return;
    }
    if (was == PLANE_READY && p->song != p->flying) { p->flying = p->song; plane_new(&p->plane, p->song); }
    const unsigned what = plane_key(&p->plane);
    if (what & PLANE_FLAPPED) sound(p, PZ_FLAP);
    if (what & PLANE_BEGAN) { p->record = false; p->fresh++; }
}

// ---------------------------------------------------------------------------
// Keys

static void service(pocket_t *p)                // the key in the middle, by mistake or not
{
    if (p->off) { go(p, PS_MINE); return; }
    p->packets = p->session = p->hits = 0;
    if (p->money >= CAP) { go(p, PS_REST); sound(p, PZ_NOTE); return; }
    go(p, PS_LINK);
    sound(p, PZ_LINK);
}

static void hang(pocket_t *p)
{
    const bool was = pocket_online(p);
    p->tone = false;
    p->number[0] = 0;
    go(p, PS_IDLE);
    if (was) sound(p, PZ_CUT);
}

static void dial(pocket_t *p)
{
    static const char *const help[] = {"119", "112", "911", "999", "110", "113"};
    for (unsigned i = 0; i < sizeof(help) / sizeof(*help); i++)
        if (!strcmp(p->number, help[i])) { p->number[0] = 0; message(p, PM_EMERGENCY); sound(p, PZ_NO); return; }
    go(p, PS_CALL);
}

static void choose(pocket_t *p)
{
    switch (p->screen)
    {
    case PS_HOME:
        packets(p, 4, TEXT);
        go(p, p->at == 0 ? PS_OFFER : PS_BILL);
        break;
    case PS_OFFER:
        if (p->owned) { fly(p); return; }
        if (p->money + POCKET_GAME * 2 + DOWNLOAD > CAP) { go(p, PS_REST); sound(p, PZ_NOTE); return; }
        pay(p, POCKET_GAME * 2);
        p->bought = true;
        sound(p, PZ_PAID);
        p->kb = 0;
        go(p, PS_GET);
        break;
    case PS_GET: if (p->owned) fly(p); break;
    case PS_MINE: if (p->owned || p->off) fly(p); else sound(p, PZ_NO); break;
    default: break;
    }
}

void pocket_key(pocket_t *p, int key, bool down)
{
    if (!down || key < 0 || key >= PK_KEYS || !p->open) return;
    const bool yes = key == PK_OK || key == PK_MENU, digit = key <= PK_HASH;
    p->fresh++;
    switch (p->screen)
    {
    case PS_IDLE:
        p->message = PM_NONE;
        if (key == PK_OK) service(p);
        else if (key == PK_MENU || key == PK_UP || key == PK_DOWN) go(p, PS_MINE);
        else if (key == PK_SOFT) { if (p->has_song) p->ask = PA_PAUSE; }
        else if (key == PK_LEFT || key == PK_RIGHT) { if (p->has_song) p->ask = key == PK_LEFT ? PA_PREV : PA_NEXT; }
        else if (digit) { go(p, PS_DIAL); p->number[0] = "0123456789*#"[key]; p->number[1] = 0; }
        return;
    case PS_DIAL:
    {
        const int n = (int)strlen(p->number);
        if (digit) { if (n < 12) { p->number[n] = "0123456789*#"[key]; p->number[n + 1] = 0; } }
        else if (key == PK_CALL || yes) dial(p);
        else if (key == PK_SOFT) { p->number[n - 1] = 0; if (n == 1) go(p, PS_IDLE); }
        else if (key == PK_END) hang(p);
        return;
    }
    case PS_CALL: if (key == PK_END || key == PK_SOFT) hang(p); return;
    case PS_LINK: if (key == PK_END) { p->screen = PS_CUT; p->cut_at = p->since; p->hits = 1; sound(p, PZ_CUT); } return;
    case PS_CUT: if (key == PK_END) p->hits++; return;
    case PS_PLAY:
        if (key == PK_END) leave_game(p);
        else if (key == PK_OK || key == PK_5 || key == PK_UP) play_key(p);
        return;
    case PS_NOTICE: if (key == PK_SOFT) go(p, PS_BILL); else if (yes || key == PK_END) go(p, PS_IDLE); return;
    case PS_REST: if (yes) go(p, PS_MINE); else if (key == PK_SOFT || key == PK_END) go(p, PS_IDLE); return;
    case PS_BILL: if (yes || key == PK_SOFT || key == PK_END) hang(p); return;
    default: break;
    }
    // Pages of the service, and the games one has.
    if (key == PK_END) hang(p);
    else if (yes) choose(p);
    else if (key == PK_SOFT) { if (p->screen == PS_OFFER) go(p, PS_HOME); else if (p->screen != PS_GET) hang(p); }
    else if (p->screen == PS_HOME)
    {
        if (key == PK_UP || key == PK_DOWN) { p->at = (p->at + (key == PK_UP ? LINES - 1 : 1)) % LINES; packets(p, 1, TEXT); }
        else if (key >= PK_1 && key < PK_1 + LINES) { p->at = key - PK_1; choose(p); }
    }
}

// ---------------------------------------------------------------------------
// What happens around it

void pocket_body(pocket_t *p, bool open, bool lying)
{
    if (open == p->open && lying == p->lying && p->pose < 0) return;
    if (!open && p->open && p->screen != PS_PLAY) hang(p);          // shutting it ends whatever goes on
    if (p->screen == PS_PLAY && (!open || !lying) && p->pose != 1 && p->plane.state != PLANE_READY && p->plane.state != PLANE_OVER) p->paused = true;
    if (p->pose == (int)lying) p->pose = -1;
    p->open = open;
    p->lying = lying;
    p->fresh++;
}

static uint32_t mix(uint32_t h, const char *t)
{
    for (; t && *t; t++) h = (h ^ (uint8_t)*t) * 16777619u;
    return (h ^ 31) * 16777619u;
}

void pocket_song(pocket_t *p, const char *title, const char *artist, bool playing)
{
    const uint32_t id = mix(mix(2166136261u, title), artist);
    const bool has = title != NULL;
    if (id == p->song && has == p->has_song && playing == p->playing) return;
    p->song = id;
    p->has_song = has;
    p->playing = playing;
    size_t n = has ? strlen(title) : 0;
    if (n > sizeof(p->title) - 1)
    {
        n = sizeof(p->title) - 1;
        while (n && ((uint8_t)title[n] & 0xC0) == 0x80) n--;        // not in the middle of a letter
    }
    if (n) memcpy(p->title, title, n);
    p->title[n] = 0;
    p->fresh++;
}

void pocket_clock(pocket_t *p, int year, int month, int day, int week, int hour, int minute)
{
    if (month < 1 || month > 12) month = 1;
    if (p->minute == minute && p->hour == hour && p->day == day && p->mon == month && p->year == year) return;
    p->year = year;
    p->mon = month;
    p->day = day;
    p->week = (week % 7 + 7) % 7;
    p->hour = hour;
    p->minute = minute;
    p->fresh++;
    const int m = year * 12 + month - 1;
    if (m == p->month) return;
    p->month = m;                               // the first of the month: a new bill
    p->money = base();
    p->told = p->bought = false;
    p->changed = true;
    if (p->screen == PS_REST) go(p, PS_IDLE);
}

static void idle(pocket_t *p)
{
    if (p->message && --p->message_time <= 0) { p->message = PM_NONE; p->fresh++; }
    if (!p->off && !p->told && p->money >= POCKET_TELL * 2 && p->since > POCKET_SECOND * 12 / 10 && !p->message)
    {
        p->told = p->changed = true;
        go(p, PS_NOTICE);
        sound(p, PZ_NOTE);
    }
}

static void link_goes_on(pocket_t *p)
{
    if (p->since % LINK_PACKET == 0) packets(p, 1, TEXT);
    if (p->screen == PS_LINK)
    {
        if (p->since < LINK_TIME) return;
        packets(p, 8, TEXT);
        go(p, PS_HOME);
        sound(p, PZ_HOME);
        return;
    }
    if (p->hits < CUT_HITS && p->since - p->cut_at < CUT_TIME) return;
    p->escaped = p->since;
    p->escaped_money = p->session;
    p->fastest = !p->escape || p->escaped < p->escape;
    if (p->fastest) { p->escape = p->escaped; p->escape_money = p->session; p->changed = true; }
    message(p, PM_ESCAPED);
    sound(p, PZ_FREE);
}

void pocket_step(pocket_t *p)
{
    p->clock++;
    if (!p->open) return;
    p->since++;
    switch (p->screen)
    {
    case PS_IDLE: idle(p); break;
    case PS_CALL:
        p->tone = p->since % (3 * POCKET_SECOND) >= POCKET_SECOND / 2 && p->since % (3 * POCKET_SECOND) < POCKET_SECOND * 3 / 2;
        if (p->since > 9 * POCKET_SECOND) { p->tone = false; p->number[0] = 0; message(p, PM_NO_ANSWER); sound(p, PZ_NO); }
        break;
    case PS_LINK: case PS_CUT: link_goes_on(p); break;
    case PS_GET:
        if (p->kb < POCKET_KB * 256)
        {
            const int was = p->kb >> 8;
            p->kb += KB_STEP + (p->since % 5 == 0);
            if (p->kb > POCKET_KB * 256) p->kb = POCKET_KB * 256;
            packets(p, ((p->kb >> 8) - was) * 2, DATA);
            if (p->kb == POCKET_KB * 256) { p->owned = p->changed = true; sound(p, PZ_GOT); }
        }
        break;
    case PS_PLAY:
        if (p->lying && !p->paused)
        {
            const unsigned what = plane_step(&p->plane);
            if (what & PLANE_PASSED) sound(p, PZ_PASS);
            if (what & PLANE_HIT)
            {
                remember(p, p->flying, p->plane.passed);
                sound(p, p->record ? PZ_CRASH | PZ_RECORD : PZ_CRASH);
            }
        }
        break;
    default: break;
    }
    if (p->money >= CAP && (p->screen == PS_HOME || p->screen == PS_OFFER)) { go(p, PS_REST); sound(p, PZ_NOTE); }
}

unsigned pocket_sounds(pocket_t *p) { const unsigned s = p->sounds; p->sounds = 0; return s; }
int pocket_ask(pocket_t *p) { const int a = p->ask; p->ask = PA_NONE; return a; }

// ---------------------------------------------------------------------------
// Kept

void pocket_new(pocket_t *p)
{
    memset(p, 0, sizeof(*p));
    p->money = base();
    p->open = true;
    p->pose = -1;
    p->month = p->minute = -1;
    p->song = mix(mix(2166136261u, NULL), NULL);
}

void pocket_switch(pocket_t *p, bool on)
{
    p->off = !on;
    p->changed = true;
    if (p->screen != PS_PLAY) hang(p);
    p->sounds = 0;
}

static uint8_t *put(uint8_t *to, uint32_t v, int bytes) { while (bytes--) { *to++ = (uint8_t)v; v >>= 8; } return to; }
static uint32_t get(const uint8_t **from, int bytes) { uint32_t v = 0; for (int i = 0; i < bytes; i++) v |= (uint32_t)*(*from)++ << 8 * i; return v; }

int pocket_save(const pocket_t *p, uint8_t to[POCKET_SAVE])
{
    uint8_t *w = to;
    memcpy(w, "PCKT", 4);
    w = put(w + 4, 1, 2);                       // the version; later ones only add at the end
    w = put(w, (uint32_t)(p->off | p->owned << 1 | p->told << 2 | p->bought << 3), 2);
    w = put(w, (uint32_t)p->month, 4);
    w = put(w, (uint32_t)p->money, 4);
    w = put(w, (uint32_t)p->escape, 4);
    w = put(w, (uint32_t)p->escape_money, 4);
    w = put(w, (uint32_t)p->top, 4);
    w = put(w, POCKET_BESTS, 4);
    for (int i = 0; i < POCKET_BESTS; i++) { w = put(w, p->best[i].song, 4); w = put(w, p->best[i].best, 2); }
    return (int)(w - to);
}

bool pocket_load(pocket_t *p, const uint8_t *from, int size)
{
    pocket_new(p);
    if (!from || size < 32 || memcmp(from, "PCKT", 4)) return false;
    const uint8_t *r = from + 4;
    if (get(&r, 2) < 1) return false;
    const uint32_t flags = get(&r, 2);
    p->off = flags & 1;
    p->owned = flags >> 1 & 1;
    p->told = flags >> 2 & 1;
    p->bought = flags >> 3 & 1;
    p->month = (int32_t)get(&r, 4);
    p->money = (int32_t)get(&r, 4);
    p->escape = (int32_t)get(&r, 4);
    p->escape_money = (int32_t)get(&r, 4);
    p->top = (int32_t)get(&r, 4);
    int n = (int32_t)get(&r, 4);
    // What comes from a card may be anything.
    if (p->money < base() || p->money > CAP) p->money = base();
    if (p->escape < 0 || p->escape > 100 * POCKET_SECOND) p->escape = 0;
    if (p->escape_money < 0 || p->escape_money > CAP) p->escape_money = 0;
    if (p->top < 0 || p->top > 65535) p->top = 0;
    for (int i = 0; i < n && i < POCKET_BESTS && r + 6 <= from + size; i++) { p->best[i].song = get(&r, 4); p->best[i].best = (uint16_t)get(&r, 2); }
    return true;
}
