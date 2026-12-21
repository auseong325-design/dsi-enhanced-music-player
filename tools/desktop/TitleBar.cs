using System.Drawing.Drawing2D;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private void DrawTitleTools(Canvas c, float bar)
    {
        float start = width - (mini ? 69 : 99);
        float y = (bar + 2) / 2;
        float gap = prefs.English ? 14 : 0;
        if (!mini)
        {
            // Two pilot lamps behind one tinted window, like the link display on a deck.
            var strip = R(start - 336 - gap, y - 10, 129, 20);
            using var dial = Rim(strip, skin.Id is "arcade" or "stride" ? 0 : 5);
            using var shade = new SolidBrush(A(Color.Black, 62));
            c.G.FillPath(shade, dial);
            using var edge = new Pen(A(skin.Bar, 70), 1 / zoom);
            c.G.DrawPath(edge, dial);
            // Keep a short drag region between the window title and view tools.
            float swap = strip.X - 199;
            var flip = R(swap, y - 13, 111, 26);
            TitleTool(c, "layout", flip, LibraryLayout ? T("DS형 보기", "DS view") : T("실용형 보기", "Library"),
                LibraryLayout ? T("DS 두 화면으로 전환   Ctrl+L", "Show the two DS screens   Ctrl+L") :
                T("목록을 넓게 보는 실용형으로 전환   Ctrl+L", "Show the wide music library   Ctrl+L"), ToggleLayout);
            Divider(c, swap + 112, y);
            string scaleText = ScalePercent == 0 ? T("자동", "Auto") :
                (ScaleLimited ? EffectiveScalePercent : ScalePercent) + "%";
            TitleTool(c, "scale", R(swap + 116, y-13, 77, 26), scaleText,
                T("화면 배율", "Interface scale") + $"   {EffectiveScalePercent}%   Ctrl + / − / 0", ChooseScale);
            HeaderLight(c, strip.X, 69, "Wi-Fi", remote.Connected, remote.Listening, () => DevicePage(false));
            c.Fill(R(strip.X + 68, y - 6, 1, 12), A(skin.Bar, 58));
            HeaderLight(c, strip.X + 69, 60, "USB", USB, false, () => DevicePage(true));
            TitleTool(c, "lang", R(start - 197 - gap, y - 13, 79, 26), T("English", "한국어"),
                T("Switch to English", "한국어로 전환"), () =>
                {
                    prefs.English = !prefs.English;
                    Remember(); ShowFiles();
                });
            Divider(c, start - 117 - gap, y);
        }
        bool compact = mini && width < 305;
        float span = compact ? 34 : mini ? 86 : 98 + gap;
        string mode = mini ? T("펼치기", "Expand") : T("미니 모드", "Mini player");
        TitleTool(c, "mini", R(start - span - 11, y - 13, span, 26), compact ? "" : mode,
            mode + "   Ctrl + M", Mini);
        Divider(c, start - 7, y);
        WindowKey(c, "_", R(start, y - 13, 29, 26), T("최소화", "Minimize"),
            () => WindowState = FormWindowState.Minimized);
        if (!mini)
        {
            bool large = WindowState == FormWindowState.Maximized;
            WindowKey(c, "[]", R(start + 29, y - 13, 29, 26),
                large ? T("이전 크기로 복원", "Restore") : T("최대화", "Maximize"), MaximizeRestore);
        }
        WindowKey(c, "x", R(start + (mini ? 29 : 58), y - 13, 34, 26), T("닫기", "Close"), Close);
    }

    private void ChooseScale()
    {
        int[] steps = [0, .. ScaleSteps];
        string[] options = steps.Select(p => p == 0 ? T("자동", "Auto") : $"{p}%").ToArray();
        Pick("scale", options, Array.IndexOf(steps, ScalePercent), i => SetScale(steps[i]));
    }

    private static GraphicsPath Rim(RectangleF r, float radius)
    {
        var path = new GraphicsPath();
        if (radius == 0) { path.AddRectangle(r); return path; }
        float d = radius * 2;
        path.AddArc(r.Left, r.Top, d, d, 180, 90);
        path.AddArc(r.Right - d, r.Top, d, d, 270, 90);
        path.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90);
        path.AddArc(r.Left, r.Bottom - d, d, d, 90, 90);
        path.CloseFigure();
        return path;
    }

    private void Divider(Canvas c, float x, float y)
    {
        c.Fill(R(x, y - 8, 1, 16), A(Color.Black, 81));
        c.Fill(R(x + 1, y - 8, 1, 16), A(skin.Bar, 58));
    }

    private void HeaderLight(Canvas c, float x, float w, string name, bool connected, bool pending, Action go)
    {
        string key = "go." + name;
        var r = R(x, 6, w, 26);
        var light = connected ? Skin.Hex("9df36a") : pending ? Skin.Hex("ffcb46") : Skin.Hex("85929b");
        float offset = c.Held(key) ? 1 : 0;
        c.Lamp(x + 9, 15 + offset, light, 8);
        c.Mid(name, R(x + 19, 6 + offset, w - 24, 25),
            c.Over(key) || connected ? Color.White : Mix(skin.Bar, Color.White, .25), 12, true, "Tahoma");
        if (c.Over(key)) c.Fill(R(x + 12, 27, w - 24, 1), light);
        c.Hit(key, name + "  ·  " + T("연결 설정", "Connections"), r, go, focusInk: Color.White);
    }

    private void TitleTool(Canvas c, string key, RectangleF r, string text, string tip, Action click)
    {
        bool pressed = c.Held(key);
        if (c.Over(key) || pressed)
        {
            using var shape = Rim(In(r, 1), skin.Id is "arcade" or "stride" ? 0 : 3);
            using var brush = new SolidBrush(pressed ? A(Color.Black, 66) : A(Color.White, 35));
            using var border = new Pen(pressed ? A(Color.Black, 104) : A(Color.White, 85), 1 / zoom);
            c.G.FillPath(brush, shape);
            c.G.DrawPath(border, shape);
        }
        var ink = c.Over(key) ? Color.White : Mix(skin.Bar, Color.White, .36);
        float x = r.X + (text.Length == 0 ? (r.Width - 14) / 2 : 7);
        float y = r.Y + 6 + (pressed ? 1 : 0);
        if (key == "scale")
        {
            using var pen = new Pen(ink, 1.5f);
            c.G.DrawEllipse(pen, x+1, y, 9, 9);
            c.Line(x+9, y+9, x+13, y+13, ink, 2);
            c.Line(x+3.5f, y+4.5f, x+7.5f, y+4.5f, ink);
            c.Line(x+5.5f, y+2.5f, x+5.5f, y+6.5f, ink);
        }
        else if (key == "layout")
        {
            if (LibraryLayout)
            {
                c.Frame(R(x+1, y, 12, 6), ink);
                c.Frame(R(x+1, y+8, 12, 6), ink);
            }
            else
            {
                c.Frame(R(x, y+1, 15, 12), ink);
                c.Fill(R(x+2, y+3, 3, 8), ink);
                for (int row = 0; row < 3; row++) c.Fill(R(x+7, y+3+3*row, 6, 1), ink);
            }
        }
        else if (key == "lang")
        {
            using var pen = new Pen(ink, 1.1f);
            c.G.DrawEllipse(pen, x + .5f, y + .5f, 13, 13);
            c.G.DrawEllipse(pen, x + 4, y + .5f, 6, 13);
            c.Line(x + 1, y + 7, x + 13, y + 7, ink);
        }
        else
        {
            c.Frame(R(x, y + 1, 15, 12), ink);
            c.Fill(R(x + 1, y + 2, 13, 1), ink);
            c.Fill(mini ? R(x + 2, y + 4, 11, 7) : R(x + 7, y + 6, 6, 5), ink);
        }
        if (text.Length != 0)
        {
            bool latin = text[0] < 128;
            var label = R(x + 17, r.Y + (pressed ? 1 : 0), r.Width - 28, r.Height);
            string family = latin ? "Tahoma" : "Malgun Gothic";
            c.Mid(text, label with { Y = label.Y + 1 }, A(Color.Black, 105), 12, true, family);
            c.Mid(text, label, ink, 12, true, family);
        }
        c.Hit(key, tip, r, click, focusInk: Color.White);
    }

    private void WindowKey(Canvas c, string key, RectangleF hit, string tip, Action click)
    {
        bool over = c.Over(key), down = c.Held(key), close = key == "x";
        bool flat = skin.Id is "stride" or "ion" or "pop" or "prism";
        bool glass = skin.Id is "crystal" or "lagoon" or "berry" or "pulse";
        bool square = skin.Id is "arcade" or "matrix" or "tape";
        float radius = square ? 0 : glass ? 6 : 3;
        var r = RectangleF.Inflate(hit, -2, -3);
        if (!flat || over || down)
        {
            using var keycap = Rim(r, radius);
            Color tint = close && (over || down || glass)
                ? (over || down ? Skin.Hex("cf3321") : Skin.Hex("b84b39"))
                : Mix(skin["top_now"].GetPixel(120, 12), skin.Glow, over ? .52 : 0);
            Color hi = Mix(tint, Color.White, down ? .03 : glass ? .65 : over ? .4 : .23);
            Color lo = Mix(tint, Color.Black, down ? .46 : .18);
            using var face = new LinearGradientBrush(r, down ? lo : hi, down ? hi : lo, 90);
            using var outline = new Pen(A(Color.Black, glass ? 126 : 179), 1 / zoom);
            c.G.FillPath(face, keycap);
            if (!flat)
            {
                using var bevel = Rim(In(r, 1), Math.Max(0, radius - 1));
                using var shine = new Pen(A(Color.White, down ? 10 : glass ? 150 : 51), 1 / zoom);
                c.G.DrawPath(shine, bevel);
                if (glass && !down)
                {
                    var state = c.G.Save();
                    c.G.SetClip(bevel, CombineMode.Intersect);
                    c.Fill(R(r.X, r.Y, r.Width, r.Height * .46f), A(Color.White, 49));
                    c.G.Restore(state);
                }
            }
            c.G.DrawPath(outline, keycap);
        }
        // Snap at the final device scale. Caption marks must not depend on the UI typeface.
        var saved = c.G.Save();
        c.G.ResetTransform();
        c.G.PixelOffsetMode = PixelOffsetMode.None;
        c.G.SmoothingMode = SmoothingMode.None;
        int midX = (int)Math.Round((hit.X + hit.Width / 2) * zoom);
        int midY = (int)Math.Round((hit.Y + hit.Height / 2 + (down ? 1 : 0)) * zoom);
        int unit = Math.Max(1, (int)Math.Round(zoom));
        int half = Math.Max(4, (int)Math.Round(4.6 * zoom));
        void Mark(Color ink, int y)
        {
            int x = midX - half;
            using var pixels = new SolidBrush(ink);
            if (key == "_") c.G.FillRectangle(pixels, x, y + half - 2 * unit, 2 * half, 2 * unit);
            else if (close)
            {
                int span = 2 * half;
                int weight = Math.Max(3, (int)Math.Round(2.8 * zoom));
                int top = y - half + (weight - unit) / 2;
                for (int i = 0; i < span - weight + 1; i++)
                {
                    c.G.FillRectangle(pixels, x + i, top + i, weight, unit);
                    c.G.FillRectangle(pixels, x + span - weight - i, top + i, weight, unit);
                }
            }
            else
            {
                void Box(int l, int t, int side)
                {
                    c.Fill(R(l, t, side, unit * 2), ink);
                    c.Fill(R(l, t, unit, side), ink);
                    c.Fill(R(l + side - unit, t, unit, side), ink);
                    c.Fill(R(l, t + side - unit, side, unit), ink);
                }
                if (WindowState != FormWindowState.Maximized) Box(x, y - half, 2 * half);
                else
                {
                    int shift = 3 * unit, side = 2 * half - shift;
                    c.Fill(R(x + shift, y - half, side, unit * 2), ink);
                    c.Fill(R(x + shift, y - half, unit, shift), ink);
                    c.Fill(R(x + 2 * half - unit, y - half, unit, side), ink);
                    c.Fill(R(x + side, y - half + side - unit, shift, unit), ink);
                    Box(x, y - half + shift, side);
                }
            }
        }
        if (!flat) Mark(A(Color.Black, 120), midY + unit);
        Mark(close && !over && !down && !glass && !flat ? Skin.Hex("ffb299") : Color.White, midY);
        c.G.Restore(saved);
        c.Hit(key, tip, hit, click, focusInk: Color.White);
    }
}
