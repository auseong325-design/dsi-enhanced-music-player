// Small screen instruments. The clock redraws once per second and the
// record and star field at 8 Hz. No floating point or file access.
static int wave60(int tick)
{
    static const uint8_t q[]={0,13,27,40,52,64,75,86,95,104,111,117,122,125,127,128};
    int n=(tick+120)%60;
    return (n<30 ? 1 : -1)*q[n%30>15 ? 30-n%30 : n%30];
}

static void disk(px *fb,int cx,int cy,int radius,px color)
{
    int w=radius;
    for (int y=0;y<=radius;y++)
    {
        while (w*w+y*y>radius*radius) w--;
        box(fb,cx-w,cy-y,2*w+1,1,color);
        if (y) box(fb,cx-w,cy+y,2*w+1,1,color);
    }
}

static void hand(px *fb,int tick,int start,int len,int width,px color)
{
    int x=wave60(tick),y=-wave60(tick+15);
    for (int i=start;i<=len;i++)
        box(fb,128+(x*i>>7)-width/2,84+(y*i>>7)-width/2,width,width,color);
}

static void night(px *fb,const ui_snapshot_t *s)
{
    const int mode=s->page->option;
    unsigned tick=s->now_ms/125;
    px sky=P(0x09121e),cream=P(0xf8efd4),red=P(0xd04429);
    box(fb,0,0,256,192,sky);
    if (mode==1)
    {
        disk(fb,128,84,78,P(0x5d6a77));
        disk(fb,128,84,76,P(0xc4bfae));
        disk(fb,128,84,74,BLACK);
        disk(fb,128,84,71,cream);
        for (int t=0;t<60;t++) hand(fb,t,t%5 ? 65 : 59,67,t%5 ? 1 : 3,BLACK);
        for (int i=1;i<=12;i++)
        {
            char n[4];
            snprintf(n,sizeof(n),"%d",i);
            center(fb,117+wave60(5*i)*49/128,78-wave60(5*i+15)*49/128,22,n,BLACK);
        }
        hand(fb,s->hour%12*5+s->minute/12,-6,34,5,BLACK);
        hand(fb,s->minute,-7,53,3,BLACK);
        hand(fb,s->second,-12,60,1,red);
        disk(fb,128,84,4,red);
        disk(fb,128,84,1,cream);
    }
    else if (mode==2)
    {
        disk(fb,128,84,78,P(0x858996));
        disk(fb,128,84,76,P(0x0e1016));
        for (int r=73;r>=29;r-=3)
        {
            disk(fb,128,84,r,P(0x242936));
            disk(fb,128,84,r-1,P(0x11141c));
        }
        for (int i=0;i<8;i++)
        {
            hand(fb,5+i,30,73,2,P(0x303342));
            hand(fb,35+i,30,73,2,P(0x303342));
        }
        disk(fb,128,84,27,red);
        disk(fb,128,84,24,P(0xf4ac54));
        disk(fb,128,84,20,red);
        int t=tick%60;
        disk(fb,128+wave60(t)*16/128,84-wave60(t+15)*16/128,3,cream);
        disk(fb,128,84,5,BLACK);
        disk(fb,128,84,2,PAPER);
        disk(fb,224,28,12,P(0x88949d));
        disk(fb,224,28,8,P(0x444858));
        for (int i=0;i<97;i++)
        {
            int x=223-i/4-(i>70 ? (i-70)/2 : 0);
            box(fb,x,28+i,5,1,P(0xa1acb8));
            box(fb,x+1,28+i,2,1,PAPER);
        }
        box(fb,180,121,11,15,cream);
        box(fb,180,133,11,4,red);
    }
    else
    {
        for (int i=0;i<112;i++)
        {
            unsigned x=(i*137u+tick*(1u+i%3))&255;
            int y=(i*59u+i*i*7u)%134;
            int b=(tick+i*9u)&31;
            px light=mix(P(0x576da0),PAPER,b<16 ? b*2 : (31-b)*2);
            box(fb,x,y,1,1,light);
            if (i%13==0 && x>1 && x<254 && y>1)
            { box(fb,x-1,y,3,1,light); box(fb,x,y-1,1,3,light); }
        }
        disk(fb,196,39,19,cream);
        disk(fb,188,33,18,sky);
        for (int i=0;i<32;i++)
        {
            int h=10+(i*23+i*i)%30;
            box(fb,i*8,159-h,8,h,P(0x223451));
            for (int j=4;j<h;j+=6)
                if ((i+j)%5) box(fb,i*8+2,158-j,3,2,(i+j)%4 ? P(0x4e6390) : cream);
        }
        char time[16];
        snprintf(time,sizeof(time),"%02u:%02u",s->hour,s->minute);
        center(fb,80,75,96,time,cream);
    }
    center(fb,6,171,244,str_or(s->title,"DS Fliptune"),cream);
}

static void equalizer(px *fb,const ui_snapshot_t *s)
{
    box(fb,0,0,256,192,BLACK);
    status(fb,s,true);
    center(fb,6,29,244,str_or(s->title,"DS Fliptune"),PAPER);
    for (int k=0;k<16;k++)
    {
        int x=10+k*15;
        for (int j=0;j<24;j++)
        {
            px c=j<15 ? P(0x65e69b) : j<20 ? P(0xf4d247) : P(0xff543a);
            box(fb,x,151-4*j,11,3,j*5<s->levels[k]*4 ? c : P(0x17232e));
        }
    }
    center(fb,6,168,244,TR("저음                         고음","LOW                         HIGH"),PAPER);
}

static void find_screen(px *fb,px *pad,const ui_snapshot_t *s)
{
    const ui_page_t *p=s->page;
    paper(fb,0,192,true);
    status(fb,s,true);
    box(fb,0,16,256,176,f->paper);
    char count[28];
    snprintf(count,sizeof(count),"%d / %d",p->pages ? p->page+1 : 0,p->pages);
    label(fb,10,23,161,*p->name ? p->name : TR("이 폴더의 곡","Tracks in folder"),f->ink);
    label(fb,245-ui_text_width(count),23,95,count,f->lit);
    box(fb,0,40,256,1,f->rule);
    if (!p->pages) center(fb,6,91,244,TR("찾는 곡이 없습니다","No matching tracks"),f->lit);
    for (int i=0;i<7 && i+p->length[0]<p->pages;i++)
    {
        bool sel=i+p->length[0]==p->page;
        int y=42+i*21;
        if (sel)
        {
            box(fb,0,y,256,21,f->focus);
            box(fb,0,y+1,256,1,mix(f->focus,PAPER,10));
        }
        symbol(fb,6,y+4,NOTE,sel ? on_accent() : f->focus);
        label(fb,27,y+4,225,p->line[i],sel ? on_accent() : f->ink);
    }
    box(pad,0,0,256,192,f->body);
    soft(pad,4,3,248,26,f->rim);
    soft(pad,5,4,246,24,f->paper);
    if (!*p->name)
        label(pad,10,10,234,p->option==1 ? TR("영문 · 숫자","Letters and digits") :
              TR("한글 · 초성 검색","Hangul initials"),f->lit);
    else
    {
        char prefix[97];
        int at=p->length[1];
        memcpy(prefix,p->name,at);
        prefix[at]=0;
        char *left=prefix;
        while (*left && ui_text_width(left)>225)
        {
            do ++left; while (((unsigned char)*left&192)==128);
        }
        label(pad,10,10,233,p->name+(left-prefix),f->ink);
        box(pad,10+ui_text_width(left),8,1,16,f->focus);
    }
    for (int i=0;i<44;i++)
    {
        int x=i<40 ? 3+i%10*25 : (i-40)*64+2;
        int y=i<40 ? 32+i/10*31 : 157;
        int w=i<40 ? 24 : 60;
        bool go=i==43 || (i==39 && p->option==2);
        soft(pad,x,y,w,29,f->rim);
        soft(pad,x+1,y+1,w-2,26,go ? f->focus : f->body);
        box(pad,x+3,y+2,w-6,9,mix(go ? f->focus : f->body,PAPER,7));
        const char *name=i<40 ? p->keys[i] : i==40 ? (p->option==1 ? "ㄱㄴ" : "ABC") :
                         i==41 ? TR("지움","Del") : i==42 ? TR("닫기","Back") : TR("재생","Play");
        center(pad,x,y+8,w,!strcmp(name," ") ? "_" : name,go ? on_accent() : f->ink);
    }
}
