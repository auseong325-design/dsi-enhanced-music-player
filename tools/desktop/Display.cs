using System.Drawing.Drawing2D;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private RectangleF panelBox;
    private readonly float[] bars=new float[Meter.Bands+2], caps=new float[Meter.Bands+2], trace=new float[Meter.Points];
    private long sampleAt, motionTime, motionAt;
    private IMeter? previousMeter;
    private bool ready;
    private int lastSignal;
    private bool SignalChanged()
    {
        // A steady tone can keep the same LCD cells lit for many samples.
        var state=new HashCode();
        state.Add(prefs.Panel);
        if(!ready || prefs.Panel==3) state.Add(motionTime/95);
        else if(prefs.Panel==0)
        {
            for(int i=0;i<Meter.Bands;i++)
            {
                state.Add((int)Math.Round(7*bars[i]));
                state.Add((int)Math.Round(24*caps[i]));
            }
        }
        else if(prefs.Panel==1)
        {
            foreach(float x in trace) state.Add(x);
        }
        else
        {
            state.Add((int)(bars[^1]*100));
            state.Add((int)(bars[^2]*100));
        }
        int next=state.ToHashCode();
        if(next==lastSignal) return false;
        lastSignal=next;
        return true;
    }
    private bool Moving => prefs.Motion && WindowState!=FormWindowState.Minimized &&
        (source switch { Source.Local=>playing,Source.Usb=>audio?.Playing==true && !usbMuted,_=>remote.PlayState==1 });

    private void Sample(IMeter? meter,double time,long now)
    {
        if(previousMeter!=meter)
        {
            previousMeter=meter;
            Array.Clear(bars); Array.Clear(caps);
            ready=false;
        }
        if(meter==null || prefs.Panel==3) return;
        Span<float> input=stackalloc float[Meter.Bands+2];
        float dt=Math.Clamp((now-sampleAt)/1000f,.01f,.12f);
        sampleAt=now;
        ready=meter.Read(time,input[..Meter.Bands],out input[^2],out input[^1]);
        if(!ready) return;
        if(prefs.Panel==1) ready=meter.Wave(time,trace);
        for(int i=0;i<input.Length;i++)
        {
            bars[i]+=(input[i]-bars[i])*(1-MathF.Exp(-dt*(input[i]>bars[i]?34:7)));
            caps[i]=Math.Max(bars[i],caps[i]-.41f*dt);
        }
    }

    private void Display(Canvas c,RectangleF r)
    {
        panelBox=r;
        var s=skin;
        c.Hit("display",T("표시 전환","Change display"),r,()=>{ prefs.Panel=(prefs.Panel+1)%4; ready=false; Remember(); });
        if(!ready || prefs.Panel==3 || !prefs.Motion)
        {
            Animate(c,r);
            return;
        }
        var g=c.G;
        var save=g.Save();
        g.SetClip(r,CombineMode.Intersect);
        g.TranslateTransform(r.X,r.Y);
        g.ScaleTransform(r.Width/128,r.Height/18);
        c.Fill(R(0,0,128,18),s.MeterBase);
        c.Frame(R(0,0,128,18),Mix(s.Edge,Color.Black,.5));
        var ghost=Mix(s.MeterBase,s.Meter,.13);
        bool dot=s.Id is "arcade" or "matrix" or "folder";
        bool amber=s.Id is "studio" or "tape" or "matte";
        if(prefs.Panel==0)
        {
            using var cells=new GraphicsPath();
            using var peaks=new GraphicsPath();
            using var off=new GraphicsPath();
            for(int i=0;i<Meter.Bands;i++)
            {
                int n=(int)Math.Round(7*bars[i]);
                float x=4+i*6;
                for(int j=0;j<7;j++)
                {
                    var path=j<n?cells:off;
                    var cell=R(x,14.5f-j*2,dot?4:5,dot?1.5f:1.65f);
                    path.AddRectangle(cell);
                }
                if(caps[i]>.04f) peaks.AddRectangle(R(x,14.5f-MathF.Round(24*caps[i])/2,dot?4:5,1.25f));
            }
            void Light(GraphicsPath path,Color ink)
            {
                using var brush=new SolidBrush(ink);
                g.FillPath(brush,path);
            }
            Light(off,ghost); Light(cells,s.Meter); Light(peaks,s.Peak);
        }
        else if(prefs.Panel==1)
        {
            for(int i=8;i<128;i+=8) c.Line(i,2,i,16,ghost,.7f);
            c.Line(2,9,126,9,ghost);
            using var p=new Pen(s.Meter,1.3f);
            var points=new PointF[Meter.Points];
            for(int i=0;i<trace.Length;i++) points[i]=new(1+i*2,9-7*trace[i]);
            if(dot) foreach(var point in points) c.Fill(R(point.X,MathF.Round(point.Y),1.7f,2),s.Meter);
            else g.DrawLines(p,points);
        }
        else for(int i=0;i<2;i++)
        {
            float x=4+62*i, v=bars[Meter.Bands+i];
            if(amber)
            {
                for(int j=0;j<=16;j++)
                {
                    float a=(j-8)*.121f;
                    c.Line(x+29+26*MathF.Sin(a),30-26*MathF.Cos(a),x+29+29*MathF.Sin(a),30-29*MathF.Cos(a),j>13?s.Peak:s.Meter);
                }
                float angle=(v-.5f)*1.94f;
                c.Line(x+29,20,x+29+25*MathF.Sin(angle),30-25*MathF.Cos(angle),s.Peak,1.4f);
            }
            else for(int j=0;j<19;j++)
                c.Fill(R(x+j*3,3,2.2f,12),j>=v*19?ghost:j>15?s.Peak:s.Meter);
        }
        g.Restore(save);
    }

    // The play of colors on the edge of a disc, faint at both ends.
    private static readonly Color[] Glint =
        [Color.FromArgb(70,176,190,240), Color.FromArgb(150,166,226,240), Color.FromArgb(190,244,244,236),
         Color.FromArgb(150,250,226,176), Color.FromArgb(70,244,190,208)];
    private void Medium(Canvas c,RectangleF r,Bitmap cover)
    {
        var g=c.G;
        var save=g.Save();
        g.SetClip(r,CombineMode.Intersect);
        g.TranslateTransform(r.X,r.Y);
        g.ScaleTransform(r.Width/96,r.Height/96);

        float angle=motionTime%32000*360/32000f;
        bool tape=skin.Id is "tape" or "studio" or "arcade" or "stride";
        float scale=94f/Math.Max(cover.Width,cover.Height);
        void Print()
        {
            float w=cover.Width*scale,h=cover.Height*scale;
            c.Image(cover,R((96-w)/2,(96-h)/2,w,h));
        }
        if(skin.Id is "ipod" or "itunes")
            Print();
        else if(skin.Id=="diner")
        {
            // Grooves and label turn underneath stationary highlights.
            c.Dot(R(1,1,94,94),Skin.Hex("17121a"));
            using var groove=new Pen(Skin.Hex("42373c"),.7f);
            for(int i=4;i<26;i+=2) g.DrawEllipse(groove,In(R(0,0,96,96),i));
            using var glint=new SolidBrush(A(Color.White,38));
            g.FillPie(glint,3,3,90,90,-65,22);
            g.FillPie(glint,3,3,90,90,115,22);
            c.Dot(R(24,24,48,48),Skin.Hex("ffc652"));
            var label=g.Save();
            using var cut=new GraphicsPath();
            cut.AddEllipse(26,26,44,44);
            g.SetClip(cut,CombineMode.Intersect);
            g.TranslateTransform(48,48);
            g.RotateTransform(angle);
            c.Image(cover,R(-22,-22,44,44));
            g.Restore(label);
            c.Dot(R(44,44,8,8),Color.Ivory);
            c.Dot(R(46,46,4,4),Color.Black);
            c.Dot(R(80,4,13,13),Color.DimGray);
            c.Dot(R(82,6,9,9),Color.Silver);
            c.Line(86,10,86,54,Color.DimGray,4);
            c.Line(86,10,86,54,Color.White,1.5f);
            c.Line(86,54,75,68,Color.DimGray,4);
            c.Line(86,54,75,68,Color.White,1.5f);
            c.Line(77,65,70,74,Skin.Hex("b8182b"),6);
        }
        else if(tape)
        {
            Print();
            c.Fill(R(3,64,90,29),A(Color.Black,205));
            c.Fill(R(30,72,36,12),skin.Edge);
            for(int i=0;i<2;i++)
            {
                int x=18+i*60;
                c.Dot(R(x-11,67,22,22),skin.Panel);
                c.Dot(R(x-8,70,16,16),Color.Black);
                for(int j=0;j<6;j++)
                {
                    float a=(angle*5+j*60)*MathF.PI/180;
                    c.Dot(R(x-1.7f+6*MathF.Cos(a),76.3f+6*MathF.Sin(a),3.4f,3.4f),skin.Panel);
                }
            }
        }
        else
        {
            c.Dot(R(1,2,95,94),A(Color.Black,95));
            c.Dot(R(1,1,94,94),Color.Silver);
            using var ring=new GraphicsPath();
            ring.AddEllipse(4,4,88,88);
            var label=g.Save();
            g.SetClip(ring,CombineMode.Intersect);
            g.TranslateTransform(48,48); g.RotateTransform(angle); g.TranslateTransform(-48,-48);
            Print();
            g.Restore(label);
            // The light stays where it is while the disc turns below it.
            for(int i=0;i<10;i++)
            {
                float at=-62+180*(i/5)+i%5*7;
                using var sheen=new SolidBrush(A(Color.White,i%5==2?34:i%5%4==0?10:22));
                g.FillPie(sheen,4,4,88,88,at,7);
                using var pen=new Pen(Glint[i%5],2.6f);
                g.DrawArc(pen,2.5f,2.5f,91,91,at,7.5f);
            }
            c.Dot(R(40,40,16,16),A(Color.Silver,214));
            c.Dot(R(43,43,10,10),skin.MeterBase);
        }
        g.Restore(save);
    }
}
