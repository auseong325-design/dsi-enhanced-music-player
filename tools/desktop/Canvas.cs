using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Drawing.Text;

namespace DsiMusic.Desktop;

internal readonly record struct Hotspot(string Key, string Label, RectangleF Area, Action Activate,
    Action<double>? Slide = null, Action? Double = null);

internal sealed partial class Typefaces : IDisposable
{
    private readonly Dictionary<(float, bool, string), Font> fonts = new();
    public Font Get(float size, bool bold = false, string family = "Malgun Gothic")
    {
        size = MathF.Round(size * 4) / 4;
        if (fonts.Count >= 192) { foreach (var old in fonts.Values) old.Dispose(); fonts.Clear(); }
        var key = (size, bold, family);
        return fonts.TryGetValue(key, out var font) ? font : fonts[key] =
            new Font(family, size, bold ? FontStyle.Bold : FontStyle.Regular, GraphicsUnit.Pixel);
    }
    public void Dispose()
    {
        foreach (var f in fonts.Values) f.Dispose();
        ClearRuns();
        metrics?.Dispose();
        measureSurface?.Dispose();
    }
}

// One paint pass also builds the hit map. Music, USB, Wi-Fi, transfer and
// settings controls all use the same scale, pointer and keyboard focus rules.
internal sealed class Canvas
{
    public readonly Graphics G;
    public readonly Skin Skin;
    public readonly List<Hotspot> Hits = new();
    private readonly Typefaces faces;
    private readonly string? hover, down, focus;
    private readonly float scale;
    public Canvas(Graphics g, Skin skin, Typefaces fonts, float zoom, string? hover, string? down, string? focus)
    {
        G = g; Skin = skin; faces = fonts; this.hover = hover; this.down = down; this.focus = focus;
        scale = zoom;
        G.ScaleTransform(zoom, zoom);
        G.TextRenderingHint = TextRenderingHint.AntiAlias;
        G.SmoothingMode = SmoothingMode.AntiAlias;
        G.PixelOffsetMode = PixelOffsetMode.Half;
    }

    public static RectangleF R(float x, float y, float w, float h) => new(x, y, w, h);
    public static RectangleF In(RectangleF r, float by) => RectangleF.Inflate(r, -by, -by);
    public static Color A(Color color, int alpha) => Color.FromArgb(alpha, color);
    public static Color Mix(Color a, Color b, double amount) => Desktop.Skin.Blend(a, b, amount);
    public bool Over(string key) => hover == key;
    public bool Held(string key) => down == key && (hover == key || hover == null);
    public void Fill(RectangleF r, Color color)
    {
        if (r.Width <= 0 || r.Height <= 0) return;
        using var b = new SolidBrush(color);
        G.FillRectangle(b, r);
    }
    public void Frame(RectangleF r, Color color, float width = 1)
    {
        using var p = new Pen(color, width);
        G.DrawRectangle(p, r.X + .5f, r.Y + .5f, r.Width - 1, r.Height - 1);
    }
    public void Line(float x, float y, float x2, float y2, Color color, float width = 1)
    {
        using var p = new Pen(color, width);
        G.DrawLine(p, x, y, x2, y2);
    }
    public void Dot(RectangleF r, Color color)
    {
        using var b = new SolidBrush(color);
        G.FillEllipse(b, r);
    }
    public void Grad(RectangleF r, Color top, Color bottom, bool horizontal = false)
    {
        if (r.Width <= 0 || r.Height <= 0) return;
        using var b = new LinearGradientBrush(r, top, bottom, horizontal ? 0f : 90f);
        G.FillRectangle(b, r);
    }
    public void Text(string label, RectangleF r, Color ink, float size = 14, bool bold = false,
                     StringAlignment align = StringAlignment.Near, string family = "Malgun Gothic")
    {
        if (r.Width <= 0 || r.Height <= 0 || label.Length == 0) return;
        if (!Skin.Blur)
        {
            // Use native outlines at monitor resolution, including fallback for Hangul.
            string font=Typefaces.Family(Skin.Id,label,family);
            using var style=new StringFormat(StringFormat.GenericTypographic)
            {
                FormatFlags=StringFormatFlags.NoWrap | StringFormatFlags.MeasureTrailingSpaces, Alignment=align, LineAlignment=StringAlignment.Center,
                Trimming=StringTrimming.EllipsisCharacter
            };
            using var brush=new SolidBrush(ink);
            G.DrawString(label,faces.Get(Math.Min(size,r.Height*.84f),bold,font),brush,r,style);
            return;
        }
        faces.Print(G,label,r,ink,size,bold,align,scale);
    }
    public void Mid(string label, RectangleF r, Color ink, float size = 14, bool bold = false, string font = "Malgun Gothic")
        => Text(label, r, ink, size, bold, StringAlignment.Center, font);
    public void Right(string label, RectangleF r, Color ink, float size = 14, bool bold = false, string font = "Malgun Gothic")
        => Text(label, r, ink, size, bold, StringAlignment.Far, font);
    internal InterpolationMode Filter => Skin.Blur ? InterpolationMode.HighQualityBilinear : InterpolationMode.HighQualityBicubic;
    public void Image(Bitmap source, RectangleF dest, RectangleF? from = null, bool pixel = false)
    {
        if (dest.Width <= 0 || dest.Height <= 0) return;
        var src = from ?? R(0, 0, source.Width, source.Height);
        G.InterpolationMode = pixel ? InterpolationMode.NearestNeighbor : Filter;
        G.DrawImage(source, dest, src, GraphicsUnit.Pixel);
    }
    // Rasterize the newer procedural controls on the same grid as the DS
    // sprites. The original canvas still owns the pointer and keyboard areas.
    internal void SoftControl(RectangleF dest, int w, int h, Action<Canvas,RectangleF> paint)
    {
        var layer = Skin.ControlLayer;
        using (var g = Graphics.FromImage(layer))
        {
            g.Clear(Color.Transparent);
            var local = new Canvas(g, Skin, faces, 1, hover, down, focus);
            paint(local, R(1,1,w,h));
        }
        Image(layer, dest, R(1,1,w,h));
    }

    public void Sprite(string name, RectangleF dest, RectangleF? from = null)
    {
        var image = Skin.Surface(name);
        if (from is RectangleF area && !Skin.Blur)
        {
            float ratio = (float)image.Width / Skin[name].Width;
            from = R(area.X*ratio, area.Y*ratio, area.Width*ratio, area.Height*ratio);
        }
        Image(image, dest, from, Skin.Id == "arcade" || (Skin.Id=="matrix" && !Skin.Blur && name=="art_note"));
    }
    public void Patch(string name, RectangleF rect)
    {
        var source=Skin.Surface(name);
        int width=(int)MathF.Round(source.Height*rect.Width/rect.Height);
        Image(Skin.KeyFace(name,width),rect,pixel:Skin.Id=="arcade");
    }
    public void Icon(int index,float x,float y,float side,bool? tile=null)
    {
        if(index is >=0 and <14 && Luna.For(Skin) is {} xp) xp.Icon(this,index,R(x,y,side,side));
        else Image(Skin.Pictogram(index,tile),R(x,y,side,side),pixel:Skin.Id=="arcade");
    }

    public void Header(RectangleF r)
    {
        if(Skin.Id=="luna") Grad(r,Color.White,Desktop.Skin.Hex("ece9d8"));
        else if(Skin.Id=="diner") Grad(r,Color.Ivory,Desktop.Skin.Hex("efce94"));
        else if(Skin.Id=="classicamp") Grad(r,Desktop.Skin.Hex("505170"),Desktop.Skin.Hex("1b1c2e"));
        else if(Skin.Id is "ipod" or "itunes") Grad(r,Color.White,Color.LightGray);
        else Sprite("bot_play",r,R(1,0,61,22));
        Fill(R(r.X,r.Bottom-1,r.Width,1),Skin.Edge);
        Fill(R(r.X,r.Y,r.Width,1),A(Color.White,Skin.Dark?52:176));
    }
    public void Panel(RectangleF r, bool recessed = false)
    {
        var s = Skin;
        Grad(r, Mix(s.Panel, s.Background, .16), Mix(s.Panel, s.Background, .7));
        Frame(r, s.Edge);
        Line(r.X + 1, r.Y + 1, r.Right - 1, r.Y + 1, recessed ? A(s.Edge, 140) : A(Color.White, s.Dark ? 50 : 190));
        Line(r.X + 1, r.Bottom - 1, r.Right - 1, r.Bottom - 1, A(Color.White, s.Dark ? 36 : 155));
    }
    public void Hit(string key, string label, RectangleF r, Action activate, Action<double>? slide = null, Action? twice = null, Color? focusInk = null)
    {
        Hits.Add(new(key, label, r, activate, slide, twice));
        if (focus == key)
        {
            using var p = new Pen(focusInk ?? Skin.Ink, 1 / scale) { DashStyle = DashStyle.Dot };
            G.DrawRectangle(p, r.X + 2, r.Y + 2, r.Width - 4, r.Height - 4);
        }
    }
    // The 16-dot icon and the gap consume 24 logical pixels. Reserve a
    // separate pixel after the trailing padding for an internal divider.
    private const int ToolLead=24;
    private static bool Divided(string key) => key is "add" or "import.folder" or "playlist.load" or "parent" or "restore";
    internal float ToolWidth(string key,string caption,float pad) =>
        faces.Measure(caption.TrimStart('+',' '),12,false)+ToolLead+2*pad+(Divided(key)?1:0);

    public void Key(string key, string title, RectangleF r, Action action, bool on = false, bool enabled = true,
                    string? tip = null, float size = 13)
    {
        var s = Skin;
        bool held = enabled && Held(key), hot = enabled && Over(key);
        bool selected = enabled && on;
        bool tool=key is "add" or "import.folder" or "remove" or "playlist.load" or "playlist.save" or "parent" or "refresh.files" or "backup" or "restore";
        bool tab=key is "device.wifi" or "device.usb" or "device.song" or "device.sync";
        bool active=held || selected;
        var ink=s.Button;
        float offset=held?1:0;
        if(tool)
        {
            int icon=key switch { "add"=>9,"remove"=>10,"playlist.save" or "backup"=>11,"refresh.files"=>12,_=>13 };
            if(hot || held) Patch(held?"seg54_on":"seg54_off",r);
            else if(Divided(key))
                Fill(R(r.Right-1,r.Y+3,1,r.Height-6),A(s.Edge,140));
            string caption=title.TrimStart('+',' ');
            float pad=Math.Max(2,(r.Width-ToolWidth(key,caption,0))/2);
            Icon(icon,r.X+pad,r.Y+(r.Height-16)/2+offset,16);
            ink=held?s.Pressed:hot?s.Button:s.Ink;
            if(!enabled) Fill(R(r.X+pad,r.Y,16,r.Height),A(s.Panel,115));
            Text(caption,R(r.X+pad+ToolLead,r.Y+offset,r.Width-ToolLead-pad,r.Height),enabled?ink:Mix(s.Panel,s.Ink,.55),size);
        }
        else
        {
            if(Luna.For(s) is {} xp)
            {
                xp.Button(this,r,active,hot,enabled);
                ink=Color.Black;
            }
            else if(tab)
            {
                Image(s.TabFace(active,hot),r,pixel:s.Id=="arcade");
                ink=active?s.ActiveTab:s.Tab;
            }
            else
            {
                string shape=r.Height>=30?"btn4":r.Width<36?"seg32":key.StartsWith("skip.")?"pill48":"seg82";
                Patch(shape+(active?"_on":"_off"),r);
                ink=active?s.Pressed:s.Button;
            }

            if(hot && !held && Luna.For(s)==null) Fill(R(r.X+6,r.Bottom-3,r.Width-12,2),s.Accent);
            var t=R(r.X+3,r.Y+offset,r.Width-6,r.Height-1);
            Mid(title,t,enabled?ink:Mix(ink,s.Panel,.42),size,selected);
        }
        if (enabled) Hit(key, tip ?? title, r, action);
    }

    public static Color Legible(Color color)
    {
        static double Channel(byte b) => b < 11 ? b / 3294.6 : Math.Pow((b/255.0 + .055) / 1.055, 2.4);
        double y = .2126*Channel(color.R) + .7152*Channel(color.G) + .0722*Channel(color.B);
        return y > .18 ? Color.FromArgb(13, 16, 23) : Color.White;
    }

    public void Check(string key,string title,RectangleF r,Action action,bool on,string tip)
    {
        var square=R(r.X+4,r.Y+(r.Height-17)/2,17,17);
        Patch(on?"seg32_on":"seg32_off",square);
        if(on)
        {
            Line(square.X+4,square.Y+8,square.X+7,square.Y+12,Skin.Pressed,2);
            Line(square.X+7,square.Y+12,square.X+13,square.Y+5,Skin.Pressed,2);
        }
        Text(title,R(r.X+26,r.Y,r.Width-27,r.Height),Over(key)?Skin.Accent:Skin.Ink,12);
        Hit(key,tip,r,action);
    }

    public void Combo(string key, string value, RectangleF r, Action open, bool enabled = true, float size = 13)
    {
        var s = Skin;
        float w = Math.Clamp(r.Height - 2, 18, 27);
        bool over = enabled && Over(key);
        var border = over ? s.Accent : Mix(s.Panel, s.Ink, .49);
        var well = enabled ? Mix(s.Panel, s.Dark ? Color.Black : Color.White, .55) : Mix(s.Panel, s.Background, .65);
        Fill(r, well);
        Frame(r, border);
        Fill(R(r.X+1, r.Y+1, r.Width-2, 1), A(Color.Black, 22));
        var ink = enabled ? s.Ink : Mix(s.Ink, s.Panel, .34);
        Text(value, R(r.X+8, r.Y, r.Width-w-13, r.Height), ink, size);
        var arrow = R(r.Right-w-1, r.Y+1, w, r.Height-2);
        Patch(Held(key)?"seg32_on":"seg32_off",arrow);
        ink=Held(key)?s.Pressed:s.Button;
        float ax = arrow.X + arrow.Width/2, ay = arrow.Y + arrow.Height/2 + (Held(key) ? 1 : 0);
        using var pen = new Pen(ink, 1.5f);
        G.DrawLines(pen, new PointF[] { new(ax-4, ay-2), new(ax, ay+2), new(ax+4, ay-2) });
        if (enabled) Hit(key, value, r, open);
    }

    public void Slider(string key, string label, RectangleF hit, double fraction, Action<double> move,
                       bool enabled = true, bool compact = false)
    {
        var s = Skin;
        float y = hit.Top+hit.Height/2, x=hit.Left+hit.Width*(float)Math.Clamp(fraction,0,1);
        bool hot = enabled && (Over(key) || Held(key));
        var edge = Mix(s.Ink, s.Panel, .46);
        float h = compact ? 4 : 6, handle = compact ? 9 : 11;
        var groove = R(hit.X, y-h/2, hit.Width, h);
        Fill(groove, Mix(s.Panel, edge, .32));
        Frame(groove, edge);
        Fill(R(hit.Left+1, groove.Bottom, hit.Width-2, 1), A(Color.White, s.Dark ? 38 : 208));
        if (enabled)
        {
            Pattern("seek_fill",In(groove,1),fraction);
            Sprite("seek_knob",R(x-6,y-9,13,18));
            if(hot) Fill(R(x-3,y+8,6,1),s.Accent);
            Hit(key, label, hit, () => {}, move);
        }
    }

    public void Lamp(float x, float y, Color c, float d = 8)
    {
        Dot(R(x - 1, y - 1, d + 2, d + 2), A(Color.Black, 150));
        Dot(R(x, y, d, d), c);
        Dot(R(x + d * .22f, y + 1, d * .42f, d * .33f), A(Color.White, 160));
    }
    public void Progress(RectangleF r, double fraction)
    {
        Fill(r, Mix(Skin.Edge, Skin.Panel, .35));
        Frame(r, Skin.Edge);
        Pattern("prog_fill",In(r,1),fraction);
    }

    private void Pattern(string name, RectangleF track,double fraction)
    {
        if(track.Width<=0 || track.Height<=0 || fraction<=0) return;
        var image=Skin.Strip(name,(int)Math.Ceiling(track.Width));
        var state=G.Save();
        G.SetClip(R(track.X,track.Y,track.Width*(float)Math.Min(1,fraction),track.Height),CombineMode.Intersect);
        Image(image,track,R(0,0,track.Width,image.Height),Skin.Id=="arcade");
        G.Restore(state);
    }
}
