using System.Drawing.Drawing2D;
using System.Globalization;
using System.Text.RegularExpressions;

namespace DsiMusic.Desktop;

// The name, the wordmark and the icon. The files, the settings folder, the
// USB devices and the folder on the card keep the older name DSi Music.
internal static partial class Brand
{
    internal const string Name = "DSi Fliptune";

    // The outlines of the wordmark. 710 units are the height of a capital, the baseline is at 740.
    private const float Capital = 710, Baseline = 740, Wide = 4391;
    private static readonly string[] Letters =
    [
        "M0 30L0 740L251 740C410 740 516 634 516 475L516 295C516 136 410 30 251 30ZM62 87L251 87C373 87 454 170 454 295L454 475C454 600 373 683 251 683L62 683Z",
        "M586 219C586 332 662 408 775 408L856 408C935 408 988 463 988 545C988 628 935 683 856 683L604 683L604 740L856 740C973 740 1050 662 1050 545C1050 429 973 351 856 351L775 351C699 351 648 298 648 219C648 140 699 87 775 87L1020 87L1020 30L775 30C662 30 586 106 586 219Z",
        "M1134 740L1196 740L1196 240L1134 240ZM1118 65C1118 91 1139 112 1165 112C1191 112 1212 91 1212 65C1212 39 1191 18 1165 18C1139 18 1118 39 1118 65Z",
        "M1374 740L1496 740L1496 461L1742 461L1742 355L1496 355L1496 136L1774 136L1774 30L1374 30Z",
        "M1829 740L1951 740L1951 30L1829 30Z",
        "M2033 740L2155 740L2155 240L2033 240ZM2019 91C2019 132 2053 166 2094 166C2135 166 2169 132 2169 91C2169 50 2135 16 2094 16C2053 16 2019 50 2019 91Z",
        "M2237 457L2237 940L2359 940L2359 722C2387 734 2419 740 2454 740L2478 740C2608 740 2695 653 2695 523L2695 457C2695 327 2608 240 2478 240L2454 240C2324 240 2237 327 2237 457ZM2359 457C2359 390 2397 346 2454 346L2478 346C2535 346 2573 390 2573 457L2573 523C2573 590 2535 634 2478 634L2454 634C2397 634 2359 590 2359 523Z",
        "M2937 94L2815 94L2815 240L2731 240L2731 342L2815 342L2815 566C2815 671 2885 740 2989 740L3051 740L3051 634L2989 634C2958 634 2937 607 2937 566L2937 342L3051 342L3051 240L2937 240Z",
        "M3541 523L3541 457C3541 390 3579 346 3636 346L3646 346C3703 346 3741 390 3741 457L3741 740L3863 740L3863 457C3863 327 3776 240 3646 240L3636 240C3505 240 3419 327 3419 457L3419 523C3419 590 3381 634 3324 634L3314 634C3257 634 3219 590 3219 523L3219 240L3097 240L3097 523C3097 653 3183 740 3314 740L3324 740C3454 740 3541 653 3541 523Z",
        "M3933 457L3933 523C3933 653 4019 740 4150 740L4361 740L4361 634L4150 634C4098 634 4062 598 4056 541L4391 541L4391 444L4390 444C4385 321 4299 240 4174 240L4150 240C4019 240 3933 327 3933 457ZM4055 444C4060 385 4097 346 4150 346L4174 346C4227 346 4263 385 4268 444Z"
    ];
    private static readonly GraphicsPath Word = Outline();
    private static readonly Dictionary<int, Bitmap> icons = [];

    [GeneratedRegex(@"[MLCZ]|-?\d+")]
    private static partial Regex Step();

    private static GraphicsPath Outline()
    {
        var word = new GraphicsPath(FillMode.Winding);
        foreach (string letter in Letters)
        {
            var at = PointF.Empty;
            char pen = 'M';
            var n = new List<float>(6);
            foreach (Match step in Step().Matches(letter))
            {
                if (char.IsLetter(step.Value[0]))
                {
                    pen = step.Value[0];
                    if (pen == 'Z') word.CloseFigure();
                    continue;
                }
                n.Add(float.Parse(step.Value, CultureInfo.InvariantCulture));
                if (n.Count < (pen == 'C' ? 6 : 2)) continue;
                var to = new PointF(n[^2], n[^1]);
                if (pen == 'M') word.StartFigure();
                else if (pen == 'L') word.AddLine(at, to);
                else word.AddBezier(at, new(n[0], n[1]), new(n[2], n[3]), to);
                at = to;
                n.Clear();
            }
        }
        return word;
    }

    internal static float Width(float capital) => Wide * capital / Capital;

    /// <summary>The wordmark with its left edge at x, standing on the baseline y.</summary>
    internal static void Mark(Canvas c, float x, float y, float capital, Color ink)
    {
        float scale = capital / Capital;
        using var place = new Matrix(scale, 0, 0, scale, x, y - Baseline * scale);
        using var word = (GraphicsPath)Word.Clone();
        word.Transform(place);
        using var brush = new SolidBrush(ink);
        var saved = c.G.Save();
        c.G.SmoothingMode = SmoothingMode.AntiAlias;
        c.G.PixelOffsetMode = PixelOffsetMode.HighQuality;
        c.G.FillPath(brush, word);
        c.G.Restore(saved);
    }

    /// <summary>The icon in the square r. Up to 47 pixels it is one of the four pixel drawings, never
    /// scaled, in the middle of r. From 48 pixels it is the rendered box, made smaller when needed.</summary>
    internal static void Icon(Canvas c, RectangleF r)
    {
        float zoom = c.G.Transform.Elements[0];
        int side = (int)Math.Round(r.Width * zoom);
        int size = side < 48 ? Array.FindLast([16, 20, 24, 32], s => s <= side) : side <= 48 ? 48 : side <= 64 ? 64 : 128;
        if (size == 0) size = 16;
        if (!icons.TryGetValue(size, out var image))
        {
            using var source = typeof(Brand).Assembly.GetManifestResourceStream("DSiMusic.Icon")!;
            using var icon = new Icon(source, size, size);
            icons[size] = image = icon.ToBitmap();
        }
        if (side < 48)
        {
            float x = MathF.Round((r.X + r.Width / 2) * zoom - size / 2f) / zoom, y = MathF.Round((r.Y + r.Height / 2) * zoom - size / 2f) / zoom;
            r = new(x, y, size / zoom, size / zoom);
        }
        c.Image(image, r, pixel: size == side || side < 48);
    }
}
