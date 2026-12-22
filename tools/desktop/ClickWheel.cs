using DsiMusic.Wifi;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private bool PodLayout => skin.Id=="ipod" && !LibraryLayout;
    private bool podSeek, podDrag, podTurned;
    private double podAngle, podTravel, podStart;
    private PointF PodPoint(Point p)
    {
        float k=deck.Width/256;
        return new((p.X/zoom-deck.X)/k-128,(p.Y/zoom-deck.Y-6)/k-300);
    }
    private bool StartPod(Point p)
    {
        var v=PodPoint(p);
        float radius=v.X*v.X+v.Y*v.Y;
        if(radius is < 841 or > 6084) return false;
        held=At(p)?.Key;
        podDrag=true;
        podTurned=false;
        if(source==Source.Usb) podSeek=false;
        podStart=podSeek?DisplayProgress:DisplayVolume;
        podAngle=Math.Atan2(v.Y,v.X);
        podTravel=0;
        Capture=true;
        InvalidateDeck();
        return true;
    }
    private void MovePod(Point p)
    {
        var v=PodPoint(p);
        double angle=Math.Atan2(v.Y,v.X);
        double delta=Math.IEEERemainder(angle-podAngle,Math.Tau);
        if(!PodLayout || v.X*v.X+v.Y*v.Y is < 484 or > 7396 || Math.Abs(delta)>Math.PI/2)
        {
            podTurned=true;
            podDrag=false;
            Capture=false;
            return;
        }
        podAngle=angle;
        podTravel+=delta/Math.Tau;
        if(!podTurned && Math.Abs(podTravel)<.035) return;
        podTurned=true;
        held=null;
        if(Browsing)
        {
            PodIndex();
            int steps=(int)(podTravel*20);
            podTravel-=steps/20d;
            PodScroll(steps);
        }
        else if(podSeek) SliderSeek(podStart+podTravel*.35);
        else SliderVolume(podStart+podTravel*.6);
    }

    private void DrawPod(Canvas c,string level,bool quiet,int loop,bool random)
    {
        float k=deck.Width/256;
        RectangleF Low(float x,float y,float w,float h)=>R(deck.X+x*k,deck.Y+6+(192+y)*k,w*k,h*k);
        bool usb=source==Source.Usb;
        void Key(string id,string label,RectangleF r,Action go)
        {
            if(c.Held(id)||c.Over(id))
                c.Line(r.X+r.Width*.36f,r.Bottom-5*k,r.Right-r.Width*.36f,r.Bottom-5*k,skin.Accent,2*k);
            c.Hit(id,label,r,go);
        }
        Key("go.list",T("목록","List"),Low(95,33,66,41),PodMenu);
        if(!usb)
        {
            Key("transport.0",T("이전 곡","Previous"),Low(52,78,47,60),()=>TransportKey(Transport.Previous));
            Key("transport.2",T("다음 곡","Next"),Low(157,78,47,60),()=>TransportKey(Transport.Next));
        }
        Key("transport.1",usb?T("음소거","Mute"):T("재생 · 일시 정지","Play / Pause"),
            Low(95,142,66,41),()=>TransportKey(Transport.Toggle));
        var middle=Low(101,81,54,54);
        c.Mid(Browsing ? T("선택","Select") : podSeek && !usb ? $"{DisplayProgress*100:0}%" : level,middle,podSeek?skin.Accent:skin.Subtle,10.5f*k,true);
        Key("wheel.center",T("음량 · 곡 탐색","Volume / Seek"),middle,PodSelect);
        void Corner(string id,string label,float x,float y,Action go,bool on=false)
        {
            var r=Low(x,y,48,34);
            c.Mid(label,r,on?skin.Accent:skin.Subtle,10*k,on);
            Key(id,label,r,go);
        }
        Corner("mute",quiet?T("켜기","Unmute"):T("무음","Mute"),2,29,()=>TransportKey(Transport.Mute),quiet);
        Corner("go.skins",T("테마","Skins"),206,29,()=>Go(Sheet.Themes));
        Corner("mode.0",usb?T("설정","Setup"):loop==2?T("한 곡","One"):T("반복","Loop"),2,150,
               ()=>{if(usb) DevicePage(true);else TransportKey(Transport.Repeat);},!usb && loop>0);
        Corner("mode.1",usb?T("중지","Stop"):T("셔플","Mix"),206,150,
               ()=>{if(usb) StopUsb();else TransportKey(Transport.Shuffle);},!usb && random);
    }
}
