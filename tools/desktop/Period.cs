using System.Drawing.Drawing2D;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private void AmpDisplay(Canvas c,RectangleF r,double seconds,bool running,Bitmap? cover)
    {
        float k=r.Width/96;
        RectangleF Part(float x,float y,float w,float h)=>R(r.X+x*k,r.Y+y*k,w*k,h*k);
        c.Fill(r,Skin.Hex("050c08"));
        c.Frame(r,Skin.Hex("636777"));
        var bright=Skin.Hex("7cff39");
        var dim=Skin.Hex("19341c");
        int time=(int)Math.Clamp(seconds,0,5999);
        int number=time/60*100+time%60;
        ReadOnlySpan<int> segments=[0x3f,6,0x5b,0x4f,0x66,0x6d,0x7d,7,0x7f,0x6f];
        for(int digit=3;digit>=0;digit--)
        {
            int mask=segments[number%10];
            number/=10;
            float x=6+digit*20+(digit>=2?6:0);
            void Segment(int bit,float dx,float dy,float w,float h)
                =>c.Fill(Part(x+dx,17+dy,w,h),(mask&(1<<bit))!=0?bright:dim);
            Segment(0,2,0,12,2); Segment(1,14,2,2,11); Segment(2,14,15,2,11);
            Segment(3,2,26,12,2); Segment(4,0,15,2,11); Segment(5,0,2,2,11); Segment(6,2,13,12,2);
        }
        foreach(int y in new[]{24,35}) c.Fill(Part(46,y,3,3),bright);
        c.Mid("AMP  98",Part(3,1,55,14),Skin.Hex("ffd765"),9*k,true,"Tahoma");
        c.Mid(running?"PLAY":"STOP",Part(57,1,36,14),running?bright:Color.Silver,8*k,true);
        c.Line(r.Left+3,r.Y+49*k,r.Right-3,r.Y+49*k,dim);
        if(cover!=null) c.Image(cover,Part(4,54,37,37));
        else c.Image(skin.Cover,Part(4,54,37,37));
        for(int ch=0;ch<2;ch++)
        {
            var label=Part(43,52+ch*12,9,12);
            c.Mid(ch==0?"L":"R",label,bright,8*k,true);
            float value=ready && running ? bars[Meter.Bands+ch] : 0;
            for(int j=0;j<10;j++)
                c.Fill(Part(53+j*3.8f,55+ch*12,3,6),j>=value*10?dim:j>=8?Color.OrangeRed:bright);
        }
        c.Mid("STEREO",Part(42,77,51,14),skin.Subtle,8*k,true,"Tahoma");
    }

    private void AmpRails(Canvas c,float bar)
    {
        for(int side=0;side<2;side++)
        {
            float x=side==0?3:width-8;
            c.Grad(R(x,bar,5,height-bar-30),Skin.Hex("9999b0"),Skin.Hex("282a40"),true);
            for(float y=bar+6;y<height-34;y+=4) c.Fill(R(x+1,y,3,1),Skin.Hex("111322"));
        }
        for(int i=0;i<3;i++)
        {
            c.Fill(R(1,bar+i*2-5,width-2,1),Skin.Hex("181a27"));
            c.Fill(R(1,bar+i*2-4,width-2,1),Skin.Hex("adb0b8"));
        }
    }

    private void DinerFrame(Canvas c,float bar)
    {
        for(int side=0;side<2;side++)
        {
            float x=side==0?1:width-9;
            c.Grad(R(x,bar,8,height-bar-30),Skin.Hex("5c101e"),Skin.Hex("f54451"),true);
            c.Fill(R(x+3,bar,2,height-bar-30),Skin.Hex("ffa382"));
            for(float y=bar+7;y<height-38;y+=18)
                c.Lamp(x+1,y,Skin.Hex("ffda70"),6);
        }
        c.Grad(R(0,bar-3,width,5),Color.White,Skin.Hex("554045"));
        c.Fill(R(0,bar+2,width,1),Color.White);
    }

    private bool PeriodTab(Canvas c,RectangleF r,bool on,bool hot)
    {
        if(skin.Id is not ("ipod" or "itunes" or "classicamp" or "diner")) return false;
        if(skin.Id=="classicamp")
        {
            AmpKey(c,In(r,1),on,hot);
            return true;
        }
        bool red=skin.Id=="diner";
        var light=red?Skin.Hex("f96155"):Skin.Hex("69baf9");
        var dark=red?Skin.Hex("8a061a"):Skin.Hex("1457b3");
        Bezel(c,In(r,1),red?8:3,on?light:hot?Color.LightCyan:Color.White,
            on?dark:red?Skin.Hex("f3cf95"):Skin.Hex("c7ccd1"));
        c.Fill(R(r.X+5,r.Y+2,r.Width-10,1),A(Color.White,160));
        return true;
    }

    private static void AmpKey(Canvas c,RectangleF r,bool lit,bool hot)
    {
        var hi=Skin.Hex("989db7");
        var lo=Skin.Hex("101222");
        c.Fill(r,lo);
        c.Grad(In(r,1),lit?Skin.Hex("aaff59"):Skin.Hex(hot?"646983":"4c5068"),
            lit?Skin.Hex("70be1f"):Skin.Hex("24263c"));
        c.Line(r.X+1,r.Y+1,r.Right-2,r.Y+1,lit?lo:hi);
        c.Line(r.X+1,r.Y+1,r.X+1,r.Bottom-2,lit?lo:hi);
        c.Line(r.X+2,r.Bottom-2,r.Right-2,r.Bottom-2,lit?hi:lo);
        c.Fill(R(r.X+4,r.Bottom-5,6,2),lit?lo:Skin.Hex(hot?"fff266":"80a937"));
    }

    private bool PeriodButton(Canvas c,RectangleF r,bool on)
    {
        if(skin.Id=="classicamp") { AmpKey(c,r,on,false); return true; }
        if(skin.Id is not ("diner" or "itunes")) return false;
        Bezel(c,In(r,1),skin.Id=="diner"?r.Height*.42f:5,on?skin.Accent:Color.White,
            on?Mix(skin.Accent,Color.Black,.35):skin.Id=="diner"?Skin.Hex("eac68f"):Color.Silver);
        return true;
    }

    private void PeriodPanel(Canvas c,RectangleF box)
    {
        if (skin.Blur && skin.Id is ("ipod" or "itunes" or "diner" or "classicamp" or "luna"))
            c.SoftControl(box, 256, 192, PaintPeriodPanel);
        else PaintPeriodPanel(c,box);
    }

    private void PaintPeriodPanel(Canvas c,RectangleF box)
    {
        float k=box.Width/256;
        RectangleF Low(float x,float y,float w,float h)=>R(box.X+x*k,box.Y+y*k,w*k,h*k);
        var area=Low(0,73,256,64);
        if(Luna.For(skin) is {} xp)
        {
            xp.Bliss(c,area,.36f,.4f);
            c.Fill(Low(0,137,256,55),Skin.Hex("ece9d8"));
        }
        else if(skin.Id=="classicamp")
        {
            c.Fill(area,Skin.Hex("080b0b"));
            using var led=new SolidBrush(Color.Black);
            using var off=new SolidBrush(Skin.Hex("132016"));
            for(int i=0;i<48;i++)
            {
                int band=i*Meter.Bands/48;
                float level=ready && Moving ? bars[band] : 0;
                int n=Math.Clamp((int)MathF.Round(level*15),0,15);
                int peak=ready && Moving ? (int)MathF.Round(caps[band]*14) : -1;
                for(int j=0;j<15;j++)
                {
                    if(j<n || j==peak) led.Color=j==peak?Color.Ivory:j>11?Color.OrangeRed:j>8?Color.Gold:Color.LawnGreen;
                    c.G.FillRectangle(j<n || j==peak?led:off,Low(8+5*i,130-3.8f*j,4,2.6f));
                }
            }
            for(int n=0;n<3;n++) c.Fill(Low(0,134+n,256,1),n==1?Color.DarkGoldenrod:Color.Gold);
        }
        else if(skin.Id=="diner")
        {
            c.Grad(area,Skin.Hex("650a1d"),Skin.Hex("ea3644"));
            for(int i=0;i<32;i++)
            {
                c.Lamp(box.X+(i*8+1)*k,box.Y+75*k,Skin.Hex("ffd66b"),5*k);
                for(int j=0;j<2;j++) c.Fill(Low(i*8,125+6*j,8,6),(i+j)%2==0?Skin.Hex("301823"):Color.Ivory);
            }
            for(int i=0;i<3;i++) c.Grad(Low(0,94+i*8,256,5),Color.White,Color.DimGray);
        }
        else if(skin.Id=="itunes")
        {
            c.Grad(area,Skin.Hex("f7f7f7"),Skin.Hex("acacac"));
            for(float y=area.Y;y<area.Bottom;y+=3)
                c.Fill(R(area.X,y,area.Width,1),A(Color.White,31));
        }
        else if(skin.Id=="ipod")
        {
            c.Grad(Low(0,22,256,170),Color.White,Skin.Hex("e1e2e4"));
            var rim=Low(51,31,154,154);
            Bezel(c,rim,rim.Width/2,Skin.Hex("bcbec3"),Skin.Hex("e5e6e8"));
            Bezel(c,Low(100,80,56,56),28*k,Color.White,Skin.Hex("e4e5e7"));
            Color ink=Skin.Hex("5c6067");
            c.Mid("MENU",Low(97,39,62,21),ink,11*k,true,"Arial");
            DrawTransportMark(c,72*k+box.X,box.Y+108*k,8*k,0,false,ink);
            DrawTransportMark(c,184*k+box.X,box.Y+108*k,8*k,2,false,ink);
            DrawTransportMark(c,124*k+box.X,box.Y+164*k,6*k,1,false,ink);
            foreach(int x in new[]{130,134}) c.Fill(Low(x,158,2,12),ink);
        }
    }

    private static void DrawTransportMark(Canvas c,float cx,float cy,float size,int i,bool running,Color ink)
    {
        using var brush=new SolidBrush(ink);
        if(i==1 && running)
        {
            foreach(float x in new[]{-.75f,.25f}) c.Fill(R(cx+size*x,cy-size,size*.5f,size*2),ink);
            return;
        }
        int sign=i==0?-1:1;
        float half=i==1?size:size*.74f;
        for(int j=0;j<(i==1?1:2);j++)
        {
            float x=cx+sign*(i==1?.14f:j-.65f)*size;
            float w=i==1?.84f:.5f;
            c.G.FillPolygon(brush,new PointF[]{new(x-sign*size*w,cy-half),new(x+sign*size*w,cy),new(x-sign*size*w,cy+half)});
        }
        if(i!=1) c.Fill(R(cx+(sign*.99f-.13f)*size,cy-half,size*.26f,half*2),ink);
    }

    private bool PeriodTransport(Canvas c,RectangleF r,int i,bool running,bool disabled)
    {
        if(skin.Id is not ("classicamp" or "luna" or "diner" or "itunes" or "ipod")) return false;
        if (skin.Blur)
        {
            int w = Math.Min(i==1 ? 62 : 64, (int)Math.Ceiling(r.Width));
            int h = Math.Min(i==1 ? 62 : 56, (int)Math.Ceiling(r.Height));
            c.SoftControl(r, w, h, (local,box) => PaintPeriodTransport(local,box,i,running,disabled));
        }
        else PaintPeriodTransport(c,r,i,running,disabled);
        return true;
    }

    private void PaintPeriodTransport(Canvas c, RectangleF r, int i, bool running, bool disabled)
    {
        string id="transport."+i;
        bool down=c.Held(id), hot=c.Over(id);
        float cx=r.X+r.Width/2, cy=r.Y+r.Height/2;
        float size=Math.Min(r.Width,r.Height)*.89f;
        bool amp=skin.Id=="classicamp", red=skin.Id=="diner", xp=skin.Id=="luna";
        if(amp)
        {
            var key=R(cx-size*.52f,cy-size*.37f,size*1.04f,size*.74f);
            c.Fill(In(key,-2),Color.Black);
            c.Grad(key,down?Color.Gray:Color.White,down?Color.White:Skin.Hex("818ba8"));
            c.Grad(In(key,3),Skin.Hex(hot?"f7ffe7":"d7dfeb"),Skin.Hex("929dbb"));
            c.Frame(In(key,2),Skin.Hex("555978"));
            c.Fill(R(key.X+5,key.Bottom-5,key.Width-10,2),i==1 && running?Color.LawnGreen:Skin.Hex("646b83"));
        }
        else
        {
            var face=R(cx-size/2,cy-size/2,size,size);
            float border=size*.06f;
            bool green=xp && i==1;
            var hi=red?Skin.Hex("ff7775"):xp?Skin.Hex(green?"a8eb6c":"79bdff"):Color.White;
            var lo=red?Skin.Hex("aa0018"):xp?Skin.Hex(green?"21890c":"003fc4"):Skin.Hex("b2b5b9");
            c.Dot(R(face.X,face.Y+2,size,size),A(Color.Black,115));
            Bezel(c,face,size/2,Color.White,Color.Gray);
            var inner=In(face,border);
            Bezel(c,inner,inner.Width/2,down?lo:hi,down?hi:lo);
            c.Dot(R(cx-size*.33f,cy-size*.394f,size*.66f,size*.26f),A(Color.White,hot?155:75));
            using var shine=new Pen(A(Color.White,154),1.35f);
            c.G.DrawArc(shine,In(inner,2),198,147);
        }
        Color ink=disabled?Color.Gray:xp||red?Color.White:Skin.Hex("232c40");
        if(xp||red) DrawTransportMark(c,cx,cy+(down?2:1),size*.176f,i,running,A(Color.Black,130));
        DrawTransportMark(c,cx,cy+(down?1:0),size*.176f,i,running,ink);
    }
}
