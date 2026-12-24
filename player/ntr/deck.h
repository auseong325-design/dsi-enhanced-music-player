// The top screen follows the DSi player's 96px cover layout. Repaint
// only the horizontal bands whose contents changed.
static void paper(px *fb,int y,int h,bool lyrics)
{
#ifdef MUSIC_NTR
    const px *src=lyrics ? VRAM_D : VRAM_B;
    memcpy(fb+256*y,src+256*y,512*h);
#else
    (void)lyrics;
    box(fb,0,y,256,h,f->paper);
#endif
}

static px on_accent(void)
{
    unsigned a=f->focus;
    return (a&31)*3+((a>>5)&31)*6+(a>>10&31)>178 ? BLACK : PAPER;
}

static void status(px *fb,const ui_snapshot_t *s,bool lyrics)
{
    paper(fb,0,16,lyrics);
    char time[32];
    snprintf(time,sizeof(time),"%02u:%02u",s->hour,s->minute);
    label(fb,5,2,42,time,f->white);
    if (s->track_count)
    {
        if (s->state==UI_STATE_PLAYING)
            for (int i=0;i<5;i++) box(fb,47+i,3+i,1,10-2*i,f->white);
        else { box(fb,47,4,2,8,f->white); box(fb,51,4,2,8,f->white); }
        snprintf(time,sizeof(time),"%u / %u",s->track_number,s->track_count);
        label(fb,58,2,89,time,f->white);
    }
    else label(fb,49,2,132,"DS Fliptune",f->white);
    if (s->shuffle) symbol(fb,165,1,MIX,f->white);
    if (s->repeat) symbol(fb,187,1,LOOP,f->white);
    box(fb,222,3,23,10,f->white);
    box(fb,245,6,2,4,f->white);
    box(fb,223,4,21,8,f->focus);
    for (int i=0;i<s->battery && i<4;i++)
        box(fb,224+5*i,5,4,6,s->battery==1 ? P(0xff6046) : f->white);
    if (s->charging) box(fb,225,8,17,1,f->white);
}

static void title_panel(px *fb,const ui_snapshot_t *s)
{
    paper(fb,16,84,false);
    paper(fb,100,24,false);
    const px *art=s->cover;
#ifdef MUSIC_NTR
    if (!art) art=VRAM_B+256*192;
#endif
    if (art) for (int y=0;y<96;y++) memcpy(fb+(24+y)*256+8,art+y*96,192);
    const char *song=str_or(s->title,s->no_card ? "DLDI" : TR("내 음악","My Music"));
    int n=ui_text_fit(song,130);
    char line[160];
    if (n>150) n=150;
    memcpy(line,song,n);
    line[n]=0;
    label(fb,116,28,130,line,f->ink);
    if (song[n]) label(fb,116,44,130,song+n,f->ink);
    if (s->no_card)
    {
        label(fb,116,66,130,TR("카드 읽기 실패","No storage"),f->lit);
        label(fb,116,82,130,TR("런처에서 확인","Check launcher"),f->lit);
    }
    else if (!s->rate)
    {
        label(fb,116,66,130,TR("목록에서 곡 선택","Choose a song"),f->lit);
        label(fb,116,82,130,TR("SELECT + ↑  검색","SELECT + Up   Find"),f->lit);
    }
    else
    {
        label(fb,116,66,130,str_or(s->artist,""),f->ink);
        label(fb,116,82,130,str_or(s->album,""),f->lit);
        if (!*str_or(s->artist,"") && !*str_or(s->album,""))
        {
            char order[36];
            snprintf(order,sizeof(order),TR("트랙 %02u","Track %02u"),s->track_number);
            label(fb,116,80,130,order,f->lit);
        }
    }
}

static void tiny_meter(px *fb,const ui_snapshot_t *s)
{
    // Preserve the cover at the left.
#ifdef MUSIC_NTR
    for (int y=100;y<117;y++) memcpy(fb+y*256+114,VRAM_B+y*256+114,132*2);
#else
    box(fb,114,100,132,17,f->paper);
#endif
    for (int k=0;k<16;k++)
    {
        int h=s->levels[k]/2;
        if (!s->levels[k] && (s->meter_l || s->meter_r))
        {
#ifdef MUSIC_NTR
            if (!visual)
#endif
                h=k<8 ? (s->meter_l>k*4 ? 5 : 0) : s->meter_r>(15-k)*4 ? 5 : 0;
        }
        px c=mix(f->lit,f->paper,19);
        box(fb,117+k*8,113,6,1,c);
        for (int j=0;j<h;j+=3) box(fb,117+k*8,112-j,6,2,j>=12 ? f->hot : f->mid);
    }
}

static void time_line(px *fb,const ui_snapshot_t *s)
{
    paper(fb,124,30,false);
    unsigned sec=s->elapsed_ms/1000,total=s->duration_ms/1000;
    unsigned width=total ? (unsigned)((uint64_t)sec*240/total) : 0;
    if (width>240) width=240;
    if (width)
    {
        box(fb,8,128,width,6,f->focus);
        box(fb,8,129,width,2,mix(f->focus,PAPER,13));
    }
    char text[28];
    snprintf(text,sizeof(text),"%u:%02u",sec/60,sec%60);
    label(fb,8,138,90,text,f->lit);
    snprintf(text,sizeof(text),"%u:%02u",total/60,total%60);
    label(fb,248-ui_text_width(text),138,90,text,f->lit);
    symbol(fb,102,137,SPEAKER,f->lit);
    snprintf(text,sizeof(text),"%u",s->volume);
    label(fb,122,138,31,text,f->lit);
}

static void details(px *fb,const ui_snapshot_t *s)
{
    paper(fb,154,38,false);
    char text[100];
    if (s->scan_seen)
        snprintf(text,sizeof(text),TR("목록 읽는 중   %lu","Reading folder   %lu"),(unsigned long)s->scan_seen);
    else if (s->message && *s->message) snprintf(text,sizeof(text),"%s",s->message);
    else if (s->rate)
    {
        if (s->kbps && s->codec && !strcmp(s->codec,"MP3"))
            snprintf(text,sizeof(text),"MP3     %ukbps     %u.%u kHz",s->kbps,(unsigned)s->rate/1000,(unsigned)s->rate/100%10);
        else snprintf(text,sizeof(text),"%s     %u bit     %u.%u kHz     %s",s->codec,s->bits,
                      (unsigned)s->rate/1000,(unsigned)s->rate/100%10,s->channels==1 ? "Mono" : "Stereo");
    }
    else snprintf(text,sizeof(text),"%s",TR("A  열기     B  상위 폴더","A  Open      B  Up"));
    label(fb,12,158,232,text,f->ink);
    if (s->favorite) symbol(fb,12,172,STAR,P(0xeb9e22));
    label(fb,s->favorite ? 32 : 12,173,s->favorite ? 212 : 232,
          s->rate ? str_or(s->file,"") : TR("SELECT + Y  테마 변경","SELECT + Y   Theme"),f->lit);
}

static void upper_deck(const ui_snapshot_t *s,ui_target_t *t,unsigned c)
{
    px *fb=t->top;
    if (c&(UI_CHANGED_STATE|UI_CHANGED_CLOCK|UI_CHANGED_TRACK))
    {
        status(fb,s,false);
        mark(&t->top_dirty,0,16);
    }
    if (c&UI_CHANGED_TRACK)
    {
        title_panel(fb,s);
        mark(&t->top_dirty,16,124);
    }
    if (c&(UI_CHANGED_TRACK|UI_CHANGED_LEVEL))
    {
        tiny_meter(fb,s);
        mark(&t->top_dirty,100,117);
    }
    if (c&(UI_CHANGED_TIME|UI_CHANGED_VOLUME|UI_CHANGED_TRACK))
    {
        time_line(fb,s);
        mark(&t->top_dirty,124,154);
    }
    if (c&(UI_CHANGED_MESSAGE|UI_CHANGED_STATE|UI_CHANGED_TRACK))
    {
        details(fb,s);
        mark(&t->top_dirty,154,192);
    }
}
