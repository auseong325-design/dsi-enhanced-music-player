// Puts the pieces of the PC application together. Every number in a piece is
// checked: a wrong one is dropped, a gap is asked for again, and nothing a PC
// sends makes this wait or write outside its own memory.
#include <stdlib.h>
#include <string.h>
#include "song.h"

enum { HELLO_MAX = 34, STATE_SIZE = 16, SONG_MAX = 480, LYRICS_MAX = 24000, NOTE_MAX = 402, LINES_MAX = 1500,
       COVER_BYTES = 4 + PC_COVER_SIZE * PC_COVER_SIZE * 2 };
// ms: between two questions for the same piece, and until an unfinished
// object or a missing song is asked for.
enum { PATIENCE = 120, STUCK = 2000, MISSING = 1500, QUESTIONS = 4, LETTERS = 8, SEEKING = 900, STEPS = 50 };
// Cover or words of which nothing, or only a part, came: asked for as a whole.
enum { LATE = 9000, LATER = 40000 };

typedef struct {
    uint16_t whole, got;
    uint16_t still, calm;       // ms without a new piece, and until the next question
    uint8_t serial, asked;
    bool done;
} part_t;

typedef struct {
    pc_song_t out;
    part_t part[PC_KINDS];
    uint8_t hello[HELLO_MAX], state[STATE_SIZE], song[SONG_MAX], note[NOTE_MAX + 1], lyrics[LYRICS_MAX];
    uint8_t cover[COVER_BYTES] __attribute__((aligned(4)));
    char note_text[NOTE_MAX * 2];
    uint8_t letters[LETTERS][MAIL_OUT], put, get;
    uint8_t counted;            // our own messages
    uint8_t song_wanted, cleared;       // serial of the song that plays, and the one cover and lyrics belong to
    uint8_t note_color, note_result;
    bool note_new, here, keeps;
    uint8_t told, wanted[2];    // cover and words: the application has sent them or that there are none
    uint32_t silent, missing, seeking, age;     // age: how long this song has been known
} pc_t;
static pc_t *pc;

static const uint16_t limit[PC_KINDS] = {
    [PC_HELLO] = HELLO_MAX, [PC_STATE] = STATE_SIZE, [PC_SONG] = SONG_MAX, [PC_COVER] = COVER_BYTES,
    [PC_LYRICS] = LYRICS_MAX, [PC_NOTE] = NOTE_MAX
};

static unsigned le16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | (uint32_t)le16(p + 2) << 16; }

static uint8_t *room(unsigned kind)
{
    switch (kind)
    {
    case PC_HELLO: return pc->hello;
    case PC_STATE: return pc->state;
    case PC_SONG: return pc->song;
    case PC_COVER: return pc->cover;
    case PC_LYRICS: return pc->lyrics;
    default: return pc->note;
    }
}

// Whole characters only, no control characters but the end of a line if wanted.
static size_t clean(char *out, size_t size, const uint8_t *s, size_t n, bool breaks)
{
    size_t to = 0;
    for (size_t i = 0; i < n; )
    {
        unsigned c = s[i], more = c < 0x80 ? 0 : c >= 0xc2 && c < 0xe0 ? 1 : (c & 0xf0) == 0xe0 ? 2 : c >= 0xf0 && c < 0xf5 ? 3 : 9;
        if (more > n - i - 1) { i++; continue; }
        bool good = true;
        for (unsigned k = 1; k <= more; k++) if ((s[i + k] & 0xc0) != 0x80) good = false;
        if ((c == 0xe0 && s[i + 1] < 0xa0) || (c == 0xed && s[i + 1] > 0x9f) || (c == 0xf0 && s[i + 1] < 0x90) ||
            (c == 0xf4 && s[i + 1] > 0x8f)) good = false;
        if (!good) { i++; continue; }
        if (to + more + 2 > size) break;
        if (c < 0x20 || c == 0x7f) out[to++] = breaks && c == '\n' ? '\n' : ' ';
        else for (unsigned k = 0; k <= more; k++) out[to++] = (char)s[i + k];
        i += more + 1;
    }
    out[to] = 0;
    return to;
}

static uint8_t *letter(unsigned kind, unsigned serial)
{
    if ((uint8_t)(pc->put - pc->get) >= LETTERS) return NULL;
    uint8_t *p = pc->letters[pc->put++ % LETTERS];
    memset(p, 0, MAIL_OUT);
    p[0] = (uint8_t)kind;
    p[1] = (uint8_t)serial;
    return p;
}

static unsigned count_up(void)
{
    if (!++pc->counted) pc->counted = 1;
    return pc->counted;
}

// Go on from the piece that is missing.
static void question(unsigned kind)
{
    part_t *p = &pc->part[kind];
    if (p->calm) return;
    uint8_t *q = letter(SAY_RETRY, p->serial);
    if (!q) return;
    q[2] = (uint8_t)kind;
    q[4] = (uint8_t)p->got;
    q[5] = (uint8_t)(p->got >> 8);
    p->calm = PATIENCE;
    p->still = 0;
}

static void drop_cover(void)
{
    if (!pc->out.cover) return;
    pc->out.cover = NULL;
    pc->out.cover_revision++;
    pc->out.revision++;
}

static void drop_lyrics(void)
{
    if (!pc->out.lines) return;
    pc->out.lines = 0;
    pc->out.lyrics_revision++;
    pc->out.revision++;
}

// Cover and lyrics of the last song leave with it, but once: those of the
// new song may have come before its name.
static void other_song(unsigned serial)
{
    if (serial == pc->cleared) return;
    pc->cleared = (uint8_t)serial;
    pc->told = pc->wanted[0] = pc->wanted[1] = 0;
    pc->age = 0;
    drop_cover();
    drop_lyrics();
}

static void take_state(void)
{
    const uint8_t *s = pc->state;
    pc_song_t *o = &pc->out;
    if (pc->part[PC_STATE].whole != STATE_SIZE) return;
    const unsigned status = s[0] <= PC_STOPPED ? s[0] : PC_NOTHING, can = s[1] & 15;
    const uint32_t length = le32(s + 8);
    uint32_t position = le32(s + 4);
    if (length && position > length) position = length;
    const bool other = s[2] != pc->song_wanted;
    if (other)
    {
        pc->song_wanted = s[2];
        pc->missing = pc->seeking = 0;
        other_song(s[2]);
    }
    const bool known = status != PC_NOTHING && s[2] && pc->part[PC_SONG].done && pc->part[PC_SONG].serial == s[2];
    if (other || o->status != status || o->can != can || o->length != length || o->known != known) o->revision++;
    // The time runs on by itself. A small difference is worked off, so that
    // the clock on the screen neither jumps nor stands still.
    const uint32_t ahead = o->position > position ? o->position - position : position - o->position;
    if (other || status != o->status || status != PC_PLAYING || ahead > 700)
    {
        // What was on its way when the user moved the song is old.
        if (!pc->seeking) o->position = position;
    }
    else if (o->position > position) o->position -= ahead / 2;
    else o->position += ahead / 2;
    o->status = (uint8_t)status;
    o->can = (uint8_t)can;
    o->length = length;
    o->known = known;
}

static void take_song(void)
{
    pc_song_t *o = &pc->out;
    const part_t *p = &pc->part[PC_SONG];
    char *const to[4] = {o->title, o->artist, o->album, o->player};
    static const uint8_t size[4] = {sizeof(o->title), sizeof(o->artist), sizeof(o->album), sizeof(o->player)};
    size_t at = 0;
    for (int i = 0; i < 4; i++)
    {
        size_t n = 0;
        while (at + n < p->whole && pc->song[at + n]) n++;
        clean(to[i], size[i], pc->song + at, n, false);
        at += n < p->whole - at ? n + 1 : n;
    }
    other_song(p->serial);
    o->known = o->status != PC_NOTHING && p->serial == pc->song_wanted;
    o->revision++;
}

static void take_cover(void)
{
    const part_t *p = &pc->part[PC_COVER];
    drop_cover();
    if (p->whole != COVER_BYTES || le16(pc->cover) != PC_COVER_SIZE || le16(pc->cover + 2) != PC_COVER_SIZE) return;
    uint16_t *px = (uint16_t *)(pc->cover + 4);
    for (unsigned i = 0; i < PC_COVER_SIZE * PC_COVER_SIZE; i++) px[i] |= 0x8000;
    pc->out.cover = px;
    pc->out.cover_revision++;
    pc->out.revision++;
}

// Counts the lines; the text stays as it came.
static void take_lyrics(void)
{
    const part_t *p = &pc->part[PC_LYRICS];
    drop_lyrics();
    unsigned at = 0, lines = 0;
    bool timed = false;
    while (p->whole - at >= 5 && lines < LINES_MAX)
    {
        unsigned n = pc->lyrics[at + 4];
        if (n > p->whole - at - 5) break;
        if (le32(pc->lyrics + at) != 0xffffffffu) timed = true;
        at += 5 + n;
        lines++;
    }
    pc->out.lines = (uint16_t)lines;
    pc->out.timed = timed;
    pc->out.lyrics_revision++;
    pc->out.revision++;
}

bool pc_song_lyrics(lyrics_t *out)
{
    memset(out, 0, sizeof(*out));
    if (!pc || !pc->out.lines) return false;
    const unsigned count = pc->out.lines, whole = pc->part[PC_LYRICS].whole;
    out->lines = malloc(count * sizeof(*out->lines));
    out->buf = malloc(whole + count);
    if (!out->lines || !out->buf)
    {
        free(out->lines);
        free(out->buf);
        memset(out, 0, sizeof(*out));
        return false;
    }
    char *to = out->buf;
    size_t left = whole + count;
    uint32_t last = 0;
    for (unsigned i = 0, at = 0; i < count; i++)
    {
        const unsigned n = pc->lyrics[at + 4];
        uint32_t ms = le32(pc->lyrics + at);
        if (!pc->out.timed) ms = (uint32_t)((uint64_t)pc->out.length * i / count);     // passes by evenly
        else if (ms == 0xffffffffu || ms < last) ms = last;
        last = ms;
        out->lines[i] = (lyric_line_t){ms, to};
        const size_t used = clean(to, left, pc->lyrics + at + 5, n, false) + 1;
        to += used;
        left -= used;
        at += 5 + n;
    }
    out->count = (int)count;
    return true;
}

static void take_note(void)
{
    const part_t *p = &pc->part[PC_NOTE];
    pc->note_result = 0xff;
    pc->note_new = false;
    if (p->whole < 3 || !clean(pc->note_text, sizeof(pc->note_text), pc->note + 2, p->whole - 2, true))
    {
        pc_note_done(PC_NOTE_REFUSED);
        return;
    }
    pc->note_color = pc->note[0] < 5 ? pc->note[0] : 0;
    pc->note_new = true;
}

const char *pc_song_note(unsigned *color)
{
    if (!pc || !pc->note_new) return NULL;
    pc->note_new = false;
    *color = pc->note_color;
    return pc->note_text;
}

void pc_note_done(unsigned result)
{
    if (!pc) return;
    pc->note_result = (uint8_t)result;
    uint8_t *p = letter(SAY_NOTE_DONE, pc->part[PC_NOTE].serial);
    if (p) p[2] = (uint8_t)result;
}

static void greet(void)
{
    if (pc->part[PC_HELLO].whole < 2 || !pc->hello[0]) return;
    pc->out.counted = pc->hello[1] >> 2 & 1;
    clean(pc->out.name, sizeof(pc->out.name), pc->hello + 2, pc->part[PC_HELLO].whole - 2, false);
    uint8_t *p = letter(SAY_HELLO, count_up());
    if (!p) return;
    p[2] = 1;
    p[3] = pc->keeps;
}

static void forget(void)
{
    const uint32_t revision = pc->out.revision + 1, cover = pc->out.cover_revision + 1, lyrics = pc->out.lyrics_revision + 1;
    memset(&pc->out, 0, sizeof(pc->out));
    memset(pc->part, 0, sizeof(pc->part));
    pc->out.revision = revision;
    pc->out.cover_revision = cover;
    pc->out.lyrics_revision = lyrics;
    pc->song_wanted = pc->cleared = 0;
    pc->told = pc->wanted[0] = pc->wanted[1] = 0;
    pc->age = 0;
    pc->here = pc->note_new = false;
    pc->missing = pc->seeking = 0;
    pc->put = pc->get;
}

void pc_song_take(const uint8_t r[MAIL_IN])
{
    if (!pc) return;
    const unsigned kind = r[0], serial = r[1], whole = le16(r + 2), offset = le16(r + 4), n = r[6];
    if (!kind || kind >= PC_KINDS || !serial || n > MAIL_IN - 7) return;
    if (kind == PC_BYE) { if (!whole && !offset && !n) forget(); return; }
    if (whole > limit[kind] || offset + n > whole || (whole && !n)) return;
    pc->silent = 0;
    if (!pc->here) { pc->here = true; pc->out.revision++; }
    part_t *p = &pc->part[kind];
    // The short ones repeat themselves, also under the same number.
    const bool again = (kind == PC_HELLO || kind == PC_STATE) && !offset;
    if (p->serial != serial || p->whole != whole || again)
    {
        // What is on the screen lies in the memory the new one goes to.
        if (kind == PC_COVER) drop_cover();
        if (kind == PC_LYRICS) drop_lyrics();
        pc->told &= (uint8_t)~(1u << kind);
        *p = (part_t){.serial = (uint8_t)serial, .whole = (uint16_t)whole, .calm = p->serial == serial ? p->calm : 0};
    }
    if (p->done)
    {
        if (kind == PC_NOTE && pc->note_result != 0xff && !p->calm) { p->calm = PATIENCE; pc_note_done(pc->note_result); }
        return;
    }
    if (offset > p->got) { question(kind); return; }
    if (offset < p->got) return;
    memcpy(room(kind) + offset, r + 7, n);
    p->got = (uint16_t)(p->got + n);
    p->still = 0;
    p->asked = 0;
    if (p->got < whole) return;
    p->done = true;
    if (kind == PC_COVER || kind == PC_LYRICS) pc->told |= 1u << kind;
    switch (kind)
    {
    case PC_HELLO: greet(); break;
    case PC_STATE: take_state(); break;
    case PC_SONG: take_song(); break;
    case PC_COVER: take_cover(); break;
    case PC_LYRICS: take_lyrics(); break;
    default: take_note(); break;
    }
}

// Both are sent once with their song. If all of it was lost, or the last
// question was, the whole is wanted again: twice, long after each other.
static void late(uint32_t passed)
{
    if (!pc->out.known) return;
    pc->age += passed;
    for (unsigned kind = PC_COVER; kind <= PC_LYRICS; kind++)
    {
        const part_t *p = &pc->part[kind];
        uint8_t *n = &pc->wanted[kind - PC_COVER];
        if (pc->told >> kind & 1 || *n > 1 || pc->age < (*n ? LATER : LATE)) continue;
        if (p->serial && !p->done && p->asked < QUESTIONS && p->still < STUCK) continue;    // it is coming
        uint8_t *q = letter(SAY_WANT, count_up());
        if (!q) return;
        q[2] = (uint8_t)kind;
        ++*n;
    }
}

void pc_song_tick(uint32_t passed)
{
    if (!pc || !pc->here || !passed) return;
    if (passed > 1000) passed = 1000;       // the console stood still, the PC did not: the next state tells
    if ((pc->silent += passed) >= PC_SILENCE) { forget(); return; }
    pc_song_t *o = &pc->out;
    if (o->status == PC_PLAYING)
    {
        o->position += passed;
        if (o->length && o->position > o->length) o->position = o->length;
    }
    pc->seeking = pc->seeking > passed ? pc->seeking - passed : 0;
    for (unsigned kind = PC_HELLO; kind < PC_BYE; kind++)
    {
        part_t *p = &pc->part[kind];
        p->calm = p->calm > passed ? (uint16_t)(p->calm - passed) : 0;
        if (!p->serial || p->done || p->asked >= QUESTIONS) continue;
        if ((p->still = (uint16_t)(p->still + passed)) < STUCK) continue;
        p->asked++;
        question(kind);
        p->still = 0;
    }
    late(passed);
    // Something plays, and its name never came.
    if (!pc->song_wanted || o->status == PC_NOTHING || o->known ||
        (pc->part[PC_SONG].serial == pc->song_wanted && !pc->part[PC_SONG].done)) { pc->missing = 0; return; }
    if ((pc->missing += passed) < MISSING) return;
    pc->missing = 0;
    uint8_t *p = letter(SAY_WANT, count_up());
    if (p) p[2] = PC_SONG;
}

bool pc_song_letter(uint8_t out[MAIL_OUT])
{
    if (!pc || pc->put == pc->get) return false;
    memcpy(out, pc->letters[pc->get % LETTERS], MAIL_OUT);
    pc->get++;
    return true;
}

bool pc_song_say(unsigned kind, uint32_t value)
{
    if (!pc || !pc->here || kind == SAY_RETRY || kind == SAY_NOTE_DONE) return false;
    if (kind == SAY_VOLUME)
    {
        // A turning wheel is one letter, as long as it has not left.
        uint8_t *last = pc->letters[(uint8_t)(pc->put - 1) % LETTERS];
        int steps = (int)(int32_t)value;
        const bool more = pc->put != pc->get && last[0] == SAY_VOLUME;
        if (more) steps += (int8_t)last[2];
        steps = steps < -STEPS ? -STEPS : steps > STEPS ? STEPS : steps;
        if (more) { last[2] = (uint8_t)steps; return true; }
        value = (uint8_t)steps;
    }
    uint8_t *p = letter(kind, count_up());
    if (!p) return false;
    if (kind == SAY_SEEK)
    {
        if (pc->out.length && value > pc->out.length) value = pc->out.length;
        for (int i = 0; i < 4; i++) p[2 + i] = (uint8_t)(value >> i * 8);
        pc->out.position = value;
        pc->seeking = SEEKING;
    }
    else p[2] = (uint8_t)value;
    return true;
}

const pc_song_t *pc_song(void) { return pc && pc->here ? &pc->out : NULL; }

bool pc_song_open(bool keeps)
{
    if (!pc) pc = calloc(1, sizeof(*pc));
    if (!pc) return false;
    forget();
    pc->keeps = keeps;
    return true;
}

void pc_song_close(void)
{
    free(pc);
    pc = NULL;
}
