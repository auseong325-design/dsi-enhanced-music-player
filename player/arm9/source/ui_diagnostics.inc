// Theme accent on a constant dark background, matching the spectrum page.
// The detailed console is still available in the player menu.
static const uint16_t meter_bg = RGB(10,18,30), meter_grid = RGB(34,50,70),
                      meter_ink = RGB(236,246,255), meter_dim = RGB(157,184,212),
                      meter_warn = RGB(255,176,103);

static uint16_t meter_accent(void)
{
    return blend(T->accent,RGB(118,225,255),88);
}

static void cpu_cell(int x, int y, const char *title, unsigned value)
{
    char number[24];
    snprintf(number,sizeof(number),"%u.%u%%",value/10,value%10);
    text(TOP,FONT_12,x,y,67,title,meter_dim);
    text_right(TOP,FONT_12,x+65,y,49,number,meter_ink);
    unsigned length = value >= 1000 ? 114 : (114 * value + 500) / 1000;
    rect(TOP,x,y+15,114,3,meter_grid);
    if (length) rect(TOP,x,y+15,length,3,meter_accent());
}

static void draw_diagnostics(const app_model_t *m, bool enter)
{
    const audio_status_t *s = &m->st;
    uint16_t accent = meter_accent();
    char tmp[86];
    if (enter)
    {
        rect(TOP,0,16,256,176,meter_bg);
        text(TOP,FONT_12,9,21,85,TX("재생 진단","Diagnostics"),accent);
        rect(TOP,9,115,238,1,meter_grid);
        rect(TOP,9,170,238,1,meter_grid);
    }
    uint32_t key = hi(hi(hi(12,decoder_block_kib()),m->mode),m->np.valid);
    const char *drive = !m->np.valid ? "" : !strncmp(m->np.path,"sd:/",4) ? "SD" : "FAT";
    if (changed(TOP,1,hs(hs(key,drive),m->np.info.codec)))
    {
        rect(TOP,95,20,152,14,meter_bg);
        snprintf(tmp,sizeof(tmp),"%s %s  ·  %u KiB",m->np.valid?m->np.info.codec:TX("재생 대기","Stopped"),drive,
                 decoder_block_kib());
        text_right(TOP,FONT_12,95,21,152,tmp,meter_ink);
        rect(TOP,0,172,256,20,meter_bg);
        const char *hint = m->mode == MODE_PLAYER ? TX("X 메뉴 · 상세 진단 / 기록 저장","X Menu  ·  Details / Save logs") :
                           m->mode == MODE_BROWSER ? TX("Y 읽기 검사 · X 메뉴","Y Read test  ·  X Menu") : TX("재생 화면에서 X · 기록 저장","Player menu  ·  Save logs");
        text_center(TOP,FONT_12,4,175,248,hint,meter_dim);
    }
    if (changed(TOP,2,hi(hi(14,s->fifo_level),s->fifo_min)))
    {
        rect(TOP,0,37,256,27,meter_bg);
        unsigned ms = s->fifo_level * 1000 / 47605;
        snprintf(tmp,sizeof(tmp),TX("버퍼 %u ms","Buffer %u ms"),ms);
        text(TOP,FONT_12,9,38,119,tmp,meter_ink);
        bool known = s->fifo_min != UINT32_MAX;
        if (known) snprintf(tmp,sizeof(tmp),TX("최저 %u ms","Min %u ms"),(unsigned)(s->fifo_min * 1000 / 47605));
        text_right(TOP,FONT_12,128,38,119,known?tmp:TX("최저 측정 전","Min --"),
                   known && !s->fifo_min ? meter_warn : meter_dim);
        rect(TOP,9,55,238,6,meter_grid);
        unsigned bar = (s->fifo_level * 238) / PCM_FIFO_FRAMES;
        if (bar) rect(TOP,9,55,bar>238?238:bar,6,accent);
        if (known && s->fifo_min < PCM_FIFO_FRAMES)
            rect(TOP,9+(s->fifo_min*237)/PCM_FIFO_FRAMES,53,2,10,meter_ink);
    }
    key = hi(hi(hi(hi(17,m->cpu_dec),m->cpu_src),m->cpu_isr),m->cpu_ui);
    if (changed(TOP,3,key))
    {
        rect(TOP,0,66,256,48,meter_bg);
        cpu_cell(9,68,TX("디코딩","Decode"),m->cpu_dec);
        cpu_cell(133,68,TX("변환","SRC"),m->cpu_src);
        cpu_cell(9,91,TX("오디오 IRQ","Audio IRQ"),m->cpu_isr);
        cpu_cell(133,91,TX("화면","Screen"),m->cpu_ui);
    }
    if (changed(TOP,4,hi(hi(hi(18,prof_max_io),prof_max_decode),prof_max_ui)))
    {
        rect(TOP,0,117,256,33,meter_bg);
        const char *const labels[] = {TX("읽기 최대","Peak read"),TX("디코딩 최대","Peak decode"),TX("화면 최대","Peak draw")};
        unsigned ticks[] = {prof_max_io,prof_max_decode,prof_max_ui};
        for (int i=0;i<3;i++)
        {
            int x=6+i*82;
            unsigned long tenths=((uint64_t)ticks[i]*10000+BUS_CLOCK/2)/BUS_CLOCK;
            snprintf(tmp,sizeof(tmp),"%lu.%lu ms",tenths/10,tenths%10);
            text_center(TOP,FONT_12,x,119,80,labels[i],meter_dim);
            text_center(TOP,FONT_12,x,134,80,tmp,meter_ink);
        }
    }
    if (changed(TOP,5,hi(hi(hi(19,s->underruns),s->late),m->clipped)))
    {
        rect(TOP,0,150,256,20,meter_bg);
        snprintf(tmp,sizeof(tmp),TX("공급 부족 %u   IRQ 지연 %u   포화 %lu","Low %u    Late IRQ %u    Clip %lu"),s->underruns,s->late,
                 (unsigned long)m->clipped);
        text_center(TOP,FONT_12,4,153,248,tmp,s->underruns || s->late || m->clipped ? meter_warn : meter_dim);
    }
}

static void check_header(const char *what, const char *name, const char *title)
{
    if (!page_shown)
    {
        page_shown = true;
        flow_on = false;
        flow_show(false);
        invalidate(BOT);
    }
    rect(BOT,0,0,256,192,meter_bg);
    rect(BOT,0,0,256,21,meter_grid);
    text(BOT,FONT_12,9,4,165,what,meter_ink);
    text_right(BOT,FONT_12,166,4,80,title,meter_accent());
    text_center(BOT,FONT_12,8,27,240,name,meter_ink);
}

static void read_header(const char *name, const char *title)
{
    check_header(TX("저장 장치 읽기 검사","Storage read test"),name,title);
}

void ui_read_progress(const char *name, int pass, uint32_t done, uint32_t total)
{
    if (pass<0 || pass>=4 || !total || done>total) return;
    char tmp[48];
    snprintf(tmp,sizeof(tmp),"%d / 4",pass+1);
    bottom_begin();
    read_header(name,tmp);
    snprintf(tmp,sizeof(tmp),"%u KiB   ·   %u%%",16u<<pass,(unsigned)((uint64_t)done*100/total));
    text_center(BOT,FONT_16,8,65,240,tmp,meter_ink);
    for (int i=0;i<4;i++)
    {
        int x=10+i*60;
        int n=i<pass?56:i==pass?(int)((uint64_t)done*56/total):0;
        rect(BOT,x,93,56,7,meter_grid);
        if (n) rect(BOT,x,93,n,7,meter_accent());
    }
    text_center(BOT,FONT_12,8,111,240,TX("파일을 네 번 읽고 CRC를 비교합니다","Read four times and compare CRCs."),meter_dim);
    text_center(BOT,FONT_12,8,166,240,TX("B 검사 중단","B Cancel"),meter_ink);
    bottom_end();
}

void ui_read_result(const char *name, const read_report_t *report)
{
    bottom_begin();
    read_header(name,report->cancelled?TX("중단","Canceled"):report->ok?TX("완료","Done"):TX("확인 필요","Check"));
    char tmp[56];
    rect(BOT,8,45,240,1,meter_grid);
    text(BOT,FONT_12,9,49,46,"KiB",meter_dim);
    text_right(BOT,FONT_12,49,49,65,"KiB/s",meter_dim);
    text_right(BOT,FONT_12,118,49,58,"p95 ms",meter_dim);
    text_right(BOT,FONT_12,180,49,67,TX("최대 ms","Max ms"),meter_dim);
    for (int i=0; i<4; i++)
    {
        const read_result_t *r=&report->rows[i];
        int y=66+16*i;
        uint16_t ink = r->state==READ_NONE ? meter_dim : r->state==READ_OK ? meter_ink : meter_warn;
        snprintf(tmp,sizeof(tmp),"%u",16u<<i);
        text(BOT,FONT_12,9,y,38,tmp,ink);
        if (r->state==READ_NONE || r->state==READ_IO_ERROR)
        {
            text_right(BOT,FONT_12,49,y,198,r->state==READ_NONE ? TX("측정 안 함","No data") : TX("읽기 오류","Read error"),ink);
            continue;
        }
        if (r->state==READ_CRC_ERROR)
            snprintf(tmp,sizeof(tmp),TX("CRC 오류","CRC error"));
        else
            snprintf(tmp,sizeof(tmp),"%lu",(unsigned long)r->kib_s);
        text_right(BOT,FONT_12,49,y,65,tmp,ink);
        snprintf(tmp,sizeof(tmp),"%lu%s",(unsigned long)r->p95_ms,r->p95_ms==255?"+":"");
        text_right(BOT,FONT_12,118,y,58,tmp,ink);
        unsigned long us=r->max_us;
        snprintf(tmp,sizeof(tmp),"%lu.%03lu",us/1000,us%1000);
        text_right(BOT,FONT_12,180,y,67,tmp,ink);
    }
    rect(BOT,8,131,240,1,meter_grid);
    const char *status = report->no_memory ? TX("메모리 부족","Out of memory") : report->cancelled ? TX("검사를 중단했어요","Test canceled") :
                         !report->ok ? TX("읽기 또는 CRC 오류","Read or CRC error") :
                         report->pc ? TX("PC와 일치","PC match") : TX("4회 일치 · PC 기준 없음","4 matches  ·  No PC reference");
    if (report->ok) snprintf(tmp,sizeof(tmp),"%s  %08lX",status,(unsigned long)report->reference);
    text_center(BOT,FONT_12,4,137,248,report->ok ? tmp : status,report->ok?meter_accent():meter_warn);
    rrect(BOT,8,158,116,30,meter_grid);
    rrect(BOT,132,158,116,30,meter_grid);
    text_center(BOT,FONT_12,8,167,116,TX("X 결과 저장","X Save"),meter_accent());
    text_center(BOT,FONT_12,132,167,116,TX("A / B 닫기","A / B Close"),meter_ink);
    bottom_end();
}

// The speed of a card with the music going on. In the DSi-only area.
#define CARD_CODE __attribute__((section(".twl.text.card"), noinline))
CARD_CODE void ui_card_progress(const char *card, unsigned percent)
{
    char tmp[16];
    if (percent>100) percent=100;
    snprintf(tmp,sizeof(tmp),"%u%%",percent);
    bottom_begin();
    check_header(TX("카드 속도","Card speed"),card,tmp);
    text_center(BOT,FONT_16,8,65,240,percent<70?TX("이어서 읽는 중","Reading in a row"):TX("여기저기 읽는 중","Reading here and there"),meter_ink);
    rect(BOT,10,93,236,7,meter_grid);
    if (percent) rect(BOT,10,93,(int)percent*236/100,7,meter_accent());
    text_center(BOT,FONT_12,8,111,240,TX("읽기만 하고 카드에는 쓰지 않아요","Only reads. Nothing is written."),meter_dim);
    text_center(BOT,FONT_12,8,166,240,TX("B 그만","B Stop"),meter_ink);
    bottom_end();
}

CARD_CODE static void card_row(int i, const char *name, const char *value, bool bad)
{
    text(BOT,FONT_12,12,50+i*18,130,name,meter_dim);
    text_right(BOT,FONT_12,132,50+i*18,112,value,bad?meter_warn:meter_ink);
    rect(BOT,12,65+i*18,232,1,meter_grid);
}

CARD_CODE void ui_card_result(const char *card, const card_report_t *r)
{
    const char *const verdict[][2]={
        [CARD_BROKEN]={TX("파일을 끝까지 읽지 못했어요","The file could not be read"),TX("카드를 PC에서 검사해 보세요","Check the card on a PC")},
        [CARD_GAPS]={TX("재는 동안 소리가 끊겼어요","The sound broke up during the test"),TX("이 카드에서는 곡이 끊길 수 있어요","Music may skip on this card")},
        [CARD_SLOW]={TX("느린 카드예요","A slow card"),TX("MP3는 괜찮고 FLAC은 끊길 수 있어요","Fine for MP3, FLAC may skip")},
        [CARD_FAIR]={TX("노래를 듣기에 충분해요","Fast enough for music"),TX("큰 영상은 끊길 수 있어요","Large videos may stutter")},
        [CARD_GOOD]={TX("24비트 곡과 영상에도 충분해요","Fast enough for 24-bit music and video"),""}
    };
    const unsigned v=cardtest_verdict(r);
    char tmp[40];
    bottom_begin();
    check_header(TX("카드 속도","Card speed"),card,r->cancelled?TX("중단","Stopped"):v==CARD_BROKEN?TX("확인 필요","Check"):TX("완료","Done"));
    snprintf(tmp,sizeof(tmp),"%lu KiB/s",(unsigned long)r->kib_s);
    card_row(0,TX("이어서 읽기","In a row"),r->kib_s?tmp:"-",false);
    snprintf(tmp,sizeof(tmp),TX("%lu.%lu · 최대 %lu.%lu ms","%lu.%lu · max %lu.%lu ms"),(unsigned long)r->seek_us/1000,(unsigned long)r->seek_us/100%10,
             (unsigned long)r->seek_max_us/1000,(unsigned long)r->seek_max_us/100%10);
    card_row(1,TX("찾아가서 읽기","Here and there"),r->seek_us?tmp:"-",false);
    snprintf(tmp,sizeof(tmp),"%lu ms",(unsigned long)r->low_ms);
    card_row(2,TX("가장 적게 남은 소리","Least sound ready"),r->music?tmp:r->failed?"-":TX("음악 없이 쟀어요","No music was on"),false);
    snprintf(tmp,sizeof(tmp),TX("%lu번","%lu"),(unsigned long)r->gaps);
    card_row(3,TX("끊김","Gaps"),r->music?tmp:"-",r->gaps!=0);
    if (!r->cancelled)
    {
        text_center(BOT,FONT_12,4,125,248,verdict[v][0],v>CARD_SLOW?meter_accent():meter_warn);
        text_center(BOT,FONT_12,4,140,248,verdict[v][1],meter_ink);
    }
    else text_center(BOT,FONT_12,4,132,248,TX("끝까지 재지 않았어요","The test was not finished"),meter_warn);
    rrect(BOT,8,158,116,30,meter_grid);
    rrect(BOT,132,158,116,30,meter_grid);
    text_center(BOT,FONT_12,8,167,116,TX("A 다시","A Again"),meter_accent());
    text_center(BOT,FONT_12,132,167,116,TX("B 닫기","B Close"),meter_ink);
    bottom_end();
}
