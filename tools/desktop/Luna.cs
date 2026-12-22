using System.Drawing.Drawing2D;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

// Optional, user-supplied Windows XP Blue / NormalSize resources. The standard
// package uses the built-in skin and needs no Windows theme services.
internal sealed class Luna
{
    private static readonly Lazy<Luna?> local=new(Load);
    internal static Luna? For(Skin s)=>s.Id=="luna"?local.Value:null;
    private readonly Dictionary<string,Bitmap> parts=new();

    private static readonly int[] icons=[225,237,4,227,19,239,16,18,38,225,240,22,15,4];
    internal void Icon(Canvas c,int index,RectangleF box)
    {
        int size=box.Width<=16?16:32;
        c.Image(parts[$"shell{size}_{icons[index]}"],box);
    }

    private static Luna? Load()
    {
        var root=Path.Combine(AppContext.BaseDirectory,"LunaXP");
        if(!Directory.Exists(root)) return null;
        var skin=new Luna();
        try
        {
            foreach(string key in ("FRAMECAPTION FRAMEBOTTOM FRAMELEFT FRAMERIGHT BUTTON TABITEM CAPTIONBUTTON "+
                "CLOSEBUTTON CLOSEGLYPH9 MINIMIZEGLYPH9 MAXIMIZEGLYPH9 RESTOREGLYPH9 bliss").Split(' '))
            {
                string file=key=="bliss"?"bliss.jpg":"BITMAP_BLUE_"+key+"_BMP.bmp";
                using var original=new Bitmap(Path.Combine(root,file));
                if(original.Width>4096 || original.Height>4096 || original.Width<5 || original.Height<9)
                    throw new InvalidDataException(file);
                var copy=new Bitmap(original);
                skin.parts.Add(key,copy);
                if(key!="bliss") copy.MakeTransparent(Color.Magenta);
                else skin.parts.Add("soft",new Bitmap(copy,256,192));
            }
            foreach(int size in new[]{16,32})
            foreach(int id in icons.Distinct())
            {
                var name=$"shell{size}_{id}";
                using var file=new Bitmap(Path.Combine(root,name+".png"));
                skin.parts.Add(name,new Bitmap(file));
            }
            return skin;
        }
        catch(Exception ex) when(ex is IOException or ArgumentException or UnauthorizedAccessException or
                                   OutOfMemoryException or InvalidDataException or System.Runtime.InteropServices.ExternalException)
        {
            foreach(var image in skin.parts.Values) image.Dispose();
            return null;
        }
    }

    // Preserve the corner pixels and stretch only the bands defined by SizingMargins.
    private void Slice(Canvas c,string key,RectangleF r,int frames,int state,int l,int t,int right,int bottom)
    {
        Bitmap b=parts[key];
        int w=b.Width,h=b.Height/frames;
        int a=Math.Min(l,(int)r.Width/2), d=Math.Min(right,(int)r.Width-a);
        int u=Math.Min(t,(int)r.Height/2), v=Math.Min(bottom,(int)r.Height-u);
        Span<int> sx=stackalloc int[]{0,l,w-right,w}, sy=stackalloc int[]{0,t,h-bottom,h};
        Span<float> x=stackalloc float[]{r.Left,r.Left+a,r.Right-d,r.Right};
        Span<float> y=stackalloc float[]{r.Top,r.Top+u,r.Bottom-v,r.Bottom};
        // In device pixels adjacent patches have a single shared integer edge.
        var saved=c.G.Save();
        using var transform=c.G.Transform;
        var m=transform.Elements;
        for(int i=0;i<4;i++)
        {
            x[i]=MathF.Round(x[i]*m[0]+m[4]);
            y[i]=MathF.Round(y[i]*m[3]+m[5]);
        }
        c.G.ResetTransform();
        c.G.SmoothingMode=SmoothingMode.None;
        c.G.InterpolationMode=InterpolationMode.NearestNeighbor;
        c.G.PixelOffsetMode=PixelOffsetMode.Half;
        for(int i=0;i<3;i++)
            for(int j=0;j<3;j++)
                if(x[i+1]>x[i] && y[j+1]>y[j])
                    c.G.DrawImage(b,new Rectangle((int)x[i],(int)y[j],(int)(x[i+1]-x[i]),(int)(y[j+1]-y[j])),
                        sx[i],state*h+sy[j],sx[i+1]-sx[i],sy[j+1]-sy[j],GraphicsUnit.Pixel);
        c.G.Restore(saved);
    }

    internal void Caption(Canvas c,float width,float h)
    {
        c.Fill(R(0,0,width,h),Skin.Hex("ece9d8"));
        Slice(c,"FRAMECAPTION",R(0,0,width,h),2,0,28,9,35,17);
        Icon(c,0,R(7,6,h-12,h-12));
    }

    internal void Frame(Canvas c,float w,float h,float bar)
    {
        Slice(c,"FRAMELEFT",R(0,bar,5,h-bar-5),2,0,2,0,2,0);
        Slice(c,"FRAMERIGHT",R(w-5,bar,5,h-bar-5),2,0,2,0,2,0);
        Slice(c,"FRAMEBOTTOM",R(0,h-5,w,5),2,0,5,2,5,2);
    }

    internal void Window(Canvas c,string key,RectangleF hit,bool large)
    {
        int state=c.Held(key)?2:c.Over(key)?1:0;
        float x=MathF.Round(hit.X+hit.Width/2),y=MathF.Round(hit.Y+hit.Height/2);
        var box=R(x-11,y-11,23,23);
        Slice(c,key=="x"?"CLOSEBUTTON":"CAPTIONBUTTON",box,8,state,5,5,5,5);
        var glyph=parts[(key=="x"?"CLOSE":key=="_"?"MINIMIZE":large?"RESTORE":"MAXIMIZE")+"GLYPH9"];
        c.Image(glyph,R(x-5,y-5+(state==2?1:0),11,11),R(0,state*9,9,9),true);
    }

    internal void Button(Canvas c,RectangleF r,bool on,bool hot,bool enabled=true)
        =>Slice(c,"BUTTON",r,5,!enabled?3:on?2:hot?1:0,8,9,8,9);
    internal void Tab(Canvas c,RectangleF r,bool on,bool hot)
        =>Slice(c,"TABITEM",R(r.X,r.Y+(on?0:3),r.Width,r.Height-(on?0:3)),5,on?2:hot?1:0,6,6,6,6);

    internal void Bliss(Canvas c,RectangleF target,float start=0,float height=1)
    {
        var b=parts[c.Skin.Blur?"soft":"bliss"];
        float h=b.Height*height,w=b.Width;
        float factor=Math.Max(target.Width/w,target.Height/h);
        float sw=target.Width/factor,sh=target.Height/factor;
        c.Image(b,target,R((w-sw)/2,start*b.Height+(h-sh)/2,sw,sh));
    }
}
