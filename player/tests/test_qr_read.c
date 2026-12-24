// The QR reader against pictures of codes (make_codes.py), against every
// version, level and mask of the maker, and against nonsense.
//   test_qr_read codes FILE        modules of qr.c for the pictures
//   test_qr_read read DIR          the pictures, with a rate for each kind
//   test_qr_read modules FILE      codes as modules, four pixels each
//   test_qr_read fuzz              no pictures needed
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "../studio.twl/qr.h"
#include "../studio.twl/qr_read.c"

#define OK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

static unsigned pauses;
static unsigned last_pause;         // 0: never stop
static bool pausing(void) { return ++pauses != last_pause; }
static uint32_t rnd = 2463534242u;
static uint32_t any(void) { rnd ^= rnd << 13; rnd ^= rnd >> 17; rnd ^= rnd << 5; return rnd; }

static void *room_for(int w, int h)
{
    const size_t n = qr_read_room(w, h);
    OK(n);
    uint8_t *p = malloc(n);
    OK(p);
    for (size_t i = 0; i < n; i++) p[i] = i * 37;       // never relies on zeros
    return p;
}

static void codes(const char *path)
{
    static const char *const said[] = {
        "https://example.com/", "여름 끝의 버스", "창문을 열면 바람이 먼저 탄다. 막차는 아직 오지 않았다.", "WIFI:T:WPA;S:Attic;P:paper boats;;",
        "BEGIN:VCARD\nVERSION:3.0\nFN:김하늘\nTEL:010-555-0123\nEMAIL:sky@example.com\nEND:VCARD", "0123456789", "a",
        "Paper Boats, The Low Tide, Harbour. 220 seconds. This one is long enough for a larger code with more alignment marks in it, and longer still."};
    FILE *f = fopen(path, "wb");
    OK(f);
    static uint8_t m[QR_BYTES];
    for (unsigned i = 0; i < sizeof(said) / sizeof(*said); i++)
    {
        int size;
        const uint32_t n = strlen(said[i]);
        OK(qr_make(said[i], n, m, &size));
        const uint32_t side = size;
        fwrite(&n, 4, 1, f); fwrite(&side, 4, 1, f); fwrite(said[i], 1, n, f); fwrite(m, 1, size * size, f);
    }
    OK(!fclose(f));
}

// Shares that have to be read, in hundredths.
static const struct { const char *kind; int least; } kinds[] = {
    {"straight", 100}, {"turned", 100}, {"tilted", 95}, {"blurred", 90}, {"noisy", 95}, {"uneven", 95}, {"stained", 90}, {"small", 90},
    {"inverted", 98}, {"mirrored", 98}, {"bent", 85}, {"scene", 95}, {"dense", 90}, {"hand", 90}, {"view", 90}, {"cut", 0}, {"none", 100}};

static void pictures(const char *dir, bool strict, const char *only)
{
    int bad = 0;
    for (unsigned k = 0; k < sizeof(kinds) / sizeof(*kinds); k++)
    {
        if (only && strcmp(only, kinds[k].kind)) continue;
        char path[512];
        snprintf(path, sizeof(path), "%s/%s", dir, kinds[k].kind);
        FILE *f = fopen(path, "rb");
        OK(f);
        uint32_t head[3];
        int all = 0, good = 0, seen = 0, wrong = 0;
        double spent = 0, longest = 0;
        char missed[400] = "";
        while (fread(head, 4, 3, f) == 3)
        {
            const int w = head[0], h = head[1];
            char *text = malloc(head[2] + 1);
            uint8_t *grey = malloc(w * h);
            OK(text && grey && fread(text, 1, head[2], f) == head[2] && fread(grey, 1, w * h, f) == (size_t)(w * h));
            text[head[2]] = 0;
            void *room = room_for(w, h);
            qr_code_t c;
            const clock_t t0 = clock();
            const qr_state_t s = qr_read(room, grey, w, h, &c, pausing);
            const double t = (double)(clock() - t0) / CLOCKS_PER_SEC * 1000;
            spent += t;
            if (t > longest) longest = t;
            const bool right = *text ? s == QR_READ && !strcmp(c.text, text) : s != QR_READ;
            good += right;
            seen += s == QR_SEEN;
            if (s == QR_READ && !right) { wrong++; fprintf(stderr, "%s %d wrong: [%s] is not [%s]\n", kinds[k].kind, all, c.text, text); }
            if (!right && strlen(missed) < 380) sprintf(missed + strlen(missed), " %d%s", all, s == QR_SEEN ? "s" : "");
            if (s == QR_READ) OK(strlen(c.text) == c.size && c.version >= 1 && c.version <= 40);
            free(room); free(grey); free(text);
            all++;
        }
        fclose(f);
        printf("%-9s %3d of %3d%s, %5.1f ms, at most %5.1f%s%s\n", kinds[k].kind, good, all, good * 100 >= all * kinds[k].least ? "" : "  TOO FEW", spent / all,
               longest, *missed ? ", missed" : "", missed);
        bad += good * 100 < all * kinds[k].least || wrong;
    }
    if (strict) OK(!bad);
}

static uint8_t *draw(const uint8_t *m, int side, int px, int quiet, int *size)
{
    const int n = *size = (side + 2 * quiet) * px;
    uint8_t *g = malloc(n * n);
    OK(g);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++)
        {
            const int mx = x / px - quiet, my = y / px - quiet;
            g[y * n + x] = mx >= 0 && my >= 0 && mx < side && my < side && m[my * side + mx] ? 30 : 220;
        }
    return g;
}

static void modules(const char *path)
{
    FILE *f = fopen(path, "rb");
    OK(f);
    uint32_t head[2];
    int all = 0, good = 0;
    while (fread(head, 4, 2, f) == 2)
    {
        const int side = head[1];
        char *text = malloc(head[0] + 1);
        uint8_t *m = malloc(side * side);
        OK(text && m && fread(text, 1, head[0], f) == head[0] && fread(m, 1, side * side, f) == (size_t)(side * side));
        text[head[0]] = 0;
        int n;
        uint8_t *g = draw(m, side, 4, 4, &n);
        void *room = room_for(n, n);
        qr_code_t c;
        const qr_state_t s = qr_read(room, g, n, n, &c, NULL);
        if (s == QR_READ && !strcmp(c.text, text)) good++;
        else fprintf(stderr, "code %d, %d modules: state %d, version %d, [%.60s] is not [%.60s]\n", all, side, s, c.version, c.text ? c.text : "", text);
        all++;
        free(room); free(g); free(m); free(text);
    }
    fclose(f);
    printf("%d of %d codes from modules\n", good, all);
    OK(good == all && all);
}

// Every length of the maker, upright, a few pixels a module.
static void round_trip(void)
{
    static uint8_t m[QR_BYTES];
    char said[QR_TEXT + 1];
    int seen[QR_VERSIONS + 1] = {0};
    for (int n = 1; n <= QR_TEXT; n += n < 40 ? 1 : 7)
    {
        for (int i = 0; i < n; i++) said[i] = 33 + any() % 94;
        said[n] = 0;
        int side, size;
        OK(qr_make(said, n, m, &side));
        uint8_t *g = draw(m, side, 3 + n % 3, 2 + n % 3, &size);
        void *room = room_for(size, size);
        qr_code_t c;
        OK(qr_read(room, g, size, size, &c, NULL) == QR_READ && !strcmp(c.text, said) && c.version == (side - 17) / 4);
        OK(!c.mirrored && !c.inverted && !c.parts && !c.binary);
        seen[c.version]++;
        free(room); free(g);
    }
    for (int v = 1; v <= QR_VERSIONS; v++) OK(seen[v]);
}

// Stopped in every pause it has, and read again in the same room.
static void stops(void)
{
    static uint8_t m[QR_BYTES];
    const char said[] = "https://example.com/harbour/timetable?day=1224&line=7&stop=paper+boats&from=attic+window&to=shore+road";
    int side, size;
    OK(qr_make(said, sizeof(said) - 1, m, &side));
    uint8_t *g = draw(m, side, 5, 4, &size);
    void *room = room_for(size, size);
    qr_code_t c;
    pauses = 0;
    OK(qr_read(room, g, size, size, &c, pausing) == QR_READ);
    const unsigned all = pauses;
    for (last_pause = 1; last_pause <= all; last_pause++)
    {
        pauses = 0;
        OK(qr_read(room, g, size, size, &c, pausing) == QR_STOPPED && pauses == last_pause && !c.size && !c.text[0] && !c.version);
        OK(qr_read(room, g, size, size, &c, NULL) == QR_READ && !strcmp(c.text, said));
    }
    last_pause = 0;
    free(room); free(g);
    printf("stops: at each of %u pauses\n", all);
}

// Reed-Solomon alone: as many errors and gaps as the checks allow, and more.
static void solomon(void)
{
    reader_t *r = room_for(48, 48);
    r->pause = NULL;
    field(r);
    int made_up = 0, over = 0;
    for (int round = 0; round < 60000; round++)
    {
        const int count = 7 + any() % 24, n = count + 1 + any() % (154 - count);
        uint8_t d[256] = {0}, was[256], bad[CHECK_MAX];
        // A word of the code: a multiple of the generator.
        for (int i = 0; i < n - count; i++) d[i] = any();
        uint8_t g[CHECK_MAX + 1] = {1};
        for (int i = 0; i < count; i++) for (int j = i + 1; j > 0; j--) g[j] ^= mul(r, g[j - 1], r->power[i]);
        uint8_t w[256];
        memcpy(w, d, sizeof(w));
        for (int i = 0; i < n - count; i++) { const uint8_t k = w[i]; for (int j = 0; j <= count; j++) w[i + j] ^= mul(r, g[j], k); }
        memcpy(d + n - count, w + n - count, count);
        memcpy(was, d, sizeof(was));
        const int gaps = round & 1 ? any() % (count - 1) : 0, errors = any() % ((count - gaps) / 2 + 1 + (round % 5 == 0) * 3);
        bool used[256] = {false};
        for (int i = 0; i < gaps + errors; i++)
        {
            int at;
            do at = any() % n; while (used[at] && gaps + errors < n);
            used[at] = true;
            if (i < gaps) { bad[i] = at; d[at] = any(); }
            else d[at] ^= 1 + any() % 255;
        }
        const bool possible = 2 * errors + gaps <= count, done = correct(r, d, n, count, bad, gaps, 0);
        if (possible) OK(done && !memcmp(d, was, n));
        else { over++; made_up += done; }
    }
    printf("solomon: %d words with too many errors, %d taken for another word\n", over, made_up);
    free(r);
}

// The words of a code after the correction can still hold anything.
static void nonsense(void)
{
    reader_t *r = room_for(48, 48);
    r->pause = NULL;
    qr_code_t c;
    uint8_t *d = malloc(WORDS);
    int texts = 0;
    for (int round = 0; round < 300000; round++)
    {
        const int n = 1 + any() % (round % 50 ? 80 : 2956);
        for (int i = 0; i < n; i++) d[i] = any();
        static const uint8_t mode[] = {1, 2, 4, 8, 7, 3, 5, 9, 4, 4};
        d[0] = mode[any() % 10] << 4 | (d[0] & 15);
        if (round & 1) { d[0] &= 0xf0; d[1] &= 0x3f; }
        r->version = 1 + any() % 40;
        r->size = r->raws = 0;
        uint8_t *exact = malloc(n);     // so that a step too far is seen
        memcpy(exact, d, n);
        if (understand(r, exact, n, &c))
        {
            texts++;
            OK(c.size == strlen(c.text) && c.size < QR_READ_TEXT);
            for (size_t i = 0; i < c.size; )
            {
                int k;
                const int v = utf8_char((const uint8_t *)c.text + i, c.size - i, &k);
                OK(v >= 32 || v == '\n');
                i += k;
            }
        }
        free(exact);
    }
    printf("nonsense: %d of 300000 were a text\n", texts);
    free(d); free(r);
}

// Damaged pictures: a code with rubbish over it, thrown together or cut.
static void wrecks(int rounds)
{
    static uint8_t m[QR_BYTES];
    int read = 0, wrong = 0;
    for (int round = 0; round < rounds; round++)
    {
        char said[160];
        const int n = sprintf(said, "%s %u", round & 1 ? "https://example.com/" : "wreck", any());
        int side, size;
        OK(qr_make(said, n, m, &side));
        uint8_t *g = draw(m, side, 3 + any() % 5, 1 + any() % 4, &size);
        const int w = most(48, size - (int)(any() % 9)), h = most(48, size - (int)(any() % 40));
        uint8_t *p = malloc(w * h);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) p[y * w + x] = y < size && x < size ? g[y * size + x] : any();
        for (int i = any() % 12; i > 0; i--)
        {
            const int x0 = any() % w, y0 = any() % h, dx = 1 + any() % (w / 3), dy = 1 + any() % (h / 3), what = any() % 4, c = any() & 255;
            for (int y = y0; y < least(h, y0 + dy); y++)
                for (int x = x0; x < least(w, x0 + dx); x++)
                    p[y * w + x] = what == 0 ? c : what == 1 ? any() : what == 2 ? p[(y - y0) * w + x - x0] : 255 - p[y * w + x];
        }
        void *room = room_for(w, h);
        qr_code_t c;
        const qr_state_t s = qr_read(room, p, w, h, &c, NULL);
        if (s == QR_READ) { read++; wrong += strcmp(c.text, said) != 0; }
        free(room); free(p); free(g);
    }
    printf("wrecks: %d of %d read, %d of them wrong\n", read, rounds, wrong);
    OK(!wrong);
}

// Pictures that keep the search as busy as possible.
static void patterns(void)
{
    static uint8_t p[640 * 480];
    void *room = room_for(640, 480);
    double worst = 0;
    unsigned calls = 0;
    for (int kind = 0; kind < 24; kind++)
    {
        for (int y = 0; y < 480; y++)
            for (int x = 0; x < 640; x++)
            {
                const int m = 2 + kind % 6, a = x / m % 9, b = y / m % 9, f = most(away(a - 4), away(b - 4));
                switch (kind / 6)
                {
                case 0: p[y * 640 + x] = f == 2 || f == 4 ? 230 : 20; break;            // marks side by side
                case 1: p[y * 640 + x] = any() & (255 >> kind % 6); break;
                case 2: p[y * 640 + x] = (x / m ^ y / m) & 1 ? 255 : 0; break;
                default: p[y * 640 + x] = (x / 30 + y / 30) % 3 ? 200 : f == 2 || f == 4 ? 200 : any() & 63; break;
                }
            }
        qr_code_t c;
        pauses = 0;
        const clock_t t0 = clock();
        OK(qr_read(room, p, 640, 480, &c, pausing) != QR_READ);
        const double t = (double)(clock() - t0) / CLOCKS_PER_SEC * 1000;
        if (t > worst) { worst = t; calls = pauses; }
    }
    // Flat, and the smallest and largest picture.
    for (int v = 0; v < 256; v += 51) { qr_code_t c; memset(p, v, sizeof(p)); OK(qr_read(room, p, 640, 480, &c, NULL) == QR_NOTHING); }
    free(room);
    OK(!qr_read_room(47, 48) && !qr_read_room(48, 1025) && !qr_read_room(-1, 100) && qr_read_room(1024, 1024));
    for (int i = 0; i < 40; i++)
    {
        const int w = 48 + any() % 100 + (i % 4 == 0) * 800, h = 48 + any() % 100 + (i % 7 == 0) * 800;
        uint8_t *g = malloc(w * h);
        for (int k = 0; k < w * h; k++) g[k] = any() & (i & 1 ? 255 : 96);
        room = room_for(w, h);
        qr_code_t c;
        OK(qr_read(room, g, w, h, &c, NULL) != QR_READ);
        free(room); free(g);
    }
    printf("patterns: the slowest one took %.0f ms with %u pauses\n", worst, calls);
}

int main(int argc, char **argv)
{
    if (argc > 2 && !strcmp(argv[1], "codes")) codes(argv[2]);
    else if (argc > 2 && !strcmp(argv[1], "read")) pictures(argv[2], argc < 4, argc > 3 && strcmp(argv[3], "-") ? argv[3] : NULL);
    else if (argc > 2 && !strcmp(argv[1], "modules")) modules(argv[2]);
    else if (argc > 1 && !strcmp(argv[1], "fuzz")) { round_trip(); stops(); solomon(); nonsense(); wrecks(argc > 2 ? atoi(argv[2]) : 1500); patterns(); }
    else return 2;
    return 0;
}
