// Draw directly on the sub bitmap. Never decode more art, open a file, or
// redraw the bottom screen in this state. All time is wall or player time.
static void clock_digit(int x, int y, int value, uint16_t lit, uint16_t dim)
{
    static const uint8_t segments[] = {63,6,91,79,102,109,125,7,127,111,64};
    static const uint8_t bounds[7][4] = {
        {4,0,26,6}, {28,4,6,25}, {28,33,6,25}, {4,56,26,6},
        {0,33,6,25}, {0,4,6,25}, {4,28,26,6}
    };
    for (int i = 0; i < 7; i++)
    {
        const uint8_t *b = bounds[i];
        rrect(TOP, x+b[0], y+b[1], b[2], b[3], segments[value] & (1<<i) ? lit : dim);
    }
}

static void draw_saver(const app_model_t *m)
{
    time_t now = time(NULL);
    const struct tm *tm = ui_clock(now);
    const now_playing_t *np = &m->np;
    bool track = m->saver == SAVER_TRACK && np->valid;
    const char *file = strrchr(np->path, '/');
    const char *name = !np->valid ? "" : np->info.tags.title[0] ? np->info.tags.title :
                       file ? file+1 : np->path;
    // Move as a unit every 20 s. No data-dependent phase from frame rate.
    static const int8_t offsets[8][2] = {{0,0},{6,4},{9,-3},{3,-9},{-4,-6},{-9,1},{-5,8},{2,9}};
    unsigned phase = !tm || m->prefs.still || m->economy ? 0 : ((unsigned)now / 20) & 7;
    int x = offsets[phase][0], y = offsets[phase][1];
    uint16_t bg = blend(RGB(0,0,0), T->accent, 20);
    uint16_t fg = blend(T->accent, RGB(255,255,255), 118);
    uint16_t dim = blend(bg, fg, 26);
    uint32_t key = hi(hi(50, track), tm ? tm->tm_hour*60 + tm->tm_min : -1);
    key = hi(hi(hi(hi(key, phase), m->locked), np->state), tm ? tm->tm_yday : -1);
    key = hi(key, m->prefs.saver);
    if (track) key = hi(hi(key, np->index), np->count);
    key = hs(hs(key, name), np->info.tags.artist);
    char buf[80];
    if (changed(TOP, 0, key))
    {
        rect(TOP, 0, 0, 256, 192, bg);
        region_set(TOP, 1, false);
        if (track)
        {
            char clock[12] = "--:--";
            if (tm) snprintf(clock, sizeof(clock), "%02d:%02d", tm->tm_hour, tm->tm_min);
            snprintf(buf, sizeof(buf), "%s    %s   %d / %d", clock,
                     np->state == PS_PLAYING ? "▶" : "Ⅱ", np->index+1, np->count);
            text_center(TOP, FONT_12, 12+x, 27+y, 232, buf, fg);
            text_center(TOP, FONT_16, 12+x, 56+y, 232, name, RGB(245,248,255));
            text_center(TOP, FONT_12, 12+x, 80+y, 232, np->info.tags.artist, fg);
        }
        else
        {
            int digits[4] = {10,10,10,10};  // four dashes until the RTC is available
            if (tm)
            {
                snprintf(buf, sizeof(buf), "%04d . %02d . %02d", tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday);
                text_center(TOP, FONT_12, 12+x, y+20, 232, buf, fg);
                digits[0] = tm->tm_hour / 10;
                digits[1] = tm->tm_hour % 10;
                digits[2] = tm->tm_min / 10;
                digits[3] = tm->tm_min % 10;
            }
            for (int i = 0; i < 4; i++) clock_digit(x+41+i*40+(i>1?20:0), y+47, digits[i], fg, dim);
            for (int i = 0; i < 2; i++) rrect(TOP, x+125, y+62+25*i, 6, 6, fg);
            text_center(TOP, FONT_12, 12+x, 127+y, 232, name, RGB(232,234,240));
        }
        text_center(TOP, FONT_12, 12+x, 154+y, 232, m->locked ?
                    TX("잠김 · 화면을 터치하세요","Locked  ·  Tap to wake") :
                    m->prefs.saver ? TX("터치 돌아가기  ·  X 보호기 끄기","Tap Return  ·  X Turn saver off") :
                    TX("터치하면 돌아갑니다","Tap to return"), blend(bg, fg, 173));
    }
    if (track && changed(TOP, 1, hi(hi(0, np->pos_ms/1000), np->len_ms)))
    {
        char elapsed[16], duration[16];
        fmt_time(elapsed, sizeof(elapsed), np->pos_ms);
        fmt_time(duration, sizeof(duration), np->len_ms);
        snprintf(buf, sizeof(buf), "%s    /    %s", elapsed, duration);
        rect(TOP, 16+x, 106+y, 224, 36, bg);
        rrect(TOP, 24+x, 108+y, 208, 5, dim);
        unsigned w = np->len_ms ? (uint64_t)np->pos_ms*208 / np->len_ms : 0;
        if (w > 2) rrect(TOP, 24+x, 108+y, w > 208 ? 208 : w, 5, fg);
        text_center(TOP, FONT_12, 16+x, 123+y, 224, buf, fg);
    }
}
