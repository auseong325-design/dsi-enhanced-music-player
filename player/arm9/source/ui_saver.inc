// Draw directly on the sub bitmap. Never decode more art, open a file, or
// redraw the bottom screen in this state. All time is wall or player time.
// dim 0: only the segments that are lit.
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
        const bool on = segments[value] >> i & 1;
        if (on || dim) rrect(TOP, x+b[0], y+b[1], b[2], b[3], on ? lit : dim);
    }
}

// Integer drawing at native resolution. No extra framebuffer, allocation,
// trigonometry or SD traffic while the lower LCD is asleep.
static void disc(int x, int y, int radius, uint16_t ink)
{
    int w=radius;
    for (int j=0;j<=radius;j++)
    {
        while (w*w+j*j > radius*radius+radius/2) --w;
        rect(TOP,x-w,y+j,w*2+1,1,ink);
        if (j) rect(TOP,x-w,y-j,w*2+1,1,ink);
    }
}

static void stroke(int x,int y,int u,int v,int width,uint16_t c)
{
    int dx=abs(u-x),dy=-abs(v-y),err=dx+dy;
    for (;;)
    {
        rect(TOP,x-width/2,y-width/2,width,width,c);
        if (x==u && y==v) break;
        int e=2*err;
        if (e>=dy) { err+=dy; x+=x<u ? 1 : -1; }
        if (e<=dx) { err+=dx; y+=y<v ? 1 : -1; }
    }
}

// One revolution is 720 half-degree steps. Interpolate the six-degree
// samples so the short hand is halfway to the next mark at half past.
static int radial(int angle,int radius)
{
    static const int16_t quarter[]={0,107,213,316,416,512,602,685,761,828,887,935,974,1002,1018,1024};
    angle%=720;
    int a=angle%360;
    if (a>180) a=360-a;
    int i=a/12,t=a%12;
    int q=quarter[i]*(12-t)+(t ? quarter[i+1]*t : 0);
    int v=(q*radius+6144)/12288;
    return angle<360 ? v : -v;
}

static void hand(int x,int y,int angle,int start,int end,int width,uint16_t ink)
{
    stroke(x+radial(angle,start),y-radial(angle+180,start),
           x+radial(angle,end),y-radial(angle+180,end),width,ink);
}

static void analog_clock(int x,int y,const struct tm *tm,bool full,bool tick,uint16_t accent)
{
    const uint16_t ink=RGB(32,40,49),paper=RGB(248,241,218),red=RGB(200,50,28);
    if (full)
    {
        disc(x,y+2,68,RGB(8,12,19));
        disc(x,y,68,RGB(194,161,101));
        disc(x,y+1,67,RGB(102,73,45));
        disc(x,y,65,blend(ink,accent,65));
        disc(x,y,62,RGB(226,199,146));
        disc(x,y,61,RGB(139,119,86));
        disc(x,y+1,60,paper);
        for (int i=0;i<60;i++)
            hand(x,y,i*12,i%5 ? 54 : 51,57,i%5 ? 1 : 2,ink);
    }
    // Refresh only inside the tick marks on each second.
    disc(x,y,49,paper);
    text_center(TOP,FONT_16,x-14,y-47,28,"12",ink);
    text_center(TOP,FONT_16,x-14,y+31,28,"6",ink);
    text_center(TOP,FONT_16,x-50,y-8,18,"9",ink);
    text_center(TOP,FONT_16,x+32,y-8,18,"3",ink);
    if (!tm) { text_center(TOP,FONT_12,x-22,y-6,44,"--:--",ink); return; }
    char day[8];
    snprintf(day,sizeof(day),"%02d",tm->tm_mday);
    rect(TOP,x+9,y+10,18,16,RGB(178,160,132));
    rect(TOP,x+10,y+12,16,13,RGB(255,254,243));
    text_center(TOP,FONT_12,x+10,y+12,16,day,ink);
    hand(x,y,(tm->tm_hour%12)*60+tm->tm_min,0,28,4,ink);
    hand(x,y,tm->tm_min*12,0,44,3,ink);
    disc(x,y,4,ink);
    if (tick && (unsigned)tm->tm_sec<60)
    {
        int angle=tm->tm_sec*12;
        hand(x,y,angle,0,48,1,red);
        hand(x,y,angle+360,0,11,2,red);
        disc(x+radial(angle,41),y-radial(angle+180,41),3,red);
    }
    disc(x,y,2,red);
    disc(x,y,1,RGB(251,211,134));
}

static void turntable(int x,int y,bool full,int angle,bool playing,uint16_t accent)
{
    const uint16_t black=RGB(12,14,20),silver=RGB(203,206,193);
    if (full)
    {
        rrect(TOP,x-78,y-65,190,133,RGB(67,35,23));
        for (int j=0;j<126;j++)
        {
            int grain=((j*37)^(j*7))&31;
            rect(TOP,x-78,y-65+j,190,1,blend(RGB(101,50,31),RGB(218,151,85),135-j/2+grain));
        }
        rect(TOP,x-78,y-65,190,1,RGB(241,183,103));
        rect(TOP,x-78,y+61,190,1,RGB(213,133,68));
        disc(x,y,60,black);
        disc(x,y-1,59,silver);
        disc(x,y-1,57,RGB(72,75,82));
        for (int i=0;i<720;i+=8)
            hand(x,y-1,i,56,58,1,RGB(143,144,140));
        disc(x,y-1,55,black);
        for (int j=-53;j<=53;j++)
        {
            uint16_t *row=utext_fb(TOP)+(y-1+j)*256+x;
            for (int i=-53;i<=53;i++)
            {
                int d=i*i+j*j;
                if (d>53*53 || d<19*19) continue;
                int light=abs(i*2-j);
                int groove=((d/96)%3==1 || (d>=1320 && d<1460)) ? 54 : 16;
                row[i]=blend(black,RGB(136,144,166),groove+(light<26 ? (26-light)*3 : 0));
            }
        }
        // Counterweight, pivot, bent arm and cartridge.
        int tip=playing ? 36 : 73;
        rect(TOP,x+90,y-48,15,43,RGB(78,44,29));
        rect(TOP,x+92,y-46,11,39,black);
        for (int i=0;i<8;i++) rect(TOP,x+94,y-42+i*4,i%2 ? 4 : 7,1,silver);
        rect(TOP,x+91,y-26,13,5,silver);
        rect(TOP,x+91,y-24,13,1,black);
        stroke(x+87,y-50,x+83,y-32,9,black);
        disc(x+83,y-32,11,black);
        disc(x+83,y-32,9,silver);
        disc(x+83,y-32,7,RGB(72,74,77));
        stroke(x+83,y-32,x+tip+14,y+17,6,black);
        stroke(x+tip+14,y+17,x+tip,y+26,6,black);
        stroke(x+83,y-33,x+tip+14,y+16,3,silver);
        stroke(x+tip+14,y+16,x+tip,y+25,3,silver);
        stroke(x+tip+3,y+23,x+tip-4,y+28,7,black);
        rect(TOP,x+tip-7,y+29,6,3,RGB(232,77,47));
        for (int i=0;i<11;i++)
            hand(x+91,y+41,120+i*48,11,13,1,RGB(55,33,21));
        disc(x+91,y+42,9,black);
        disc(x+91,y+41,7,silver);
        rect(TOP,x+91,y+35,1,6,black);
        rect(TOP,x-68,y+46,12,6,black);
        for (int i=0;i<3;i++) rect(TOP,x-69,y-52+i*4,17,2,black);
        rect(TOP,x-66,y+48,8,2,playing ? RGB(255,106,51) : RGB(92,71,44));
    }
    y--;
    disc(x,y,18,RGB(255,227,166));
    disc(x,y,16,blend(RGB(198,63,40),accent,78));
    for (int i=0;i<4;i++)
        hand(x,y,angle+i*22,10,14,2,RGB(255,226,154));
    disc(x,y,5,black);
    disc(x,y,2,silver);
}

// Still lakeshore at dusk. Sparse twinkles and short reflections are the
// only animated pixels. The shoreline, windows and moon never flash.
static void lakeside(bool full,unsigned sec)
{
    if (full)
    {
        for (int j=0;j<138;j++)
        {
            uint16_t sky=j<72 ? blend(RGB(9,14,44),RGB(54,67,134),j*3) :
                         blend(RGB(47,59,119),RGB(239,139,113),(j-72)*4);
            rect(TOP,0,j,256,1,sky);
        }
        for (int i=0;i<76;i++)
        {
            int x=(i*73+9)%256,y=5+(i*i*13+i*7)%89;
            if (x<130 && y<51) continue;
            rect(TOP,x,y,1,1,RGB(151,167,215));
        }
        disc(197,46,21,RGB(66,79,139));
        disc(197,46,18,RGB(100,112,167));
        disc(197,46,16,RGB(255,238,191));
        disc(191,41,14,RGB(61,74,134));
        for (int i=0;i<256;i++)
        {
            int far=91+abs(i%94-47)/2+abs(i%27-13)/3;
            int near=106+abs((i+35)%121-60)/3+abs(i%13-6)/2;
            rect(TOP,i,far,1,139-far,RGB(72,65,119));
            rect(TOP,i,near,1,139-near,RGB(42,43,84));
        }
        for (int j=0;j<54;j++)
            rect(TOP,0,138+j,256,1,blend(RGB(64,76,123),RGB(10,17,39),j<30 ? j*8 : 255));
        const uint16_t shore=RGB(15,22,46),window=RGB(255,193,93);
        for (int i=0;i<124;i++)
        {
            int h=1+(124-i)/5;
            rect(TOP,i,136-h,1,h+5,shore);
            rect(TOP,i,141,1,h/2,RGB(24,33,61));
        }
        for (int i=0;i<17;i++)
        {
            int x=i*7;
            if (x>45 && x<85) continue;
            int h=12+(i*73)%17;
            for(int j=0;j<h;j++)
            {
                int w=j/5;
                rect(TOP,x-w,115+x/5-h+j,1+2*w,1,shore);
            }
        }
        rect(TOP,54,109,25,20,shore);
        rect(TOP,72,101,4,12,shore);
        for (int i=0;i<14;i++) rect(TOP,66-i,96+i,1+i*2,2,shore);
        for (int i=0;i<3;i++) rect(TOP,58+i*7,113,4,6,window);
        rect(TOP,65,104,3,4,window);
        for (int i=0;i<7;i++) rect(TOP,60+(i*7)%10,144+3*i,12-i,1,blend(shore,window,162-i*18));
    }
    for (int i=0;i<6;i++)
    {
        int x=15+(i*43)%236,y=58+(i*19)%25;
        glint(x,y,1,blend(RGB(64,74,132),RGB(255,248,190),44+40*bounce(sec+i*3,5)));
    }
    for (int i=0;i<9;i++)
    {
        int y=139+i*3;
        rect(TOP,171,y,55,1,blend(RGB(64,76,123),RGB(10,17,39),(y-138)*8));
        int w=4+(i*9)%15;
        rect(TOP,197-w/2+bounce(sec+i*7,9)-4,y,w,1,blend(RGB(48,57,106),RGB(255,217,156),185-i*16));
    }
}

// Only the tape window and counter change between label repaints.
static void cassette(int x,int y,const char *name,const now_playing_t *np,
                     bool full,unsigned angle,unsigned wound,bool moving)
{
    const uint16_t shell=RGB(43,45,48), black=RGB(13,14,16), paper=RGB(242,232,201);
    const uint16_t metal=RGB(164,162,149), edge=RGB(82,84,87);
    if (full)
    {
        rrect(TOP,x-108,y-62,216,127,black);
        rrect(TOP,x-107,y-63,214,124,edge);
        rrect(TOP,x-106,y-61,212,121,shell);
        rrect(TOP,x-99,y-55,198,92,paper);
        rect(TOP,x-94,y-50,17,17,black);
        text_center(TOP,FONT_12,x-94,y-48,17,"A",paper);
        text(TOP,FONT_12,x-71,y-49,163,name,RGB(32,52,86));
        rect(TOP,x-71,y-34,163,1,metal);
        rect(TOP,x-99,y-29,198,7,RGB(183,53,35));
        rect(TOP,x-99,y-22,198,6,RGB(234,109,40));
        rect(TOP,x-99,y-16,198,5,RGB(239,172,50));
        text(TOP,FONT_12,x-95,y+15,27,"60",black);
        text(TOP,FONT_12,x+71,y+15,27,"NR",black);
        rrect(TOP,x-69,y-23,138,56,shell);
        for (int i=0;i<21;i++)
            rect(TOP,x-61-i/4,y+40+i,122+i/4*2,1,i ? edge : metal);
        for (int s=-1;s<=1;s+=2)
        {
            for (int j=-1;j<=1;j+=2)
            {
                int u=x+s*101,v=y+j*55;
                disc(u,v,4,black);
                disc(u,v,2,metal);
                stroke(u-1,v-1,u+1,v+1,1,shell);
            }
            disc(x+s*48,y+51,6,shell);
            disc(x+s*48,y+50,4,black);
            rect(TOP,x+s*28-3,y+49,7,7,black);
            for (int i=0;i<6;i++) rect(TOP,x+s*83-12,y+42+i*3,24,1,black);
        }
        disc(x,y+46,3,black);
        disc(x,y+46,1,metal);
    }
    rrect(TOP,x-66,y-21,132,52,black);
    rect(TOP,x-60,y-15,120,40,RGB(103,96,84));
    for (int i=-3;i<=3;i++) rect(TOP,x+5*i,y+14,1,i ? 4 : 7,paper);
    for (int s=-1;s<=1;s+=2)
    {
        int u=x+s*39,v=y+5,r=13+(s<0 ? 11-(int)wound : (int)wound);
        disc(u,v,r,black);
        disc(u,v,r-1,RGB(68,46,35));
        disc(u,v,12,black);
        disc(u,v,11,paper);
        disc(u,v,8,black);
        for (int i=0;i<6;i++) hand(u,v,angle+i*120,6,9,2,paper);
    }
    char elapsed[16],duration[16],counter[40];
    fmt_time(elapsed,sizeof(elapsed),np->pos_ms);
    fmt_time(duration,sizeof(duration),np->len_ms);
    if (np->valid && moving) snprintf(counter,sizeof(counter),"%s    /    %s",elapsed,duration);
    else if (np->valid) snprintf(counter,sizeof(counter),"%s",duration);
    else strcpy(counter,"--:--    /    --:--");
    rect(TOP,x-90,y+70,180,15,blend(RGB(13,17,25),T->accent,16));
    text_center(TOP,FONT_12,x-90,y+71,180,counter,paper);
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
    uint32_t key = hi(hi(hi(50, m->saver), track), tm ? tm->tm_hour*60 + tm->tm_min : -1);
    key = hi(hi(hi(hi(key, phase), m->locked), np->state), tm ? tm->tm_yday : -1);
    key = hi(hi(key, m->prefs.saver), m->prefs.still || m->economy);
    if (track) key = hi(hi(key, np->index), np->count);
    key = hs(hs(key, name), np->info.tags.artist);
    char buf[80];
    bool full = changed(TOP,0,key);
    if (m->saver>=SAVER_ANALOG)
    {
        bool moving=!m->prefs.still && !m->economy;
        unsigned sec=moving && tm ? (unsigned)tm->tm_sec : 0;
        unsigned angle=moving && np->valid ? (np->pos_ms/500*45)%720 : 0;
        unsigned wound=0, tick=m->saver==SAVER_VINYL ? angle : sec;
        if (m->saver==SAVER_TAPE)
        {
            if (np->len_ms) wound=np->pos_ms>=np->len_ms ? 11 : (uint64_t)np->pos_ms*11/np->len_ms;
            tick=moving ? hi(hi(np->pos_ms/500,np->len_ms),wound) : 0;
        }
        if (!changed(TOP,1,tick) && !full) return;
        bool night=m->saver==SAVER_NIGHT;
        if (full && !night) rect(TOP,0,0,256,192,blend(RGB(13,17,25),T->accent,16));
        if (m->saver==SAVER_TAPE)
            cassette(128+x,78+y/2,name,np,full,angle,wound,moving);
        else if (night)
        {
            lakeside(full,sec);
            if (full)
            {
                if (tm) snprintf(buf,sizeof(buf),"%02d:%02d",tm->tm_hour,tm->tm_min);
                text(TOP,FONT_16,14+x,15+y,88,tm ? buf : "--:--",RGB(255,238,200));
                if (tm) {
                    snprintf(buf,sizeof(buf),"%04d. %02d. %02d",tm->tm_year+1900,tm->tm_mon+1,tm->tm_mday);
                    text(TOP,FONT_12,14+x,35+y,117,buf,RGB(178,193,229));
                }
            }
        }
        else
        {
            if (m->saver==SAVER_ANALOG) analog_clock(128+x,76+y/2,tm,full,moving,T->accent);
            else turntable(111+x,76+y/2,full,angle,np->valid && np->state==PS_PLAYING,T->accent);
            if (full) text_center(TOP,FONT_12,12+x,154+y/2,232,name,RGB(242,233,212));
        }
        if (full) text_center(TOP,FONT_12,12+x,174,232,m->locked ?
            TX("잠김 · 터치로 돌아가기","Locked  ·  Tap to wake") :
            m->prefs.saver ? TX("터치 돌아가기    X 끄기","Tap to return    X Off") :
            TX("터치로 돌아가기","Tap to return"),RGB(136,151,173));
        return;
    }
    if (full)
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
