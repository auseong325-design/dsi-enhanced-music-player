using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Drawing.Text;

namespace DsiMusic.Desktop;

internal readonly record struct Hotspot(string Key, string Label, RectangleF Area, Action Activate,
    Action<double>? Slide = null, Action? Double = null);

internal sealed class Typefaces : IDisposable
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
    public void Dispose() { foreach (var f in fonts.Values) f.Dispose(); }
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
        using var style = new StringFormat(StringFormatFlags.NoWrap | StringFormatFlags.NoClip)
        { Alignment = align, LineAlignment = StringAlignment.Center, Trimming = StringTrimming.EllipsisCharacter };
        using var b = new SolidBrush(ink);
        var clip = G.Save();
        G.SetClip(r, CombineMode.Intersect);
        G.DrawString(label, faces.Get(size, bold, family), b, r, style);
        G.Restore(clip);
    }
    public void Mid(string label, RectangleF r, Color ink, float size = 14, bool bold = false, string font = "Malgun Gothic")
        => Text(label, r, ink, size, bold, StringAlignment.Center, font);
    public void Right(string label, RectangleF r, Color ink, float size = 14, bool bold = false, string font = "Malgun Gothic")
        => Text(label, r, ink, size, bold, StringAlignment.Far, font);
    public void Image(Bitmap source, RectangleF dest, RectangleF? from = null, bool pixel = false)
    {
        if (dest.Width <= 0 || dest.Height <= 0) return;
        var src = from ?? R(0, 0, source.Width, source.Height);
        G.InterpolationMode = pixel ? InterpolationMode.NearestNeighbor : InterpolationMode.HighQualityBilinear;
        G.DrawImage(source, dest, src, GraphicsUnit.Pixel);
    }
    public void Sprite(string name, RectangleF dest, RectangleF? from = null)
        => Image(Skin[name], dest, from, Skin.Id == "arcade");
    // Horizontal three-slice. Keep the cap radius of the original sprite.
    public void Patch(string name, RectangleF rect)
    {
        Bitmap image = Skin[name];
        float cap = Math.Min(image.Height * .42f, (image.Width - 1) * .5f);
        float target = Math.Min(rect.Height * .42f, (rect.Width - 1) * .5f);
        if (rect.Width < rect.Height * 1.3f) { Image(image, rect); return; }
        // Paint a one-device-pixel underlap to keep rounded caps seamless at 125/150% DPI.
        float bleed = 1 / scale;
        Sprite(name, R(rect.X + target - bleed, rect.Y, rect.Width - 2 * target + 2 * bleed, rect.Height), R(cap, 0, image.Width - 2 * cap, image.Height));
        Sprite(name, R(rect.X, rect.Y, target, rect.Height), R(0, 0, cap, image.Height));
        Sprite(name, R(rect.Right - target, rect.Y, target, rect.Height), R(image.Width - cap, 0, cap, image.Height));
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
    public void Key(string key, string title, RectangleF r, Action action, bool on = false, bool enabled = true,
                    string? tip = null, float size = 13)
    {
        var s = Skin;
        bool held = enabled && Held(key), hot = enabled && Over(key);
        bool selected = enabled && on;
        // Small PC controls use the theme's colour ramp with a one-pixel
        // rocker lip. Extending a DS tab across a whole row distorts its ends.
        var edge = Mix(s.Panel, s.Ink, enabled ? .45 : .22);
        Color paper = Mix(s.Panel, s.Background, .43);
        if (hot) paper = Mix(paper, s.Accent, .13);
        bool flat = s.Id is "stride" or "pop" or "arcade";
        var cap = Mix(paper, Color.White, s.Dark ? .11 : .65);
        var shadow = Mix(paper, s.Ink, s.Dark ? .01 : .13);
        if (selected)
        {
            cap = Mix(s.Accent, s.Panel, .25);
            shadow = s.Accent;
            edge = Mix(s.Accent, s.Ink, .4);
        }
        if (!enabled) cap = shadow = Mix(s.Panel, s.Background, .6);
        if (held) (cap, shadow) = (shadow, cap);
        Bevel(r, cap, flat ? cap : shadow, edge, held, flat);
        var ink = !enabled ? Mix(s.Ink, s.Panel, .44) :
                  selected ? Legible(Mix(cap, shadow, .5)) : s.Ink;
        var t = R(r.X + 3, r.Y + (held ? 1 : 0), r.Width - 6, r.Height - 1);
        Mid(title, t, ink, size, selected);
        if (enabled) Hit(key, tip ?? title, r, action);
    }

    public static Color Legible(Color color)
    {
        static double Channel(byte b) => b < 11 ? b / 3294.6 : Math.Pow((b/255.0 + .055) / 1.055, 2.4);
        double y = .2126*Channel(color.R) + .7152*Channel(color.G) + .0722*Channel(color.B);
        return y > .18 ? Color.FromArgb(13, 16, 23) : Color.White;
    }

    // The two clipped corner pixels echo injection-moulded, low-profile keys.
    public void Bevel(RectangleF r, Color top, Color bottom, Color edge, bool down = false, bool square = false)
    {
        var box = In(r, .5f);
        float x = box.X, y = box.Y, w = box.Width, h = box.Height;
        float cut = square ? 0 : 2.5f;
        PointF[] poly = [new(x+cut,y), new(x+w-cut,y), new(x+w,y+cut), new(x+w,y+h-cut),
                         new(x+w-cut,y+h), new(x+cut,y+h), new(x,y+h-cut), new(x,y+cut)];
        using var bg = new LinearGradientBrush(r, top, bottom, 90f);
        using var pen = new Pen(edge, 1/scale);
        G.FillPolygon(bg, poly);
        G.DrawPolygon(pen, poly);
        Line(x+cut+.5f, y+1, x+w-cut-.5f, y+1, down ? A(Color.Black, 65) : A(Color.White, Skin.Dark ? 48 : 155));
        Line(x+cut, y+h-1, x+w-cut, y+h-1, down ? A(Color.White, 50) : A(Color.Black, 28));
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
        Bevel(arrow, Mix(s.Background, s.Panel, .86), Mix(s.Background, over ? s.Accent : s.Edge, .2),
              Mix(border, s.Panel, .38), Held(key), true);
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
            Grad(R(hit.X+1, groove.Y+.7f, x-hit.X, h-1.4f), Mix(s.Accent, s.Panel, .29), s.Accent);
            var thumb = R(x-handle/2, y-handle*.72f, handle, handle*1.44f);
            Bevel(thumb, Mix(s.Panel,Color.White,s.Dark ? .3 : .86), Mix(s.Background,s.Edge,.24),
                  hot ? s.Accent : Mix(s.Ink,s.Edge,.32), Held(key));
            Fill(R(x-1, y-handle*.39f, 2, handle*.78f), s.Accent);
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
        int count = (int)(Math.Clamp(fraction, 0, 1) * 240);
        if (count > 0) Sprite("prog_fill", R(r.X + 1, r.Y + 1, (r.Width - 2) * count / 240, r.Height - 2), R(0, 0, count, 6));
    }
}
