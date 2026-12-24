// The drawer driven by a script on stdin: one command a line. Time passes a
// sixtieth of a second with every frame, as in main.c.
#include "studio/studio.h"

static const uint16_t *note_px;
static int note_w, note_h, note_x, note_y;
void ui_test_note(const uint16_t *px, int w, int h, int x, int y)
{
    note_px = px; note_w = w; note_h = h; note_x = x; note_y = y;
}

static void script_frame(unsigned down, unsigned held, unsigned up, unsigned rep)
{
    test_timing += BUS_CLOCK / 60;
    if (down || held || up || rep)
    {
        app_activity();
        app_model(&m, false);
        app_controls(&m, down, held, up, rep);
    }
    player_tick();
    if (app_mode() == MODE_STUDIO)
    {
        studio_tick();
        if (studio_done()) app_do(ACT_STUDIO_CLOSE, 0);
    }
    else studio_frame();
    if (!held && !ui_busy()) app_background();
    frame();
    app_drawn(&m);
}

static void script_shot(const char *name)
{
    char file[96];
    snprintf(file, sizeof(file), "%s.ppm", name);
    FILE *f = fopen(file, "wb");
    assert(f);
    fprintf(f, "P6 256 384 255\n");
    for (int i = 0; i < 2 * 256 * 192; i++)
    {
        uint16_t c = bitmap[i / (256 * 192)][i % (256 * 192)];
        int x = i % 256, y = i / 256;
        if (note_px && x >= note_x && x < note_x + note_w && y >= note_y && y < note_y + note_h)
        {
            uint16_t p = note_px[(y - note_y) * note_w + x - note_x];
            if (p & 0x8000) c = p;
        }
        for (int k = 0; k < 3; k++) { int v = c >> (5 * k) & 31; fputc(v << 3 | v >> 2, f); }
    }
    fclose(f);
}

static unsigned script_key(const char *name)
{
    static const struct { const char *name; unsigned key; } keys[] = {
        {"A", KEY_A}, {"B", KEY_B}, {"X", KEY_X}, {"Y", KEY_Y}, {"L", KEY_L}, {"R", KEY_R}, {"START", KEY_START},
        {"SELECT", KEY_SELECT}, {"UP", KEY_UP}, {"DOWN", KEY_DOWN}, {"LEFT", KEY_LEFT}, {"RIGHT", KEY_RIGHT}
    };
    for (unsigned i = 0; i < sizeof(keys) / sizeof(*keys); i++) if (!strcmp(keys[i].name, name)) return keys[i].key;
    fprintf(stderr, "no key %s\n", name);
    abort();
}

// The sound runs on for a while, with a frame every 50 ms.
static void script_play(int ms, unsigned hold)
{
    for (; app_mode() == MODE_MOVIE && ms > 0; ms -= 16)
    {
        if (!movie_state()->paused && (played += 47605 * 16 / 1000) > written) played = written;
        movie_tick();
        script_frame(0, hold, 0, 0);
        movie_prepare();
    }
    for (; ms > 0; ms -= 50)
    {
        for (int i = 0; i < 400 && player_pump(); i++) {}
        if (player_playing())
        {
            played += 47605 * 50 / 1000;
            if (played > written) played = written;
        }
        script_frame(0, hold, 0, 0);
    }
}

static void script_run(void)
{
    char line[256], a[160];
    unsigned hold = 0;
    script_clock = true;
    test_keys_down = 0;
    while (fgets(line, sizeof(line), stdin))
    {
        int x, y, x1, y1, n;
        line[strcspn(line, "\r\n")] = 0;
        if (!*line || *line == '#') continue;
        if (sscanf(line, "tap %d %d", &x, &y) == 2)
        {
            test_touch = (touchPosition){x, y};
            script_frame(KEY_TOUCH, KEY_TOUCH | hold, 0, KEY_TOUCH);
            for (int i = 0; i < 3; i++) script_frame(0, KEY_TOUCH | hold, 0, 0);
            script_frame(0, hold, KEY_TOUCH, 0);
            script_frame(0, hold, 0, 0);
        }
        else if (sscanf(line, "drag %d %d %d %d %d", &x, &y, &x1, &y1, &n) == 5)
        {
            for (int i = 0; i <= n; i++)
            {
                test_touch = (touchPosition){x + (x1 - x) * i / n, y + (y1 - y) * i / n};
                script_frame(i ? 0 : KEY_TOUCH, KEY_TOUCH | hold, 0, 0);
            }
            script_frame(0, hold, KEY_TOUCH, 0);
        }
        else if (sscanf(line, "down %d %d", &x, &y) == 2)
        {
            test_touch = (touchPosition){x, y};
            script_frame(KEY_TOUCH, KEY_TOUCH | hold, 0, 0);
        }
        else if (sscanf(line, "to %d %d %d", &x1, &y1, &n) == 3)
        {
            x = test_touch.px; y = test_touch.py;
            for (int i = 1; i <= n; i++)
            {
                test_touch = (touchPosition){x + (x1 - x) * i / n, y + (y1 - y) * i / n};
                script_frame(0, KEY_TOUCH | hold, 0, 0);
            }
        }
        else if (!strcmp(line, "up")) script_frame(0, hold, KEY_TOUCH, 0);
        else if (sscanf(line, "press %15s", a) == 1)
        {
            unsigned k = script_key(a);
            script_frame(k, k | hold, 0, k);
            script_frame(0, k | hold, 0, 0);
            script_frame(0, hold, k, 0);
        }
        else if (sscanf(line, "hold %15s", a) == 1) { hold |= script_key(a); script_frame(script_key(a), hold, 0, 0); }
        else if (sscanf(line, "release %15s", a) == 1) { hold &= ~script_key(a); script_frame(0, hold, script_key(a), 0); }
        else if (sscanf(line, "play %d", &n) == 1) script_play(n, hold);
        else if (sscanf(line, "wait %d", &n) == 1) while (n--) script_frame(0, hold, 0, 0);
        else if (sscanf(line, "shot %90s", a) == 1) { script_frame(0, hold, 0, 0); script_shot(a); }
        else if (sscanf(line, "now %90s", a) == 1) script_shot(a);      // no frame before it
        else if (sscanf(line, "theme %90s", a) == 1)
        {
            int t = skin_find(a);
            assert(t >= 0);
            app_do(ACT_THEME, t);
            for (int i = 0; i < 3; i++) script_frame(0, 0, 0, 0);
        }
        else if (sscanf(line, "lang %d", &n) == 1) { app_do(ACT_LANGUAGE, n); ui_repaint(); script_frame(0, 0, 0, 0); }
        else if (sscanf(line, "act %d %d", &x, &y) == 2) { app_do(x, y); script_frame(0, 0, 0, 0); }
        else if (sscanf(line, "open %d", &x) == 1) { app_do(ACT_STUDIO, x); script_frame(0, 0, 0, 0); }
        else if (!strcmp(line, "leave")) { app_do(ACT_STUDIO_CLOSE, 0); script_frame(0, 0, 0, 0); }
        else if (sscanf(line, "file %d", &x) == 1) { app_do(ACT_STUDIO_FILE, x); script_frame(0, 0, 0, 0); }
        else if (sscanf(line, "seek %d", &x) == 1) { app_do(ACT_SEEK_TO, x); script_frame(0, 0, 0, 0); }
        else if (sscanf(line, "date %d %d %d %d %d", &x, &y, &x1, &y1, &n) == 5)
            script_time = (struct tm){.tm_year = x - 1900, .tm_mon = y - 1, .tm_mday = x1, .tm_hour = y1, .tm_min = n};
        else if (sscanf(line, "short %d", &n) == 1) { refuse_at = n; refuse_rest = false; refusals = 0; }
        else if (sscanf(line, "lean %d", &n) == 1) { refuse_at = n; refuse_rest = true; refusals = 0; }
        else if (!strcmp(line, "enough")) { refuse_at = 0; printf("refused %u\n", refusals); }
        else if (!strcmp(line, "cut")) _exit(0);
        else if (!strcmp(line, "pos")) { now_playing_t n; player_now(&n); printf("pos %u state %d %s\n", (unsigned)n.source_ms, n.state, n.path); }
        else if (!strcmp(line, "mode")) printf("mode %d page %d notes %d\n", app_mode(), 0, studio_song_notes());
        else { fprintf(stderr, "what is: %s\n", line); abort(); }
    }
}
