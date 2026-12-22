using System.Buffers.Binary;
using System.Drawing.Imaging;
using System.IO.Compression;
using System.Media;
using System.Runtime.InteropServices;
using System.Text;

namespace DsiMusic.Desktop;

internal sealed class ThemeBank : IDisposable
{
    private readonly ZipArchive zip;
    private readonly SoundPlayer chime = new();
    internal readonly Skin[] Skins;
    internal readonly Icon Icon;
    public Skin Current { get; private set; }
    private long lastCue;
    private bool blur = true;
    internal bool Blur
    {
        get => blur;
        set
        {
            if (blur == value) return;
            blur = value;
            foreach (var skin in Skins) skin.ReleaseDetail();
        }
    }

    public ThemeBank()
    {
        var source = typeof(ThemeBank).Assembly;
        using var icon = source.GetManifestResourceStream("DSiMusic.Icon")!;
        Icon = new Icon(icon);
        zip = new ZipArchive(source.GetManifestResourceStream("DSiMusic.Packs")!, ZipArchiveMode.Read);
        Skins = Encoding.ASCII.GetString(Read("index")).Split('\n')
            .Select(id => new Skin(this, id)).ToArray();
        Current = Skins[0];
    }

    internal byte[] Read(string entry)
    {
        var resource = zip.GetEntry(entry) ?? throw new InvalidDataException("Missing theme resource " + entry);
        byte[] bytes = new byte[checked((int)resource.Length)];
        using var encoded = resource.Open();
        encoded.ReadExactly(bytes);
        return bytes;
    }

    public void Set(string id)
    {
        Skin skin = Skins.FirstOrDefault(s => s.Id == id) ?? Skins[0];
        if (Current != skin) Current.Unload();
        Current = skin;
    }

    public void Cue(string action)
    {
        long now = Environment.TickCount64;
        if (action == "move" && now - lastCue < 75) return;
        try
        {
            chime.Stop();
            chime.Stream?.Dispose();
            chime.Stream = new MemoryStream(Read($"{Current.Id}.{action}.wav"), false);
            chime.Load();
            chime.Play();
            lastCue = now;
        }
        catch (Exception e) when (e is InvalidOperationException or TimeoutException or IOException) { }
    }

    public void Dispose()
    {
        chime.Stop();
        chime.Stream?.Dispose();
        chime.Dispose();
        foreach (var skin in Skins) skin.Dispose();
        zip.Dispose();
        Icon.Dispose();
    }
}

// Read the original DS sprite table. No screenshots, host palette substitutions or
// fonts baked into the controls. Only the active pack needs full-sized chrome.
internal sealed partial class Skin : IDisposable
{
    public readonly string Id, Name;
    private readonly Bitmap original;
    private Bitmap? detail;
    internal Bitmap ControlLayer => art.TryGetValue("layer",out var layer) ? layer : art["layer"] = new Bitmap(258,194);
    public bool Blur => bank.Blur;
    public Bitmap Cover => Blur ? original : detail ??= Png("hd.art_note");
    public readonly Color Background, Panel, Ink, Accent, Subtle, Button, Pressed, Tab, ActiveTab, Select,
                          Line, Bar, Meter, Peak, MeterBase, Glow, Edge;
    public readonly bool Dark;
    private readonly ThemeBank bank;
    private readonly Dictionary<string, Bitmap> art = new();
    private byte[]? data;

    public Skin(ThemeBank bank, string id)
    {
        this.bank = bank;
        Id = id;
        var ini = Encoding.UTF8.GetString(bank.Read(id + ".ini")).Split('\n')
            .Where(line => line.Contains('=')).Select(row => row.Trim().Split('=', 2))
            .ToDictionary(pair => pair[0], pair => pair[1]);
        Name = ini["name"];
        Color Get(string key, string fallback = "") => Hex(ini.GetValueOrDefault(key, fallback));
        Background = Get("bg"); Panel = Get("panel"); Ink = Get("text"); Accent = Get("hilite");
        Dark = Background.GetBrightness() < .45f;
        Subtle = Blend(Get("sub"), Ink, .25);
        Line = Get("line"); Bar = Get("bar_text"); Button = Get("btn_text"); Pressed = Get("btn_on_text");
        Tab = Get("tab_text"); ActiveTab = Get("tab_on_text"); Select = Get("sel_text");
        MeterBase = Get("scope_bg", "0a121e"); Meter = Get("scope_bar", "45c9ff"); Peak = Get("scope_peak", "ffb54d");
        Glow = Get("scroll");
        Edge = Blend(Line, Dark ? Color.White : Ink, .26);
        data = bank.Read(id + ".sleeve");
        original = Read("art_note");
        data = null;
    }

    public static Color Blend(Color a, Color b, double t)
    {
        t = Math.Clamp(t, 0, 1);
        return Color.FromArgb((int)Math.Round(a.R + (b.R - a.R) * t),
                              (int)Math.Round(a.G + (b.G - a.G) * t),
                              (int)Math.Round(a.B + (b.B - a.B) * t));
    }
    public static Color Hex(string rgb) => Color.FromArgb(Convert.ToInt32(rgb, 16) | unchecked((int)0xff000000));
    public Bitmap this[string key] => key == "art_note" ? Cover :
        art.TryGetValue(key, out var cached) ? cached : art[key] = Read(key);

    private Bitmap Png(string key)
    {
        using var stream = new MemoryStream(bank.Read(Id + "." + key));
        using var png = new Bitmap(stream);
        return new Bitmap(png);
    }

    // Only substitute complete images here. DPAK slices and strip pitches
    // still use the original DS coordinate system.
    internal Bitmap Surface(string name)
    {
        if (Blur) return this[name];
        if (name is "art_note" or "cover_note") return Cover;
        if (name == "cover_folder") name = "art_folder";
        if (name is not ("art_folder" or "tab_on" or "tab_off" or "top_now" or "bot_play" or "bot_flow" or "icon_play" or "icon_pause")
            && !name.StartsWith("seg") && !name.StartsWith("btn") && !name.StartsWith("pill"))
            return this[name];
        string key = "hd." + name;
        return art.TryGetValue(key, out var cached) ? cached : art[key] = Png(key);
    }

    // Join integer source pixels in a single atlas cell before filtering.
    // Separate DrawImage calls leave fractional coverage seams at both caps.
    internal Bitmap KeyFace(string name,int width)
    {
        var source=Surface(name);
        int scale = source.Height / this[name].Height;
        int cap=Math.Min(source.Height*2/5,(source.Width-1)/2);
        if(width<2*cap+4*scale || width==source.Width) return source;
        width=Math.Min(512*scale,(width+1)&~1);
        string key=name+"."+width;
        if(art.TryGetValue(key,out var cached)) return cached;
        var result=new Bitmap(width,source.Height);
        using var g=Graphics.FromImage(result);
        g.InterpolationMode=System.Drawing.Drawing2D.InterpolationMode.NearestNeighbor;
        g.PixelOffsetMode=System.Drawing.Drawing2D.PixelOffsetMode.Half;
        void Slice(int from,int span,int to,int size) =>
            g.DrawImage(source,new Rectangle(to,0,size,source.Height),from,0,span,source.Height,GraphicsUnit.Pixel);
        Slice(0,cap,0,cap);
        Slice(cap,source.Width-2*cap,cap,width-2*cap);
        Slice(source.Width-cap,cap,width-cap,cap);
        return art[key]=result;
    }

    // Preserve the bottom six rows at the foot of a tall navigation key.
    // They contain the little indicator on Orbit, Folder, Studio and Soda.
    internal const int Foot=6;
    internal Bitmap Navigation(bool selected)
    {
        string key=selected?"nav_on":"nav_off";
        if(art.TryGetValue(key,out var cached)) return cached;
        var source=Surface(selected?"btn4_on":"btn4_off");
        int scale=source.Height/32, foot=Foot*scale, top=8*scale;
        var result=new Bitmap(source.Width,80*scale);
        int body=source.Height-foot;
        for(int y=0;y<result.Height;y++)
        {
            int row=y>=result.Height-foot?y-result.Height+source.Height:
                y<top?y:top+(y-top)*(body-top)/(result.Height-foot-top);
            for(int x=0;x<source.Width;x++) result.SetPixel(x,y,source.GetPixel(x,row));
        }
        return art[key]=result;
    }

    internal Bitmap Strip(string name,int width)
    {
        var src=this[name];
        int pitch=Id switch { "studio" or "orbit" or "classicamp"=>6, "arcade" or "metro" or "matrix"=>8, _=>1 };
        int span=(src.Width-16)/pitch*pitch;
        int length=span;
        while(length<width) length*=2;
        string key=name+"."+length;
        if(art.TryGetValue(key,out var cached)) return cached;
        var result=new Bitmap(length,src.Height);
        using var g=Graphics.FromImage(result);
        g.InterpolationMode=System.Drawing.Drawing2D.InterpolationMode.NearestNeighbor;
        g.PixelOffsetMode=System.Drawing.Drawing2D.PixelOffsetMode.Half;
        for(int x=0;x<length;x+=span)
            g.DrawImage(src,new Rectangle(x,0,span,src.Height),pitch==1?8:pitch,0,span,src.Height,GraphicsUnit.Pixel);
        return art[key]=result;
    }

    internal Bitmap TabFace(bool active,bool hover=false)
    {
        if (!Blur && !hover) return Surface(active ? "tab_on" : "tab_off");
        if(active && !hover) return this["tab_on"];
        string key=$"tab.{active}.{hover}";
        if(art.TryGetValue(key,out var cached)) return cached;
        var mask=Surface("tab_on");
        var source=active ? mask : Blur ? this["bot_play"] : Surface("tab_off");
        var tab=new Bitmap(mask.Width,mask.Height);
        for(int y=0;y<tab.Height;y++)
        for(int x=0;x<tab.Width;x++)
        {
            var p=source.GetPixel(x,y);
            tab.SetPixel(x,y,Color.FromArgb(mask.GetPixel(x,y).A,hover?Blend(p,Glow,.16):p));
        }
        return art[key]=tab;
    }

    internal Bitmap Shadow(int index)
    {
        string key="shadow"+index;
        if(art.TryGetValue(key,out var cached)) return cached;
        return art[key]=Png(key);
    }

    internal Bitmap TransportFace(int index,bool down,bool dim=false,bool hot=false)
    {
        string key=$"key{index}.{(down?1:0)}";
        string tag=key+(dim?".dim":hot?".hot":"");
        if(art.TryGetValue(tag,out var cached)) return cached;
        var face=Png(Blur ? key : "hd."+key);
        if(dim || hot)
            for(int y=0;y<face.Height;y++)
            for(int x=0;x<face.Width;x++)
            {
                Color p=face.GetPixel(x,y);
                face.SetPixel(x,y,Color.FromArgb(p.A,Blend(p,dim?Panel:Color.White,dim?.55:.12)));
            }
        return art[tag]=face;
    }

    private Bitmap Read(string key)
    {
        byte[] raw = data ??= bank.Read(Id + ".pak");
        int U16(int at) => BinaryPrimitives.ReadUInt16LittleEndian(raw.AsSpan(at, 2));
        int I32(int at) => BinaryPrimitives.ReadInt32LittleEndian(raw.AsSpan(at, 4));
        if (!raw.AsSpan(0, 4).SequenceEqual("DPAK"u8)) throw new InvalidDataException();
        for (int i = 0; i < I32(4); i++)
        {
            int entry = 8 + 40 * i;
            if (Encoding.ASCII.GetString(raw, entry, 24).TrimEnd('\0') != key) continue;
            int w = U16(entry + 28), h = U16(entry + 30), pos = I32(entry + 36);
            if (w > 256 || h > 192) throw new InvalidDataException("Sprite dimensions");
            bool alpha = raw[entry + 32] != 0;
            if(key=="bot_play") bank.Read(Id+".plate").CopyTo(raw,pos+74*w*2);
            // These two carry an ornament where the PC writes the volume. The
            // middle of the same rows is plain: repeat it over both ends.
            if(key=="bot_play" && Id is ("pop" or "studio"))
                for(int y=140;y<151;y++)
                for(int x=0;x<w;x++)
                    if(x is < 90 or > 165) raw.AsSpan(pos+(y*w+90+x%76)*2,2).CopyTo(raw.AsSpan(pos+(y*w+x)*2));
            int[] decoded = new int[w * h];
            static int Byte(int v) => (v & 31) * 255 / 31;
            bool cap=key.StartsWith("btn4") || key.StartsWith("seg") || key.StartsWith("pill") ||
                     key.StartsWith("row_sel") || key=="tab_on";
            for (int p = 0; p < decoded.Length; p++)
            {
                int pixel = U16(pos + p * 2);
                int a = alpha ? raw[pos + decoded.Length * 2 + p] : 255;
                if(cap)
                {
                    int dx=Math.Min(p%w,w-1-p%w), dy=Math.Min(p/w,h-1-p/w);
                    if(dx<3 && dy<3)
                    {
                        double r=3.2;
                        double d=Math.Sqrt(Math.Pow(Math.Max(0,r-dx-.5),2)+Math.Pow(Math.Max(0,r-dy-.5),2));
                        a=Math.Min(a,(int)(255*Math.Clamp(r+.5-d,0,1)));
                    }
                }
                decoded[p] = (a << 24) | (Byte(pixel) << 16) | (Byte(pixel >> 5) << 8) | Byte(pixel >> 10);
            }
            var image = new Bitmap(w, h, PixelFormat.Format32bppArgb);
            var target = image.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
            try { Marshal.Copy(decoded, 0, target.Scan0, decoded.Length); }
            finally { image.UnlockBits(target); }
            return image;
        }
        throw new InvalidDataException($"Missing {key} in {Id}");
    }
    public void Unload()
    {
        foreach (var image in art.Values) image.Dispose();
        art.Clear();
        data = null;
    }
    internal void ReleaseDetail()
    {
        Unload();
        detail?.Dispose();
        detail = null;
    }
    public void Dispose() { ReleaseDetail(); original.Dispose(); }
}
