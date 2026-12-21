#ifdef MUSIC_TEAK
#include "scope.h"
#endif

typedef struct {
    uint16_t bg, grid, ink, bar, peak, dim;
} meter_color_t;

typedef struct {
    uint8_t decay[ANALYSIS_BANDS], peaks[ANALYSIS_BANDS], level[2];
} meter_state_t;

static meter_color_t meter_palette(void)
{
    const skin_colors_t *s = skin_colors();
    if (use_skin && s->scope_bg && s->scope_bar && s->scope_peak)
    {
        uint16_t bg = s->scope_bg;
        bool bright = (bg & 31) + 2 * ((bg >> 5) & 31) + ((bg >> 10) & 31) > 62;
        uint16_t ink = bright ? s->scope_peak : blend(s->scope_peak, 0xffff, 185);
        return (meter_color_t){ bg, blend(bg, ink, 37), ink, s->scope_bar, s->scope_peak, blend(bg, ink, 178) };
    }
    uint16_t ink = RGB(232,244,255);
    return (meter_color_t){ RGB(10,18,30), RGB(31,46,64), ink,
                            blend(T->accent, RGB(118,225,255), 88), ink, RGB(145,166,190) };
}

static void meter_backdrop(const meter_color_t *p, const char *title)
{
    rect(TOP, 0, 16, 256, 176, p->bg);
    text(TOP, FONT_12, 10, 22, 234, title, p->ink);
    for (int i=0; i<4; i++) rect(TOP, 9, 44+i*20, 238, 1, p->grid);
    text(TOP, FONT_12, 8, 110, 47, "47 Hz", p->dim);
    text(TOP, FONT_12, 59, 110, 43, "300", p->dim);
    text(TOP, FONT_12, 106, 110, 50, "1k", p->dim);
    text(TOP, FONT_12, 170, 110, 48, "5k", p->dim);
    text_right(TOP, FONT_12, 213, 110, 35, "20k", p->dim);
    text(TOP, FONT_12, 9, 131, 16, "L", p->ink);
    text(TOP, FONT_12, 9, 155, 16, "R", p->ink);
    text_right(TOP, FONT_12, 180, 175, 67, "47.6 kHz", p->ink);
}

// The tallest peak is at row 43. A bar covers rows 46..104. On a
// partial update, restore just that lane including the four grid lines.
static void meter_trace(meter_state_t *state, const spectrum_t *data, const meter_color_t *p, bool full)
{
    for (int i=0; i<ANALYSIS_BANDS; i++)
    {
        int x=9+i*10;
        int old=state->decay[i], old_peak=state->peaks[i];
        int val=data->bars[i];
        if (old > val+4) val=old-4;
        int peak = old_peak > val ? old_peak-1 : val;
        state->decay[i]=val;
        state->peaks[i]=peak;
        if (!full)
        {
            if ((val+3)/4 == (old+3)/4 && peak == old_peak) continue;
            rect(TOP, x, 43, 8, 62, p->bg);
            for (int j=0; j<4; j++) rect(TOP, x, 44+j*20, 8, 1, p->grid);
        }
        for (int j=0; j<val; j+=4)
            rect(TOP, x, 102-j, 8, 3, blend(p->bar, p->peak, 45+j*2));
        if (peak) rect(TOP, x, 103-peak, 8, 1, p->peak);
    }
    for (int c=0; c<2; c++)
    {
        int mid=137+c*24;
        // s8 * 9 >> 7 is in [-9,8]. Redrawing this entire small rectangle
        // also covers the connecting strokes of the previous frame.
        if (!full) rect(TOP, 26, mid-8, ANALYSIS_WAVE, 18, p->bg);
        rect(TOP, 26, mid, ANALYSIS_WAVE, 1, p->grid);
        int prev=mid;
        uint16_t *fb=utext_fb(TOP);
        for (int i=0; i<ANALYSIS_WAVE; i++)
        {
            int lo=mid-(data->high[c][i]*9>>7);
            int hi=mid-(data->low[c][i]*9>>7);
            int next=(lo+hi)/2;
            if (prev<lo) lo=prev;
            if (prev>hi) hi=prev;
            for (int y=lo; y<=hi; y++) fb[y*256+26+i]=p->bar;
            prev=next;
        }
        int level=(data->peak[c]*25+59)/60;
        for (int i=0; i<25; i++)
        {
            if (!full && (i < level) == (i < state->level[c])) continue;
            uint16_t color = i<20 ? p->bar : i<24 ? p->peak : RGB(255,116,98);
            rect(TOP, 148+i*4, mid-4, 3, 8, i < level ? color : p->grid);
        }
        state->level[c]=level;
    }
}

// Read-only tap outside the IRQ. Wait for buffer headroom before a new FFT.
static void draw_analysis(const app_model_t *m, bool enter)
{
    static int16_t samples[2 * ANALYSIS_FRAMES] __attribute__((aligned(4)));
    static spectrum_t data;
    static meter_state_t state;
    static meter_color_t palette;
    static uint64_t last;
    static play_state_t previous;
    static const char *last_line;
    uint64_t now = audio_frames_played();
    const char *title = m->np.valid ? m->np.info.tags.title : TX("재생 대기","Stopped");
    if (!*title && m->np.path)
    {
        const char *p = strrchr(m->np.path,'/');
        title = p ? p+1 : m->np.path;
    }
    bool track = changed(TOP, 1, hs(hi(790, m->np.index), title));
    bool change = enter || track || previous != m->np.state || now < last;
    bool live = m->np.valid && m->np.state == PS_PLAYING;
    bool safe = !live || !player_audio_low();
    if (!change && (!live || !safe || now-last < (m->economy ? 7900u : 2200u))) return;
    if (change)
    {
        memset(&state, 0, sizeof(state));
        palette = meter_palette();
        meter_backdrop(&palette, title);
    }
    previous = m->np.state;
    last = now;
    bool have = live && safe && audio_peek_stereo(samples, ANALYSIS_FRAMES);
#ifdef MUSIC_TEAK
    bool accelerated = false;
    if (have && !m->economy)
        accelerated = scope_display(&data,samples,change,cpuGetTiming());
    else
#endif
    if (have) analyze_pcm(&data,samples);
    else memset(&data,0,sizeof(data));

    meter_trace(&state, &data, &palette, change);
    const char *line = live ? have ? TX("스펙트럼 · 좌우 파형","Spectrum  ·  Stereo") : TX("버퍼 채우는 중","Buffering") :
                       m->np.state == PS_PAUSED ? TX("일시정지","Paused") : TX("재생 대기","Stopped");
#ifdef MUSIC_TEAK
    if (have)
        line = accelerated ? "Teak · FFT 1024" : scope_failed() ? TX("ARM9 · DSP 확인 실패","ARM9  ·  DSP unavailable") : "ARM9 · FFT 1024";
#endif
    if (change || last_line != line)
    {
        if (!change) rect(TOP, 9, 174, 169, 16, palette.bg);
        text(TOP, FONT_12, 9, 175, 169, line, palette.dim);
        last_line = line;
    }
}

#ifdef MUSIC_UI_TEST
// The host suite alternates incremental and forced redraws on the same
// bitmap. Keep independent decay histories and compare every pixel.
void ui_test_meter(const spectrum_t *data, bool full, bool reset)
{
    static meter_state_t history[2];
    meter_color_t p = meter_palette();
    if (reset) memset(&history[full], 0, sizeof(history[0]));
    if (full || reset) meter_backdrop(&p, "Meter");
    meter_trace(&history[full], data, &p, full || reset);
}
#endif
