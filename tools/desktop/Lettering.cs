using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;

namespace DsiMusic.Desktop;

internal sealed partial class Typefaces
{
    // Native UF12 cells, indexed by Unicode scalar. Keep the mask independent of
    // ink and DPI. Only the visible portion of a long tag enters the run cache.
    private sealed record Cell(int Width, byte[] Mask);
    private sealed class Atlas(int height)
    {
        private readonly Dictionary<int,Cell> cells = new();
        private readonly byte[] data = Load(height);
        private static byte[] Load(int h)
        {
            using var stream = typeof(Atlas).Assembly.GetManifestResourceStream("UF12."+h)!;
            var buffer = new byte[stream.Length];
            stream.ReadExactly(buffer);
            if (!buffer.AsSpan(0,4).SequenceEqual("UF12"u8) || BitConverter.ToInt32(buffer,8)!=h)
                throw new InvalidDataException("UF12");
            return buffer;
        }
        internal int Find(int cp)
        {
            int a=0,b=BitConverter.ToInt32(data,4)-1, start=BitConverter.ToInt32(data,12);
            while(a<=b)
            {
                int i=(a+b)/2, n=BitConverter.ToUInt16(data,start+i*2);
                if(n==cp) return i;
                if(n<cp) a=i+1; else b=i-1;
            }
            return -1;
        }
        internal Cell Get(int cp)
        {
            if(cells.TryGetValue(cp,out var cell)) return cell;
            int i=Find(cp);
            var mask=new byte[height*16];
            int width=height;
            if(i>=0)
            {
                width=data[BitConverter.ToInt32(data,16)+i];
                int offset=BitConverter.ToInt32(data,20)+i*2*height;
                for(int y=0;y<height;y++)
                {
                    int bits=BitConverter.ToUInt16(data,offset+2*y);
                    for(int x=0;x<16;x++) if((bits & (32768>>x))!=0) mask[y*16+x]=255;
                }
            }
            else if(cp is not (0xfe0f or 0x200d))
            {
                using var bitmap=new Bitmap(16,height);
                using var graphics=Graphics.FromImage(bitmap);
                using var font=new Font("Segoe UI Symbol",height-2,GraphicsUnit.Pixel);
                graphics.TextRenderingHint=System.Drawing.Text.TextRenderingHint.AntiAliasGridFit;
                graphics.DrawString(char.ConvertFromUtf32(cp),font,Brushes.White,0,-1,StringFormat.GenericTypographic);
                for(int y=0;y<height;y++)
                    for(int x=0;x<16;x++) mask[y*16+x]=bitmap.GetPixel(x,y).A;
            }
            else width=0;
            if(cp is >=48 and <=57)
            {
                int advance=height==12?7:9;
                int offset=(advance-width)/2;
                if(offset>0)
                    for(int y=0;y<height;y++)
                    {
                        Array.Copy(mask,16*y,mask,16*y+offset,width);
                        Array.Clear(mask,16*y,offset);
                    }
                width=advance;
            }
            if(cells.Count>=24000) cells.Clear();
            return cells[cp]=new(width,mask);
        }
    }

    private readonly Atlas small=new(12), large=new(16);
    internal bool Has(int cp,bool big=false) => (big?large:small).Find(cp)>=0;
    private static int Height(float size)=> size>=15?16:12;
    private static float Ratio(float size)=>size is >=11 and <15?1:size/Height(size);
    private Atlas Face(float size)=> Height(size)==12?small:large;
    private readonly record struct Run(string Text,int Height,bool Bold,Color Ink);
    private readonly Dictionary<Run,Bitmap> lines=new();
    private void ClearRuns()
    {
        foreach(var image in lines.Values) image.Dispose();
        lines.Clear();
    }

    internal ThemeBank? Bank { get; set; }
    private readonly Dictionary<string,bool> installed=new();
    internal bool Installed(string family)
    {
        if(installed.TryGetValue(family,out bool known)) return known;
        using var font=new Font(family,12,GraphicsUnit.Pixel);
        return installed[family]=font.FontFamily.GetName(1033)==family;
    }
    private Bitmap? measureSurface;
    private Graphics? metrics;

    internal static string Family(string id, string text, string family="Malgun Gothic")
    {
        // Some Windows fallback fonts have embedded bitmap strikes for Hangul.
        if (text.AsSpan().IndexOfAnyInRange('가','힣')>=0) return "Malgun Gothic";
        if (family!="Malgun Gothic") return family;
        return id switch { "luna" or "classicamp"=>"Tahoma", "diner"=>"Trebuchet MS", _=>"Segoe UI" };
    }

    // Use the same outlines for line breaks, edit selection, and lyric progress
    // as Canvas.Text. Measuring in DS cells in sharp mode offsets the caret.
    private float NativeWidth(string text, float size, bool bold, float limit, out int count)
    {
        count=0;
        if (text.Length==0 || limit<=0) return 0;
        if (metrics==null)
        {
            measureSurface=new Bitmap(1,1);
            metrics=Graphics.FromImage(measureSurface);
            metrics.TextRenderingHint=System.Drawing.Text.TextRenderingHint.AntiAlias;
        }
        using var style=new StringFormat(StringFormat.GenericTypographic)
        {
            FormatFlags=StringFormatFlags.NoWrap | StringFormatFlags.MeasureTrailingSpaces,
            Trimming=StringTrimming.Character
        };
        var face=Get(size,bold,Family(Bank!.Current.Id,text));
        return metrics.MeasureString(text,face,new SizeF(limit,128),style,out count,out _).Width;
    }

    internal int Fit(string text,float size,bool bold,float limit)
    {
        if (Bank?.Blur==false)
        {
            NativeWidth(text,size,bold,limit,out int fit);
            return fit;
        }
        var face=Face(size);
        int w=bold && Height(size)==16?1:0,n=0;
        foreach(var r in text.EnumerateRunes())
        {
            w+=face.Get(r.Value).Width;
            if(w*Ratio(size)>limit) break;
            n+=r.Utf16SequenceLength;
        }
        return n;
    }
    internal float Measure(string text,float size,bool bold)
    {
        if (Bank?.Blur==false) return NativeWidth(text,size,bold,1000000,out _);
        int w=bold && Height(size)==16?1:0;
        foreach(var r in text.EnumerateRunes()) w+=Face(size).Get(r.Value).Width;
        return w*Ratio(size);
    }
    internal string Trim(string text,float size,bool bold,float limit)
    {
        if(Fit(text,size,bold,limit)==text.Length) return text;
        float rest=limit-Measure("…",size,false);
        return rest<0?"":text[..Fit(text,size,bold,rest)]+"…";
    }
    private Bitmap Raster(Run key,int width)
    {
        if(lines.TryGetValue(key,out var image)) return image;
        if(lines.Count>=1536)
        {
            foreach(var old in lines.Keys.Take(384).ToArray())
            {
                lines[old].Dispose();
                lines.Remove(old);
            }
        }
        int stride=width+2,h=key.Height,x=1;
        var pixels=new int[stride*(h+2)];
        int rgb=key.Ink.ToArgb() & 0xffffff;
        foreach(var rune in key.Text.EnumerateRunes())
        {
            var cell=Face(h).Get(rune.Value);
            for(int y=0;y<h;y++)
                for(int j=0;j<cell.Width && j<16;j++)
                {
                    int a=cell.Mask[y*16+j]*key.Ink.A/255;
                    if(a==0) continue;
                    int p=(y+1)*stride+x+j;
                    pixels[p]=rgb|(a<<24);
                    if(key.Bold) pixels[p+1]=rgb|(a*3/5<<24);
                }
            x+=cell.Width;
        }
        image=new Bitmap(stride,h+2,PixelFormat.Format32bppArgb);
        var locked=image.LockBits(new Rectangle(0,0,stride,h+2),ImageLockMode.WriteOnly,image.PixelFormat);
        Marshal.Copy(pixels,0,locked.Scan0,pixels.Length);
        image.UnlockBits(locked);
        return lines[key]=image;
    }
    internal void Print(Graphics g,string text,RectangleF box,Color ink,float size,bool bold,StringAlignment align,float scale)
    {
        text=Trim(text,size,bold,box.Width);
        if(text.Length==0) return;
        float ratio=Ratio(size),w=Measure(text,size,bold);
        int h=Height(size);
        var bmp=Raster(new(text,h,bold && h==16,ink),(int)Math.Round(w/ratio));
        float x=box.X+(box.Width-w)*(align==StringAlignment.Center?.5f:align==StringAlignment.Far?1:0);
        float y=box.Y+(box.Height-h*ratio)/2;
        var state=g.Save();
        g.SetClip(box,System.Drawing.Drawing2D.CombineMode.Intersect);
        g.InterpolationMode=System.Drawing.Drawing2D.InterpolationMode.HighQualityBilinear;
        g.DrawImage(bmp,MathF.Round(x*scale)/scale-ratio,MathF.Round(y*scale)/scale-ratio,bmp.Width*ratio,bmp.Height*ratio);
        g.Restore(state);
    }
}
