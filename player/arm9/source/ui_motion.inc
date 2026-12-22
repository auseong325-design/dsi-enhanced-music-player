// Animated detail lives below the album line. Restore a 132 x 20 patch
// from the active skin; never scale, move or overpaint the user's artwork.
// The audio and input loops own the frame rate. No animation asks for a tick.
typedef enum {
    GLASS, SCANNER, WAVE, REELS, WATER, LCD, HEART, PIXEL, RADIO,
    TILES, SONAR, DOTS, CONSOLE, GLIDER, SIGNAL_BARS, BEACH_WAVE, ORBIT_DIAL
} motif_t;
static motif_t motif;
static uint32_t motion_step, motion_last;
static bool motion_on;

static motif_t skin_motif(const char *id)
{
    static const struct { const char *id; motif_t motif; } map[] = {
        {"crystal",GLASS},{"matte",SCANNER},{"pulse",WAVE},{"tape",REELS},
        {"lagoon",WATER},{"matrix",LCD},{"berry",HEART},{"arcade",PIXEL},{"metro",RADIO},
        {"stride",TILES},{"ion",SONAR},{"pop",DOTS},{"studio",CONSOLE},{"prism",GLIDER},
        {"folder",SIGNAL_BARS},{"soda",BEACH_WAVE},{"orbit",ORBIT_DIAL},
        {"classicamp",LCD},{"itunes",WAVE},{"ipod",SCANNER},{"luna",SCANNER},{"diner",GLASS}
    };
    for (unsigned i = 0; i < sizeof(map)/sizeof(*map); i++)
        if (!strcmp(id, map[i].id)) return map[i].motif;
    return GLASS;
}

static void set_motif(const char *id)
{
    motif=skin_motif(id);
}

#ifdef MUSIC_UI_TEST
static uint32_t motion_test_time;
void ui_test_time(uint32_t ticks) { motion_test_time = ticks; }
#endif

static void motion_clock(const app_model_t *m)
{
    motion_on = !m->prefs.still && !m->economy && !player_loading() &&
                !(m->np.state == PS_PLAYING && player_audio_low());
    if (!motion_on) return;
#ifdef MUSIC_UI_TEST
    uint32_t t = motion_test_time;
#else
    uint32_t t = cpuGetTiming();
#endif
    // Subtract first, so a 32-bit timer wrap doesn't restart the sequence.
    uint32_t steps = (t - motion_last) / (BUS_CLOCK/10);
    motion_last += steps * (BUS_CLOCK/10);
    motion_step += steps;
}

static int bounce(unsigned value, int length)
{
    int phase = value % (2*length);
    return phase > length ? length*2 - phase : phase;
}

static void glint(int x, int y, int r, uint16_t color)
{
    if (!r) return;
    rect(TOP, x-r, y, 2*r+1, 1, color);
    rect(TOP, x, y-r, 1, 2*r+1, color);
    if (r >= 3)
    {
        rect(TOP, x-1, y-1, 3, 3, color);
        rect(TOP, x, y, 1, 1, 0xffff);
    }
}

static void animate_now(const app_model_t *m)
{
    bool run = motion_on && m->np.state == PS_PLAYING && !m->menu_count;
    if (!changed(TOP, 5, run ? motion_step + 1 : 0)) return;
    fill(TOP, 116, 98, 132, 20, T->bg);
    if (!run) return;
    unsigned t = motion_step;
    int a = T->accent, b = blend(T->panel, a, 132);
    static const int8_t wave[24] = {0,2,3,4,5,6,6,6,5,4,3,2,0,-2,-3,-4,-5,-6,-6,-6,-5,-4,-3,-2};
    switch (motif)
    {
    case GLASS:
        for (int i = 0; i < 5; i++)
        {
            unsigned p = (t + i*11) % 26;
            if (p < 10) glint(124+28*i, 106+i%3*2, bounce(p,5), i&1 ? a : b);
        }
        break;
    case SCANNER:
        for (int i = 0; i < 17; i++)
        {
            int amount = 240 - abs(i-bounce(t,16))*48;
            rect(TOP, 118+7*i, 107, 5, 4, blend(T->panel, a, amount < 36 ? 36 : amount));
        }
        break;
    case WAVE:
        for (int i = 0; i < 42; i++)
        {
            int v = wave[(i+t)%24];
            rect(TOP, 118+i*3, 108+v, 2, 2, a);
            rect(TOP, 118+i*3, 108-v, 2, 1, b);
        }
        break;
    case REELS:
        rect(TOP, 152, 114, 60, 1, a);
        for (int i=0; i<2; i++)
        {
            int x = 152+i*60;
            for (int j=0; j<24; j++)
                rect(TOP, x+wave[j], 108+wave[(j+6)%24], 1, 1, b);
            for (int j=0; j<3; j++)
            {
                int p = (t+8*j)%24;
                rect(TOP, x-1+wave[p]/2, 107+wave[(p+6)%24]/2, 2, 2, a);
            }
        }
        for (int j=0; j<4; j++) rect(TOP, 162+11*j+t%11, 112, 4, 1, a);
        break;
    case WATER:
        for (int i=0; i<4; i++)
        {
            int p = (t+i*9)%17;
            int x = 124+27*i + wave[(p+4*i)%24]/2;
            uint16_t col = blend(T->panel, a, 64+bounce(p,8)*13);
            if (p < 13)
            {
                rrect(TOP, x-3, 111-p, 6, 6, col);
                rect(TOP, x-1, 112-p, 2, 1, 0xffff);
            }
            else rect(TOP, x-5, 114, 10, 1, b);
        }
        break;
    case LCD:
        for (int i=0; i<19; i++)
        {
            int h = 1+bounce(t/2+i*i,4);
            for (int j=0; j<h; j++) rect(TOP, 120+6*i, 105-j*2+2, 4, 1, a);
        }
        break;
    case HEART:
        for (int i=0; i<4; i++)
        {
            int p = (t+7*i)%22, x=128+i*23;
            if (p < 9) glint(x, 107+i%2*4, bounce(p,4), i&1 ? a : RGB(255,144,41));
            if (p >= 10 && p < 19)
            {
                int y=122-p;
                rect(TOP,x-3,y,3,2,a);
                rect(TOP,x+1,y,3,2,a);
                for (int j=3; j>=0; j--) rect(TOP,x-j,y+5-j,2*j+1,1,a);
            }
        }
        break;
    case PIXEL:
    {
        int x=120+bounce(t*3,111), y=108-bounce(t,7);
        rect(TOP,x,y,8,2,a);
        rect(TOP,x+6,y+1,2,6,a);
        rect(TOP,x,y+5,6,4,a);
        rect(TOP,x+2,y+5,2,2,0xffff);
        break;
    }
    case RADIO:
    {
        int x=121+bounce(t,38)*3;
        rect(TOP,x,102,2,14,RGB(255,106,34));
        rect(TOP,x-2,102,6,2,a);
        break;
    }
    case TILES:
        for (int i=0; i<9; i++)
        {
            int p=(i+28-t%28)%14;
            int h = p<6 ? 3+3*bounce(p,3) : 2;
            rect(TOP,159+i*10,114-h,8,h, p<6 ? (i%3 ? RGB(0,142,129) : a) : T->line);
        }
        break;
    case SONAR:
        for (int i=0; i<3; i++)
        {
            int r = (t+i*6)%18;
            uint16_t col = blend(T->panel, a, 240-r*12);
            for (int j=0; j<24; j++)
                rect(TOP,181+wave[j]*r/3,107+wave[(j+6)%24]*r/14,2,1,col);
        }
        break;
    case DOTS:
        for (int i=0; i<6; i++)
        {
            int p = (t+i*13)%16;
            int jump = p<8 ? p*(8-p)/2 : 0;
            rect(TOP,124+15*i,115,7,1,b);
            rrect(TOP,124+15*i,108-jump,7,7,i%3==0 ? RGB(231,40,92) :
                  i%3==1 ? RGB(252,159,40) : a);
        }
        break;
    case CONSOLE:
        // Take both peaks from the existing snapshot. No second audio reader.
        for (int channel=0;channel<2;channel++)
        {
            int peak = channel ? m->st.peak_r : m->st.peak_l;
            int lamps = peak ? 1+(peak*21)/32768 : 0;
            for (int j=0; j<lamps && j<23; j++)
                rect(TOP,118+(j*11+1)/2,101+channel*7,4,5,j>=18 ? RGB(255,80,28) : a);
        }
        break;
    case SIGNAL_BARS:
        // The signal runs up the hinge, then a small star crosses the skyline.
        for (int i=0; i<5; i++)
            rect(TOP,119+4*i,114-2*i,3,2+2*i,i<1+bounce(t/2,4) ? a : b);
        for (int i=0; i<4; i++)
        {
            int p=(t+9*i)%38;
            if (p<9) glint(154+i*25,105+(i%2)*5,bounce(p,4),i&1 ? a : RGB(233,117,156));
        }
        break;
    case BEACH_WAVE:
        for (int i=0; i<40; i++)
            rect(TOP,120+i*3,110+wave[(i*2+t)%24]/3,3,1,a);
        for (int i=0; i<4; i++)
        {
            int p=(t+4*i)%17;
            if (p<11) glint(128+31*i+wave[(p+i)%24],111-p,1+i%2,i&1 ? b : RGB(248,132,30));
        }
        break;
    case ORBIT_DIAL:
        for (int i=0; i<6; i++)
        {
            int p=(t+24-i)%24;
            int xx=181+wave[p]*8, yy=107+wave[(p+6)%24];
            rect(TOP,xx,yy,4,2,blend(T->panel,a,250-i*36));
        }
        break;
    case GLIDER:
    {
        int x=139+(t*2)%96, y=107+wave[t%24]/2;
        for (int i=0;i<4;i++) rect(TOP,x-4*i-6,y+i,2,1,b);
        for (int i=0;i<10;i++) rect(TOP,x+i,y-i/3,1,1+i/2,a);
        rect(TOP,x+4,y+1,3,2,RGB(234,80,143));
        break;
    }
    }
}

// A four-step indicator, drawn after the normal tab artwork. Redrawing
// the base even on the last step prevents old highlights from persisting.
static int tab_flash(const app_model_t *m)
{
    static int last = -1;
    static uint32_t start;
    static bool active;
    if ((int)m->mode != last)
    {
        active = last >= 0 && motion_on;
        start = motion_step;
        last = m->mode;
    }
    if (!active) return -1;
    int step = (int)(motion_step - start);
    if (!motion_on || m->locked || m->notice || step < 0 || step >= 4)
    {
        active = false;
        return -1;
    }
    return step;
}

static void tab_mark(int x, int step)
{
    uint16_t ink = T->tab_on_text;
    if (motif == TILES || motif == LCD || motif == PIXEL || motif == CONSOLE)
        for (int i = 0; i <= step; i++) rect(BOT,x+4+i*14,19,11,2,ink);
    else if (motif == SONAR || motif == SCANNER || motif == RADIO || motif == GLIDER)
        rect(BOT, x+3+step*15, 19, 12, 2, ink);
    else
        rect(BOT, x+27-7*step, 19, 9+14*step, 2, ink);
}
