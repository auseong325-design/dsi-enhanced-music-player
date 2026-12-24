// Logical coordinates are 192 x 256 after turning the console. Only one
// line is rendered offscreen at a time, including anti-aliased theme fonts.
static void reading_blit(int screen,unsigned turn,int y,int size)
{
    uint16_t *lcd=utext_fb(screen);
    for (int i=0;i<192;i++)
    {
        uint16_t *row=lcd+(turn==1 ? (191-i)*256+y : i*256+255-y);
        for (int j=0;j<size;j++) row[turn==1 ? j : -j]=strip[j*256+i];
    }
}

static void reading_line(int screen, unsigned turn, int font, int y, int indent,
                         const char *label, uint16_t ink, uint16_t paper)
{
    if (!turn)
    {
        text(screen,font,indent,y,250-indent,label,ink);
        return;
    }
    int size=utext_height(font);
    if (size<1 || size>16 || y<0 || y+size>256) return;
    for (int j=0;j<size;j++)
        for (int i=0;i<192;i++) strip[256*j+i]=paper;
    utext_offscreen(strip);
    utext_draw(UTEXT_OFFSCREEN,font,indent,0,186-indent,label,ink);
    utext_offscreen(NULL);
    reading_blit(screen,turn,y,size);
}

static void reading_band(unsigned turn,int y,int height,uint16_t color)
{
    if (turn) rect(BOT,turn==1 ? y : 256-y-height,0,height,192,color);
    else rect(BOT,0,y,256,height,color);
}

static void reading_tools(const reader_t *r)
{
    unsigned turn=r->kind==FILE_COMIC ? 0 : r->turn;
    int height=turn ? 256 : 192, step=turn ? 22 : 16;
    int start=turn ? 25 : 22;
    unsigned page=r->cursor/READER_ITEMS*READER_ITEMS;
    bool tools=r->menu==READ_TOOLS;
    const char *title=tools ? TX("독서 설정","Reading tools") :
                       r->menu==READ_MARKS ? TX("책갈피","Bookmarks") : TX("목차","Contents");
    char line[120],item[96];
    rect(BOT,0,0,256,192,T->bg);
    snprintf(line,sizeof(line),"%s   %u / %u",title,r->cursor+1,r->choices);
    if (r->menu==READ_MARKS) snprintf(line,sizeof(line),"%s %u/%u   %s",title,r->cursor+1,r->choices,TX("X 삭제","X Del"));
    reading_line(BOT,turn,FONT_12,5,8,line,T->text,T->bg);
    for (unsigned i=page;i<page+READER_ITEMS && i<r->choices;i++)
    {
        bool on=i==r->cursor;
        int y=start+(i-page)*step;
        uint16_t bg=on ? T->accent : T->panel;
        reading_band(turn,y,step-1,bg);
        reader_label(i,item,sizeof(item));
        if (tools) snprintf(line,sizeof(line),"%s%s",on ? "▶  " : "    ",item);
        else snprintf(line,sizeof(line),"%u   %s",i+1,item);
        reading_line(BOT,turn,FONT_12,y+(step-12)/2,7,line,on ? T->on_accent : T->text,bg);
    }
    if (turn)
    {
        const char *cells[4]={TX("B 뒤로","B Back"),tools ? "◀" : TX("L 이전","L Prev"),
                              tools ? TX("A 선택","A Set") : TX("A 이동","A Go"),
                              tools ? "▶" : TX("R 다음","R Next")};
        int size=utext_height(FONT_12);
        if (size<1 || size>16) return;
        reading_band(turn,height-25,25,T->button);
        for (int j=0;j<size;j++)
            for (int x=0;x<192;x++) strip[j*256+x]=T->button;
        utext_offscreen(strip);
        for (int j=0;j<4;j++)
        {
            int w=utext_width(cells[j]);
            int x=48*j+(w<46 ? (48-w)/2 : 1);
            utext_draw(UTEXT_OFFSCREEN,FONT_12,x,0,46,cells[j],T->btn_text);
        }
        utext_offscreen(NULL);
        reading_blit(BOT,turn,height-19,size);
        for (int x=48;x<192;x+=48)
            rect(BOT,turn==1 ? 233 : 2,turn==1 ? 191-x : x,21,1,T->line);
    }
    else
    {
        pref_button(2,169,60,false,TX("B 뒤로","B Back"));
        pref_button(66,169,60,false,tools ? "◀" : TX("L 이전","L Prev"));
        pref_button(130,169,60,false,TX("A 선택","A Go"));
        pref_button(194,169,60,false,tools ? "▶" : TX("R 다음","R Next"));
    }
}

static uint16_t line_tone(const reader_t *r,const read_line_t *line,uint16_t ink)
{
    if (line->heading || line->head) return r->dark ? RGB(127,205,255) : r->sepia ? RGB(109,55,16) : T->accent_dark;
    if (line->quote) return r->dark ? RGB(178,187,198) : r->sepia ? RGB(94,75,40) : T->sub;
    return ink;
}

// One line of a page: its ground and marks, and its text or the cells of a
// table. "step" is the height of a line.
static void reading_row(const reader_t *r,const read_line_t *line,int screen,int y,uint16_t ink,uint16_t paper)
{
    int font=r->zoom ? FONT_16 : FONT_12, step=r->step, wide=r->turn ? 178 : 242;
    int left=7+(line->quote ? r->turn ? 11 : 9 : 0)+line->indent;
    uint16_t tone=line_tone(r,line,ink), ground=paper;
    if (line->code || line->head)
    {
        // A ground a little nearer to the text
        ground=blend(paper,ink,r->dark ? 40 : 24);
        if (!r->turn) rect(screen,3,y-1,250,step,ground);
        else rect(screen,r->turn==1 ? y-1 : 257-y-step,3,step,186,ground);
    }
    if (line->rule)
    {
        uint16_t color=blend(paper,ink,80);
        int at=y+step/2-1;
        if (!r->turn) rect(screen,7,at,242,1,color);
        else rect(screen,r->turn==1 ? at : 255-at,7,1,178,color);
        return;
    }
    if (!r->turn)
    {
        if (line->quote) rect(screen,6,y,2,step-2,T->accent);
        if (!line->cells) text(screen,font,left,y,249-left,line->text,tone);
        for (int i=0;i<line->cells;i++)
            text(screen,font,7+line->x[i],y,wide-line->x[i],line->text+line->at[i],tone);
        return;
    }
    int size=utext_height(font);
    if (size<1 || size>16 || y<0 || y+size>256 || (!line->cells && !line->text[0])) return;
    for (int j=0;j<size;j++)
        for (int i=0;i<192;i++) strip[256*j+i]=i<3 || i>188 ? paper : ground;
    utext_offscreen(strip);
    if (!line->cells) utext_draw(UTEXT_OFFSCREEN,font,left,0,186-left,line->text,tone);
    for (int i=0;i<line->cells;i++)
        utext_draw(UTEXT_OFFSCREEN,font,7+line->x[i],0,wide-line->x[i],line->text+line->at[i],tone);
    utext_offscreen(NULL);
    reading_blit(screen,r->turn,y,size);
}

static void reading_position(const reader_t *r,char *pos,size_t len)
{
    if (r->book)
        snprintf(pos,len,"%s%u/%u   %u%%",r->marked ? "★ " : "",(unsigned)r->sheet+1,
                 (unsigned)r->sheets,(unsigned)r->percent);
    else if (r->sheets) snprintf(pos,len,"PDF %u/%u",(unsigned)r->sheet+1,(unsigned)r->sheets);
    else if (r->anchored) snprintf(pos,len,"%u%%",(unsigned)r->percent);
    else if (r->total) snprintf(pos,len,"%u / %u",(unsigned)r->page+1,(unsigned)r->total);
    else snprintf(pos,len,"%u   %u%%",(unsigned)r->page+1,(unsigned)r->percent);
}

static void reading_portrait(const app_model_t *m,const reader_t *r,uint16_t paper,uint16_t ink)
{
    unsigned turn=r->turn;
    int first=turn==1 ? BOT : TOP;
    rect(TOP,0,0,256,192,paper);
    rect(BOT,0,0,256,192,paper);
    if (r->kind==FILE_PAGES)
    {
        // Keep the whole viewport visible and let the player pan underneath.
        const view_image_t *im=&r->image;
        unsigned w=192, h=w*im->h/im->w;
        if (h>256) {h=256;w=h*im->w/im->h;}
        if (!w) w=1;
        if (!h) h=1;
        uint16_t *lcd=utext_fb(TOP);
        for (unsigned u=0;u<w;u++)
        {
            if (!(u&63)) media_pump_audio();
            unsigned x=u+(192-w)/2, sx=u*im->w/w;
            uint16_t *row=lcd+256*(turn==1 ? 191-x : x);
            unsigned step=(im->h<<16)/h;
            for (unsigned v=0;v<h;v++)
            {
                unsigned y=v+(256-h)/2;
                row[turn==1 ? y : 255-y]=im->px[((v*step)>>16)*im->w+sx]^(r->dark?32767:0);
            }
        }
        reading_line(BOT,turn,FONT_12,28,8,view_title(m),T->text,T->bg);
        reading_line(BOT,turn,FONT_12,102,8,TX("L/R 이전 · 다음","L/R Previous / Next"),T->text,T->bg);
        reading_line(BOT,turn,FONT_12,132,8,TX("X 확대   Y 반전","X Zoom   Y Invert"),T->text,T->bg);
    }
    else for (unsigned i=0;i<r->lines;i++)
    {
        if (!(i&7)) media_pump_audio();
        int screen=i<r->split ? first : (first==TOP ? BOT : TOP);
        reading_row(r,&r->rows[i],screen,5+(i%r->split)*r->step,ink,paper);
    }
    char pos[48];
    reading_position(r,pos,sizeof(pos));
    if (r->kind!=FILE_PAGES)
        reading_line(TOP,turn,FONT_12,238,7,view_title(m),T->sub,T->bg);
    char footer[96];
    snprintf(footer,sizeof(footer),"%s   %s",pos,TX("START 설정","START Tools"));
    reading_line(BOT,turn,FONT_12,238,7,footer,T->text,T->bg);
}
