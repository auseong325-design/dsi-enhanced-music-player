using System.Buffers.Binary;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Windows.Media.Imaging;

namespace DsiMusic.Desktop;

internal static class AlbumCover
{
    internal const int Limit = 4 * 1024 * 1024;
    private static readonly string[] Neighbors =
        ["cover.jpg", "folder.jpg", "front.jpg", "album.jpg", "cover.png", "folder.png", "front.png", "album.png",
         "cover.jpeg", "folder.jpeg"];
    private static readonly SemaphoreSlim slot = new(1);

    // ID3v2 APIC contains two terminated strings. In FLAC PICTURE the same
    // fields are length-prefixed. Do not follow linked pictures or metadata URLs.
    private static int ImageStart(ReadOnlySpan<byte> block, bool flac)
    {
        if (block.Length < 8) return -1;
        if (flac)
        {
            int pos = 4;
            for (int i = 0; i < 2; i++)
            {
                if (pos > block.Length - 4) return -1;
                int length = BinaryPrimitives.ReadInt32BigEndian(block[pos..]);
                pos += 4;
                if (length < 0 || length > block.Length - pos) return -1;
                pos += length;
            }
            if (pos > block.Length - 20) return -1;
            int bytes = BinaryPrimitives.ReadInt32BigEndian(block[(pos + 16)..]);
            return bytes == block.Length - pos - 20 ? pos + 20 : -1;
        }
        int end = block[1..].IndexOf((byte)0);
        if (end < 0 || block[0] > 3) return -1;
        int step = block[0] is 1 or 2 ? 2 : 1;
        for (int pos = end + 3; pos <= block.Length - step; pos += step)
            if (block[pos] == 0 && block[pos + step - 1] == 0) return pos + step;
        return -1;
    }

    private static Bitmap? TryRead(string file, FileTags.Picture? part, CancellationToken stop, int edge)
    {
        try
        {
            using var input = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.Read | FileShare.Delete);
            long size = part?.Size ?? input.Length;
            long offset = part?.Offset ?? 0;
            if (size is < 12 or > Limit || offset < 0 || offset > input.Length - size) return null;
            stop.ThrowIfCancellationRequested();
            input.Position = offset;
            var raw = new byte[(int)size];
            input.ReadExactly(raw);
            int start = part.HasValue ? ImageStart(raw, part.Value.Flac) : 0;
            if (start < 0 || start > size - 8) return null;
            stop.ThrowIfCancellationRequested();
            using var data = new MemoryStream(raw, start, raw.Length - start, false);
            // Limit codecs to the two cover formats, check dimensions before requesting pixels.
            const BitmapCreateOptions opts = BitmapCreateOptions.IgnoreColorProfile | BitmapCreateOptions.DelayCreation;
            BitmapDecoder decoder;
            if (raw.AsSpan(start, 3).SequenceEqual(new byte[] { 255, 216, 255 }))
                decoder = new JpegBitmapDecoder(data, opts, BitmapCacheOption.None);
            else if (raw.AsSpan(start, 8).SequenceEqual(new byte[] { 137, 80, 78, 71, 13, 10, 26, 10 }))
                decoder = new PngBitmapDecoder(data, opts, BitmapCacheOption.None);
            else return null;
            BitmapSource source = decoder.Frames[0];
            int w = source.PixelWidth, h = source.PixelHeight;
            if (w is < 1 or > 8192 || h is < 1 or > 8192 || (long)w * h > 16_777_216) return null;
            double scale = (double)edge / Math.Max(w, h);
            if (scale < 1) source = new TransformedBitmap(source, new System.Windows.Media.ScaleTransform(scale, scale));
            source = new FormatConvertedBitmap(source, System.Windows.Media.PixelFormats.Pbgra32, null, 0);
            w = source.PixelWidth;
            h = source.PixelHeight;
            if (w < 1 || w > edge || h < 1 || h > edge) return null;
            stop.ThrowIfCancellationRequested();
            var thumbnail = new Bitmap(w, h, PixelFormat.Format32bppPArgb);
            try
            {
                var dest = thumbnail.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.WriteOnly, thumbnail.PixelFormat);
                try { source.CopyPixels(System.Windows.Int32Rect.Empty, dest.Scan0, dest.Stride * h, dest.Stride); }
                finally { thumbnail.UnlockBits(dest); }
                return thumbnail;
            }
            catch { thumbnail.Dispose(); throw; }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException or
            InvalidOperationException or NotSupportedException or FormatException or COMException) { return null; }
    }

    internal static Bitmap? Load(string song, FileTags.Picture? part, CancellationToken stop, bool sharp = false)
    {
        int edge = sharp ? 512 : 192;
        // Skipping quickly between songs must never spin up concurrent image decoders.
        slot.Wait(stop);
        try
        {
            if (part != null && TryRead(song, part, stop, edge) is { } embedded) return embedded;
            if (Path.GetDirectoryName(song) is not { Length: > 0 } dir) return null;
            foreach (var name in Neighbors)
            {
                stop.ThrowIfCancellationRequested();
                string candidate = Path.Combine(dir, name);
                if (File.Exists(candidate) && TryRead(candidate, null, stop, edge) is { } external) return external;
            }
            return null;
        }
        finally { slot.Release(); }
    }
}
