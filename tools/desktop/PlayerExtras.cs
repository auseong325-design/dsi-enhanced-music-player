using System.Drawing.Drawing2D;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private bool words;
    private int lyricScroll;
    private long sleepEnd, bubbleStart, shownMinutes;
    private double fade=1;
    private double LocalGain=>prefs.Volume*.01*fade;
    private bool ShowWords=>words && source==Source.Local;
    private Overlay? deskLine,bubble;
    private string ClockLabel(double time,double total)=>prefs.Remaining?"−"+Duration(total-time):Duration(time);
    private void ClockHit(Canvas c,RectangleF r)=>c.Hit("clock",T("경과 / 남은 시간","Elapsed / remaining"),r,
        ()=>{ prefs.Remaining=!prefs.Remaining; Remember(); });
    private void ToggleWords()
    {
        words=!words;
        Invalidate();
    }
    private void ToggleDesktop()
    {
        prefs.DeskLyrics=!prefs.DeskLyrics;
        if(!prefs.DeskLyrics) deskLine?.Hide();
        Remember();
    }
    private void PlayerMenu(Canvas c,RectangleF r,float k)
    {
        string menuText=sleepEnd>0?$"{Math.Max(1,(sleepEnd-clock.ElapsedMilliseconds+59999)/60000)} min":T("메뉴","Menu");
        c.Mid(menuText+" ▼",r,c.Over("player.menu")?skin.Accent:skin.Ink,11*k,true);
        c.Hit("player.menu",T("가사 · 알림 · 로고 · 취침 예약","Lyrics · Notices · Logo · Sleep timer"),r,()=>
        {
            string Mark(bool on)=>on?"●  ":"○  ";
            string sleep=T("취침 예약","Sleep");
            int[] minutes=[0,15,30,60,90];
            Pick("player.menu",[Mark(words)+T("가사","Lyrics")+"   Ctrl+Y",
                Mark(prefs.DeskLyrics)+T("바탕화면 가사","Desktop lyrics")+"   Ctrl+Shift+Y",
                Mark(prefs.Bubble)+T("곡 알림","Track notice"),
                Mark(prefs.Icon)+T("로고 아이콘","Logo icon"),
                ..minutes.Select(m=>sleep+"   "+(m==0?T("끔","Off"):m+T("분"," min")))],-1,i=>
            {
                switch(i)
                {
                    case 0: ToggleWords(); break;
                    case 1: ToggleDesktop(); break;
                    case 2: prefs.Bubble=!prefs.Bubble; bubble?.Hide(); Remember(); break;
                    case 3: prefs.Icon=!prefs.Icon; bubble?.Hide(); Remember(); Invalidate(); break;
                    default: SetSleep(minutes[i-4]); break;
                }
            });
        });
    }
    private void SetSleep(int minutes)
    {
        sleepEnd=minutes==0?0:clock.ElapsedMilliseconds+60000L*minutes;
        fade=1;
        if(player!=null) player.Volume=LocalGain;
        Invalidate();
    }
    private void Words(Canvas c,RectangleF r,double time)
    {
        if(lyrics is not { } song)
        {
            c.Mid(T("가사 없음","No lyrics"),r,skin.Subtle,12);
            c.Hit("lyric.empty",T("곡 정보","Track info"),r,ToggleWords);
            return;
        }
        int index=song.Timed?Math.Max(0,song.Index(time)):lyricScroll;
        float step=r.Height/(LibraryLayout?3:5);
        float ease=song.Timed && prefs.Motion && index>0?(float)Math.Pow(1-Math.Clamp((time-song.Lines[index].At)/.24,0,1),3):0;
        var state=c.G.Save();
        c.G.SetClip(r,CombineMode.Intersect);
        for(int i=Math.Max(0,index-3);i<=Math.Min(index+3,song.Lines.Count-1);i++)
        {
            float y=r.Y+(r.Height-step)/2+(i-index+ease)*step;
            var row=R(r.X,y,r.Width,step);
            bool lit=i==index;
            c.Mid(song.Lines[i].Text,row,lit?skin.Ink:Mix(skin.Subtle,skin.Panel,.25),Math.Min(step-1,lit?14:12),lit);
        }
        c.G.Restore(state);
        int half=LibraryLayout?1:2;
        for(int j=-half;j<=half;j++)
        {
            int offset=j;
            c.Hit("lyric."+j,song.Timed?T("이 줄부터 재생","Seek to line"):T("휠로 이동","Scroll"),
                R(r.X,r.Y+(j+half)*step,r.Width,step),()=>
                {
                    if(lyrics!=song || !song.Timed || length.TotalSeconds<=0) return;
                    int line=Math.Max(0,song.Index(PlayTime))+offset;
                    if(line>=0 && line<song.Lines.Count) SeekLocal(song.Lines[line].At/length.TotalSeconds);
                });
        }
    }

    private void SongStarted()
    {
        bubble?.Hide();
        if(testing || !prefs.Bubble || (ContainsFocus && WindowState!=FormWindowState.Minimized)) return;
        bubbleStart=clock.ElapsedMilliseconds;
        bubble??=new Overlay(this,false);
        bubble.Notice(0);
    }
    private void ExtrasTick(long now)
    {
        if(sleepEnd>0)
        {
            long minutes=(sleepEnd-now+59999)/60000;
            if(minutes!=shownMinutes)
            {
                shownMinutes=minutes;
                if(WindowState!=FormWindowState.Minimized && At("player.menu") is { } menuHit)
                    Invalidate(Rect(menuHit.Area));
            }
            if(now>=sleepEnd)
            {
                PauseLocal();
                SetSleep(0);
            }
            else if(sleepEnd-now<=10000)
            {
                fade=(sleepEnd-now)/10000d;
                if(player!=null) player.Volume=LocalGain;
            }
        }
        if(testing) return;
        if(bubble?.Visible==true)
        {
            long age=now-bubbleStart;
            if(!playing || age>=4200 || ContainsFocus) bubble.Hide();
            else bubble.Notice(Math.Min(age,4200-age));
        }
        if(!playing || source!=Source.Local || !prefs.DeskLyrics || lyrics==null)
        {
            if(deskLine?.Visible==true) deskLine.Hide();
            return;
        }
        deskLine??=new Overlay(this,true);
        deskLine.Lyric(lyrics,PlayTime);
    }
}
