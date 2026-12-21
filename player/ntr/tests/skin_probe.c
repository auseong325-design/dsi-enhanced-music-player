// The NTR skin uses aligned ARM block stores. Run the exact drawing code
// with host sanitizers and with QEMU user mode, comparing a digest of
// every LCD frame. No emulator timing or storage is involved in this test.
#include "../../tests/arm_harness.h"
#include "../skin.c"

#define FRAME (UI_W*UI_H)
static px lcd[2][FRAME], expected[2][FRAME], visible[2][FRAME];
static uint32_t trace[512], count;

static int check_frame(ui_snapshot_t *s)
{
    ui_target_t t={.top=lcd[0],.bottom=lcd[1]};
    skin_draw(s,&t);
    if (s->frame==1)
    {
        REQUIRE(t.top_dirty.y0==t.top_dirty.y1);
        REQUIRE(t.bottom_dirty.y0==66 && t.bottom_dirty.y1==108);
    }
    for (int i=0;i<2;i++)
    {
        ui_rows_t d=i ? t.bottom_dirty : t.top_dirty;
        REQUIRE(d.y0>=0 && d.y0<=d.y1 && d.y1<=UI_H);
        if (d.y1>d.y0)
            memcpy(&visible[i][d.y0*UI_W],&lcd[i][d.y0*UI_W],
                   (d.y1-d.y0)*UI_W*sizeof(px));
    }
    ui_snapshot_t ref=*s;
    ref.changed=UI_CHANGED_ALL;
    memset(expected,0,sizeof(expected));
    ui_target_t g={.top=expected[0],.bottom=expected[1]};
    skin_draw(&ref,&g);
    REQUIRE(!memcmp(visible,expected,sizeof(expected)));
    uint32_t sum=2166136261u;
    for (int i=0;i<2;i++) for (int k=0;k<FRAME;k++)
    {
        REQUIRE(expected[i][k]&0x8000);
        sum=(sum^expected[i][k])*16777619u;
    }
    REQUIRE(count<sizeof(trace)/sizeof(*trace));
    trace[count++]=sum;
    return 0;
}

int exercise(unsigned palette)
{
    // Use the portable fill function as a reference for every alignment
    // and remainder, including odd x and full-width merged scanlines.
    for (int w=1;w<=256;w++) for (int x=0;x<=3 && x+w<=UI_W;x++)
    {
        px color=(px)(0x8000u+4*w+x);
        box(lcd[0],x,1,w,4,color);
        ui_fill(expected[0],x,1,w,4,color);
        REQUIRE(!memcmp(lcd[0],expected[0],6*UI_W*sizeof(px)));
    }
    skin_init();
    ui_snapshot_t s={
        .api_version=UI_API_VERSION,.changed=UI_CHANGED_ALL,.state=UI_STATE_PLAYING,
        .repeat=UI_REPEAT_ONE,.favorite=true,.volume=19,.palette=palette,
        .meter_l=31,.meter_r=23,.title="여름 신호",.artist="Pocket Radio",.album="목록",
        .codec="MP3",.rate=44100,.kbps=192,.elapsed_ms=92300,.duration_ms=231008,
        .track_number=5,.track_count=31,.list_kind=UI_LIST_FOLDER,.folder="fat:/Music/",
        .list_count=31,.list_top=1,.cursor=4,.row_count=6,.battery=3,.hour=14,.minute=26,
        .english=palette%2,
        .rows={{"파일",UI_ROW_FOLDER,0},{"01.mp3",UI_ROW_MP3,0},{"02.flac",UI_ROW_FLAC,0},
               {"03. 여름 신호.mp3",UI_ROW_MP3,UI_ROWF_CURSOR|UI_ROWF_PLAYING|UI_ROWF_FAVORITE},
               {"04.mp3",UI_ROW_MP3,0},{"05.flac",UI_ROW_FLAC,0}}
    };
    REQUIRE(skin_hit(&s,41,66)==UI_CTL_ROW0+2);
    REQUIRE(skin_hit(&s,240,149)==UI_CTL_SCROLLBAR);
    REQUIRE(skin_hit(&s,76,175)==UI_CTL_PLAY_PAUSE);
    REQUIRE(skin_hit(&s,255,191)==UI_CTL_VOL_UP);
    REQUIRE(skin_hit(&s,256,191)==UI_CTL_NONE);
    REQUIRE(check_frame(&s)==0);
    s.changed=UI_CHANGED_LIST;
    s.frame=1;
    s.rows[2].flags^=UI_ROWF_CURSOR;
    s.rows[3].flags^=UI_ROWF_CURSOR;
    s.cursor--;
    REQUIRE(check_frame(&s)==0);
    for (unsigned i=0;i<99;i++)
    {
        s.frame++;
        s.changed=UI_CHANGED_TIME|UI_CHANGED_LEVEL;
        if (i%3==0) { s.changed|=UI_CHANGED_VOLUME; s.volume=i%32; }
        if (i%5==0) { s.changed|=UI_CHANGED_PRESS; s.pressed=(i*17)%(UI_CTL_ROW_LAST+1); }
        if (i%8==0) { s.changed|=UI_CHANGED_CLOCK; s.battery=i/8%5; s.minute=i%60; }
        if (i%7==0)
        {
            s.changed|=UI_CHANGED_STATE;
            s.state=i%4; s.repeat=i%3; s.shuffle=!s.shuffle; s.favorite=!s.favorite;
        }
        if (i%9==0) { s.changed|=UI_CHANGED_MESSAGE; s.message=i%2 ? "카드 읽기" : ""; }
        if (i>=40 && i<=46) { s.changed|=UI_CHANGED_MESSAGE; s.scan_seen=i==46 ? 0 : (i-39)*304; }
        if (i%13==0)
        {
            s.changed|=UI_CHANGED_TRACK;
            s.rows[i%6].flags^=UI_ROWF_PLAYING;
            s.codec=i%2 ? "FLAC" : "MP3";
            s.bits=i%2 ? (i%4==1 ? 24 : 16) : 16;
            s.kbps=i%2 ? (i%4==1 ? 4323 : 0) : 192;
        }
        if (i%4==0)
        {
            s.changed|=UI_CHANGED_LIST;
            s.row_count=(i/4)%7; s.list_count=s.row_count; s.list_top=0;
        }
        if (i%4==0)
        {
            s.list_kind=i%8 ? UI_LIST_FAVORITES : UI_LIST_FOLDER;
            s.list_truncated=i%12==0;
        }
        if (i==90 || i==91) { s.changed=UI_CHANGED_ALL; s.no_card=i==90; }
        s.meter_l=i%33; s.meter_r=(i*7)%33;
        s.elapsed_ms=i<8 ? i*100 : i*2111085u;
        s.duration_ms=i<2 ? 0 : i<8 ? 210000 : 2111085u*96u;
        REQUIRE(check_frame(&s)==0);
    }
    return 0;
}

int main(void)
{
    for (int i=0;i<skin_palette_count();i++)
    {
        int err=run_case(i);
        if (err) return err;
    }
    if (count!=404) return 1;
    emit(1,trace,count*sizeof(*trace));
    return 0;
}
