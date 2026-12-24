using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Windows.Media.Imaging;
using DSiMusic;

namespace DsiMusic.Desktop;

// A cover as the DSi shows it: 96 x 96 pixels with 32 steps of each colour.
// Reduced by the area of each pixel in linear light, then the ordered pattern
// that the player's own pictures have.
internal static class SongCover
{
    internal const int Side = Wire.CoverSide, MaxBytes = 16 * 1024 * 1024;
    /// <summary>Blue, green, red and alpha of each pixel, not multiplied.</summary>
    internal sealed record Pixels(int Width, int Height, byte[] Data);

    private static readonly float[] linear = Enumerable.Range(0, 256).Select(i =>
        (float)(i <= 10 ? i / 255d / 12.92 : Math.Pow((i / 255d + .055) / 1.055, 2.4))).ToArray();
    private static readonly byte[] pattern = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5];

    internal static Pixels? Decode(byte[] file)
    {
        if (file.Length is < 12 or > MaxBytes) return null;
        try
        {
            using var data = new MemoryStream(file, false);
            const BitmapCreateOptions opts = BitmapCreateOptions.IgnoreColorProfile | BitmapCreateOptions.DelayCreation;
            // Only the formats that players hand over.
            BitmapDecoder decoder;
            if (file.AsSpan().StartsWith(new byte[] { 255, 216, 255 })) decoder = new JpegBitmapDecoder(data, opts, BitmapCacheOption.None);
            else if (file.AsSpan().StartsWith(new byte[] { 137, 80, 78, 71, 13, 10, 26, 10 })) decoder = new PngBitmapDecoder(data, opts, BitmapCacheOption.None);
            else if (file.AsSpan().StartsWith("BM"u8)) decoder = new BmpBitmapDecoder(data, opts, BitmapCacheOption.None);
            else return null;
            if (decoder.Frames.Count == 0) return null;
            BitmapSource source = decoder.Frames[0];
            int w = source.PixelWidth, h = source.PixelHeight;
            if (w is < 1 or > 8192 || h is < 1 or > 8192 || (long)w * h > 16_777_216) return null;
            double scale = 1024d / Math.Max(w, h);
            if (scale < 1) source = new TransformedBitmap(source, new System.Windows.Media.ScaleTransform(scale, scale));
            source = new FormatConvertedBitmap(source, System.Windows.Media.PixelFormats.Bgra32, null, 0);
            (w, h) = (source.PixelWidth, source.PixelHeight);
            if (w is < 1 or > 1100 || h is < 1 or > 1100) return null;
            var pixels = new byte[w * h * 4];
            source.CopyPixels(pixels, w * 4, 0);
            return new(w, h, pixels);
        }
        catch (Exception e) when (e is IOException or ArgumentException or InvalidOperationException or NotSupportedException or
            FormatException or COMException or OverflowException or UnauthorizedAccessException) { return null; }
    }

    internal static Pixels From(Bitmap picture)
    {
        var area = new Rectangle(0, 0, picture.Width, picture.Height);
        var data = picture.LockBits(area, ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        try
        {
            var pixels = new byte[area.Width * area.Height * 4];
            for (int y = 0; y < area.Height; y++) Marshal.Copy(data.Scan0 + y * data.Stride, pixels, y * area.Width * 4, area.Width * 4);
            return new(area.Width, area.Height, pixels);
        }
        finally { picture.UnlockBits(data); }
    }

    // The square that is shown. Clear edges belong to no cover, and what a player
    // hangs below one (its own mark, on a clear ground) stays outside.
    internal static Rectangle Square(Pixels p)
    {
        int left = p.Width, right = -1, top = p.Height, bottom = -1;
        for (int y = 0; y < p.Height; y++)
            for (int x = 0; x < p.Width; x++)
                if (p.Data[(y * p.Width + x) * 4 + 3] > 24)
                {
                    left = Math.Min(left, x); right = Math.Max(right, x);
                    top = Math.Min(top, y); bottom = Math.Max(bottom, y);
                }
        if (right < 0) return default;
        bool cut = left > 0 || right < p.Width - 1;
        int w = right - left + 1, h = bottom - top + 1, side = Math.Min(w, h);
        return new(left + (w - side) / 2, cut && h > w ? top : top + (h - side) / 2, side, side);
    }

    internal static ushort[]? Make(Pixels? p)
    {
        if (p == null || Square(p) is not { Width: > 0 } from) return null;
        // Rows first, then columns. Clear parts lie on white, as logos are mostly dark.
        var rows = new float[from.Height * Side * 3];
        var (first, weight, count) = Shares(from.Width);
        for (int y = 0; y < from.Height; y++)
            for (int x = 0; x < Side; x++)
            {
                float b = 0, g = 0, r = 0;
                for (int i = 0; i < count; i++)
                {
                    float share = weight[x * count + i];
                    if (share == 0) continue;
                    int at = ((from.Y + y) * p.Width + from.X + first[x] + i) * 4;
                    float solid = p.Data[at + 3] / 255f, ground = 1 - solid;
                    b += share * (linear[p.Data[at]] * solid + ground);
                    g += share * (linear[p.Data[at + 1]] * solid + ground);
                    r += share * (linear[p.Data[at + 2]] * solid + ground);
                }
                int to = (y * Side + x) * 3;
                (rows[to], rows[to + 1], rows[to + 2]) = (b, g, r);
            }
        var result = new ushort[Side * Side];
        Span<float> sum = stackalloc float[3];
        for (int y = 0; y < Side; y++)
            for (int x = 0; x < Side; x++)
            {
                sum.Clear();
                for (int i = 0; i < count; i++)
                {
                    float share = weight[y * count + i];
                    if (share == 0) continue;
                    int at = ((first[y] + i) * Side + x) * 3;
                    for (int c = 0; c < 3; c++) sum[c] += share * rows[at + c];
                }
                float shift = (pattern[(y & 3) * 4 + (x & 3)] + .5f) / 16;
                int pixel = 0x8000;
                for (int c = 0; c < 3; c++) pixel |= Math.Clamp((int)(Curve(sum[c]) * 31 + shift), 0, 31) << (10 - 5 * c);
                result[y * Side + x] = (ushort)pixel;
            }
        return result;
    }
    private static float Curve(float v)
    {
        v = Math.Clamp(v, 0, 1);
        return v <= .0031308f ? v * 12.92f : 1.055f * MathF.Pow(v, 1 / 2.4f) - .055f;
    }
    // For each pixel of the result the first source pixel and the part of each.
    // A small picture is only enlarged by whole and shared pixels.
    private static (int[] First, float[] Weight, int Count) Shares(int size)
    {
        double step = (double)size / Side;
        int count = (int)Math.Ceiling(step) + 1;
        var first = new int[Side];
        var weight = new float[Side * count];
        for (int i = 0; i < Side; i++)
        {
            double from = i * step, to = from + step;
            first[i] = Math.Min((int)from, size - 1);
            for (int k = 0; k < count; k++)
            {
                double part = Math.Min(to, first[i] + k + 1) - Math.Max(from, first[i] + k);
                if (part > 0 && first[i] + k < size) weight[i * count + k] = (float)(part / step);
            }
        }
        return (first, weight, count);
    }

    /// <summary>The same picture for the window.</summary>
    internal static Bitmap Show(ushort[] pixels)
    {
        var all = new int[Side * Side];
        for (int i = 0; i < all.Length; i++)
        {
            int p = pixels[i], r = p & 31, g = p >> 5 & 31, b = p >> 10 & 31;
            all[i] = -16777216 | (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2);
        }
        var picture = new Bitmap(Side, Side, PixelFormat.Format32bppPArgb);
        var data = picture.LockBits(new(0, 0, Side, Side), ImageLockMode.WriteOnly, picture.PixelFormat);
        Marshal.Copy(all, 0, data.Scan0, all.Length);
        picture.UnlockBits(data);
        return picture;
    }
}
