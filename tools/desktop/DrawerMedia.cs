using System.Buffers.Binary;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;

namespace DsiMusic.Desktop;

// Pictures, films, recordings and tapes of the drawer, read from files that
// may be damaged: sizes are checked before anything is decoded.
internal static class NotePicture
{
    internal const int Limit = 16 << 20, ThumbW = 48, ThumbH = 36;
    private const long Pixels = 24_000_000;

    // Width and height from the header alone. PNG, GIF and JPEG only.
    internal static Size? Measure(ReadOnlySpan<byte> f)
    {
        if (f.Length < 24) return null;
        if (f.StartsWith(new byte[] { 137, 80, 78, 71, 13, 10, 26, 10 }))
            return f[12..16].SequenceEqual("IHDR"u8) ? Fit(BinaryPrimitives.ReadUInt32BigEndian(f[16..]), BinaryPrimitives.ReadUInt32BigEndian(f[20..])) : null;
        if (f.StartsWith("GIF87a"u8) || f.StartsWith("GIF89a"u8))
            return Fit(BinaryPrimitives.ReadUInt16LittleEndian(f[6..]), BinaryPrimitives.ReadUInt16LittleEndian(f[8..]));
        if (f[0] != 0xff || f[1] != 0xd8) return null;
        for (int at = 2; at + 9 < f.Length;)
        {
            if (f[at] != 0xff) return null;
            int mark = f[at + 1];
            if (mark == 0xff) { at++; continue; }
            if (mark is 0x01 or >= 0xd0 and <= 0xd8) { at += 2; continue; }
            int n = BinaryPrimitives.ReadUInt16BigEndian(f[(at + 2)..]);
            if (n < 2 || mark is 0xd9 or 0xda) return null;
            if (mark is >= 0xc0 and <= 0xcf and not (0xc4 or 0xc8 or 0xcc))
                return Fit(BinaryPrimitives.ReadUInt16BigEndian(f[(at + 7)..]), BinaryPrimitives.ReadUInt16BigEndian(f[(at + 5)..]));
            at += 2 + n;
        }
        return null;
    }
    private static Size? Fit(uint w, uint h) => w is 0 or > 8192 || h is 0 or > 8192 || (long)w * h > Pixels ? null : new((int)w, (int)h);

    /// <summary>The picture itself, null if it is damaged or no picture.</summary>
    /// <param name="last">The last picture of a film instead of the first.</param>
    internal static Bitmap? Load(byte[] data, bool last = false)
    {
        if (data.Length > Limit || Measure(data) == null) return null;
        try
        {
            using var input = new MemoryStream(data, false);
            using var image = Image.FromStream(input, false, true);
            if (last && data[0] == 'G') image.SelectActiveFrame(FrameDimension.Time, image.GetFrameCount(FrameDimension.Time) - 1);
            return Copy(image, image.Width, image.Height);
        }
        catch (Exception e) when (e is ArgumentException or ExternalException or OutOfMemoryException or InvalidOperationException) { return null; }
    }

    private static Bitmap Copy(Image image, int w, int h)
    {
        var copy = new Bitmap(w, h, PixelFormat.Format32bppPArgb);
        try
        {
            using var g = Graphics.FromImage(copy);
            g.CompositingMode = CompositingMode.SourceCopy;
            g.InterpolationMode = w == image.Width ? InterpolationMode.NearestNeighbor : InterpolationMode.HighQualityBicubic;
            g.PixelOffsetMode = PixelOffsetMode.Half;
            using var edge = new ImageAttributes();
            edge.SetWrapMode(WrapMode.TileFlipXY);
            g.DrawImage(image, new Rectangle(0, 0, w, h), 0, 0, image.Width, image.Height, GraphicsUnit.Pixel, edge);
            return copy;
        }
        catch { copy.Dispose(); throw; }
    }

    /// <summary>The small picture for the list: the one the console keeps in its PNG files, or a new one.</summary>
    internal static Bitmap? Thumb(string path, bool last = false)
    {
        using var input = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
        if (input.Length is < 24 or > Limit) return null;
        var head = new byte[Math.Min(input.Length, 8192)];
        input.ReadExactly(head);
        if (Kept(head) is { } small) return small;
        var all = new byte[input.Length];
        head.CopyTo(all, 0);
        input.ReadExactly(all, head.Length, all.Length - head.Length);
        using var full = Load(all, last);
        if (full == null) return null;
        // The top of a long page, as on the console.
        int cut = Math.Min(full.Height, Math.Max(1, full.Width * ThumbH / ThumbW));
        using var part = full.Clone(new Rectangle(0, 0, full.Width, cut), full.PixelFormat);
        int w = ThumbW, h = Math.Clamp(cut * ThumbW / full.Width, 1, ThumbH);
        return Copy(part, w, h);
    }

    private static Bitmap? Kept(ReadOnlySpan<byte> f)
    {
        if (!f.StartsWith(new byte[] { 137, 80, 78, 71, 13, 10, 26, 10 })) return null;
        for (int at = 8; at + 12 <= f.Length;)
        {
            uint n = BinaryPrimitives.ReadUInt32BigEndian(f[at..]);
            var type = f.Slice(at + 4, 4);
            if (n > f.Length - at - 12 || type.SequenceEqual("IDAT"u8)) return null;
            if (n == ThumbW * ThumbH * 2 && type.SequenceEqual("dsTH"u8))
            {
                var bits = new int[ThumbW * ThumbH];
                for (int i = 0; i < bits.Length; i++)
                {
                    int v = BinaryPrimitives.ReadUInt16LittleEndian(f[(at + 8 + 2 * i)..]);
                    int r = v & 31, g = v >> 5 & 31, b = v >> 10 & 31;
                    if ((v & 0x8000) != 0) bits[i] = 255 << 24 | (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2);
                }
                var bmp = new Bitmap(ThumbW, ThumbH, PixelFormat.Format32bppPArgb);
                var data = bmp.LockBits(new Rectangle(0, 0, ThumbW, ThumbH), ImageLockMode.WriteOnly, PixelFormat.Format32bppPArgb);
                Marshal.Copy(bits, 0, data.Scan0, bits.Length);
                bmp.UnlockBits(data);
                return bmp;
            }
            at += (int)n + 12;
        }
        return null;
    }

    /// <summary>A picture as the console takes it for a stamp: at most 64 x 64, eight bits, clear or solid.</summary>
    internal static byte[] Stamp(byte[] data)
    {
        if (data.Length < 8 || !data.AsSpan(1, 3).SequenceEqual("PNG"u8)) throw new DrawerError("PNG 그림만 넣을 수 있습니다.", "Only PNG pictures can be added.");
        using var full = Load(data) ?? throw new DrawerError("그림을 읽지 못했습니다.", "The picture could not be read.");
        int most = Math.Max(full.Width, full.Height), side = DrawerStore.StampSide;
        int w = most > side ? Math.Max(1, (int)Math.Round((double)full.Width * side / most)) : full.Width;
        int h = most > side ? Math.Max(1, (int)Math.Round((double)full.Height * side / most)) : full.Height;
        using var small = Copy(full, w, h);
        using var clean = new Bitmap(w, h, PixelFormat.Format32bppArgb);
        bool any = false;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                var c = small.GetPixel(x, y);
                bool on = c.A >= 128;
                any |= on;
                clean.SetPixel(x, y, on ? Color.FromArgb(255, c) : Color.Empty);
            }
        if (!any) throw new DrawerError("비어 있는 그림입니다.", "The picture is empty.");
        using var output = new MemoryStream();
        clean.Save(output, ImageFormat.Png);
        return output.ToArray();
    }
}

// A GIF film. Frames are decoded in order when they are shown, so that a long
// one needs no more memory than a short one.
internal sealed class NoteFilm : IDisposable
{
    private readonly MemoryStream data;
    private readonly Image image;
    private readonly int[] until;       // milliseconds at which a page ends
    private int shown = -1;
    public int Count => until.Length;
    public int Total => until[^1];
    public bool Loops { get; }
    public Size Size => image.Size;

    private NoteFilm(MemoryStream data, Image image)
    {
        this.data = data;
        this.image = image;
        int n = Math.Clamp(image.GetFrameCount(FrameDimension.Time), 1, 4096);
        until = new int[n];
        byte[] times = [];
        // Without the block for loops a program shows the film once.
        foreach (int id in image.PropertyIdList)
            if (id == 0x5100) times = image.GetPropertyItem(id)?.Value ?? [];
            else if (id == 0x5101) Loops = true;
        for (int i = 0, t = 0; i < n; i++)
        {
            int hundredths = 4 * i + 4 <= times.Length ? BinaryPrimitives.ReadInt32LittleEndian(times.AsSpan(4 * i)) : 10;
            until[i] = t = Math.Min(t + (hundredths is < 2 or > 6000 ? 100 : 10 * hundredths), 100_000_000);
        }
    }

    public static NoteFilm? Open(byte[] file)
    {
        if (file.Length > NotePicture.Limit || NotePicture.Measure(file) is not { Width: <= 2048, Height: <= 2048 } || file[0] != 'G') return null;
        var data = new MemoryStream(file, false);
        Image? image = null;
        try
        {
            image = Image.FromStream(data, false, true);
            var film = new NoteFilm(data, image);
            film.Show(0);
            return film;
        }
        catch (Exception e) when (e is ArgumentException or ExternalException or OutOfMemoryException or InvalidOperationException)
        {
            image?.Dispose();
            data.Dispose();
            return null;
        }
    }

    public int PageAt(int milliseconds)
    {
        int i = Array.BinarySearch(until, milliseconds + 1);
        return Math.Clamp(i < 0 ? ~i : i, 0, Count - 1);
    }
    public int StartOf(int page) => page <= 0 ? 0 : until[Math.Min(page, Count) - 1];

    /// <summary>The picture of a page. It is only valid until the next one.</summary>
    public Image Show(int page)
    {
        page = Math.Clamp(page, 0, Count - 1);
        if (page == shown) return image;
        // A damaged page leaves the last good one.
        try { image.SelectActiveFrame(FrameDimension.Time, page); }
        catch (Exception e) when (e is ArgumentException or ExternalException or OutOfMemoryException) { if (shown < 0) throw; }
        shown = page;
        return image;
    }
    public void Dispose() { image.Dispose(); data.Dispose(); }
}

// The length of a recording and its loudest places. Mono PCM with 16 bits and
// IMA ADPCM, the two forms the console writes.
internal sealed record NoteSound(double Seconds, byte[] Peaks)
{
    internal const int Columns = 240;
    private static readonly int[] Steps = MakeSteps();
    private static readonly int[] Turn = [-1, -1, -1, -1, 2, 4, 6, 8];
    private static int[] MakeSteps()
    {
        int[] s = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
            157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707,
            1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
            15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767];
        return s;
    }

    public static NoteSound? Read(string path, CancellationToken stop = default)
    {
        using var input = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete, 65536);
        long size = input.Length;
        if (size is < 44 or > int.MaxValue) return null;
        var head = new byte[Math.Min(size, 4096)];
        input.ReadExactly(head);
        if (!head.AsSpan().StartsWith("RIFF"u8) || !head.AsSpan(8, 4).SequenceEqual("WAVE"u8)) return null;
        int tag = 0, channels = 0, rate = 0, block = 0, bits = 0, per = 0;
        long start = 0, bytes = 0, frames = 0;
        for (long at = 12; at + 8 <= head.Length;)
        {
            var c = head.AsSpan((int)at);
            uint n = BinaryPrimitives.ReadUInt32LittleEndian(c[4..]);
            if (c.StartsWith("data"u8)) { start = at + 8; bytes = Math.Min(n, size - start); break; }
            if (c.StartsWith("fmt "u8) && n >= 16 && c.Length >= 24)
            {
                tag = BinaryPrimitives.ReadUInt16LittleEndian(c[8..]);
                channels = BinaryPrimitives.ReadUInt16LittleEndian(c[10..]);
                rate = BinaryPrimitives.ReadInt32LittleEndian(c[12..]);
                block = BinaryPrimitives.ReadUInt16LittleEndian(c[20..]);
                bits = BinaryPrimitives.ReadUInt16LittleEndian(c[22..]);
                if (n >= 20 && c.Length >= 28) per = BinaryPrimitives.ReadUInt16LittleEndian(c[26..]);
            }
            else if (c.StartsWith("fact"u8) && n >= 4 && c.Length >= 12) frames = BinaryPrimitives.ReadUInt32LittleEndian(c[8..]);
            at += 8 + (long)n + (n & 1);
        }
        if (start == 0 || bytes <= 0 || channels != 1 || rate is < 4000 or > 192_000) return null;
        long whole;
        if (tag == 1 && bits == 16 && block == 2) { per = 0; whole = bytes / 2; }
        else if (tag == 0x11 && bits == 4 && block is >= 8 and <= 4096 && per >= 1 && per <= (block - 4) * 2 + 1)
        {
            long most = bytes / block * per;
            whole = frames > 0 ? Math.Min(frames, most) : most;
        }
        else return null;
        if (whole <= 0) return null;
        var peaks = new byte[Columns];
        void Loud(long at, int v)
        {
            int k = (int)(at * Columns / whole);
            v = Math.Min(127, Math.Abs(v) >> 8);
            if (k < Columns && v > peaks[k]) peaks[k] = (byte)v;
        }
        input.Position = start;
        if (tag == 1)
        {
            var piece = new byte[65536];
            for (long at = 0; at < whole;)
            {
                stop.ThrowIfCancellationRequested();
                int n = input.Read(piece, 0, (int)Math.Min(piece.Length, (whole - at) * 2)) & ~1;
                if (n <= 0) break;
                for (int i = 0; i < n; i += 2) Loud(at++, BinaryPrimitives.ReadInt16LittleEndian(piece.AsSpan(i)));
            }
        }
        else
        {
            var b = new byte[block];
            for (long at = 0; at < whole;)
            {
                stop.ThrowIfCancellationRequested();
                if (input.ReadAtLeast(b, block, false) < block) break;
                int value = BinaryPrimitives.ReadInt16LittleEndian(b), index = Math.Clamp((int)b[2], 0, 88);
                Loud(at, value);
                long k = at + 1, end = Math.Min(at + per, whole);
                for (int i = 4; i < block && k < end; i++)
                    for (int half = 0; half < 2 && k < end; half++, k++)
                    {
                        int code = half == 0 ? b[i] & 15 : b[i] >> 4, step = Steps[index], d = step >> 3;
                        if ((code & 4) != 0) d += step;
                        if ((code & 2) != 0) d += step >> 1;
                        if ((code & 1) != 0) d += step >> 2;
                        value = Math.Clamp((code & 8) != 0 ? value - d : value + d, -32768, 32767);
                        index = Math.Clamp(index + Turn[code & 7], 0, 88);
                        Loud(k, value);
                    }
                at += per;
            }
        }
        return new((double)whole / rate, peaks);
    }
}

// A mixtape: an M3U8 list with the label in comment lines (studio/tape_list).
internal sealed record TapeList(string Title, string Kind, string Date, int Color, int Split, List<TapeList.Song> Songs)
{
    internal sealed record Song(string Path, string Title, string Artist, int Seconds);
    internal const int Most = 65535;

    public static TapeList? Read(byte[] raw, int most = Most)
    {
        if (raw.Length > DrawerStore.TapeLimit) return null;
        string text;
        try { text = new UTF8Encoding(false, true).GetString(raw); }
        catch (DecoderFallbackException) { return null; }
        string title = "", kind = "", date = "", song = "", artist = "";
        int color = 0, split = -1, seconds = 0;
        var songs = new List<Song>();
        foreach (var line in text.TrimStart('\ufeff').Split('\n', '\r'))
        {
            string s = line.Trim(' ', '\t');
            if (s.Length == 0) continue;
            if (s[0] != '#')
            {
                if (songs.Count >= most) return null;
                songs.Add(new(s, song, artist, seconds));
                song = artist = "";
                seconds = 0;
            }
            else if (songs.Count == 0 && s.StartsWith("#PLAYLIST:", StringComparison.Ordinal)) title = s[10..].Trim();
            else if (songs.Count == 0 && s.StartsWith("#DSI-TAPE:", StringComparison.Ordinal))
            {
                // "kind=C60,side=A,color=2,date=anything, commas too"
                string rest = s[10..];
                int at = rest.StartsWith("date=", StringComparison.Ordinal) ? 0 : rest.IndexOf(",date=", StringComparison.Ordinal) + 1;
                if (at > 0 || rest.StartsWith("date=", StringComparison.Ordinal)) { date = rest[(at + 5)..].Trim(); rest = rest[..at]; }
                foreach (var part in rest.Split(','))
                    if (part.StartsWith("kind=", StringComparison.Ordinal)) kind = part[5..].StartsWith("C90") ? "C90" : part[5..].StartsWith("CD") ? "CD" : "C60";
                    else if (part.StartsWith("color=", StringComparison.Ordinal) && part.Length > 6 && part[6] is >= '0' and <= '3') color = part[6] - '0';
            }
            else if (s.StartsWith("#DSI-SIDE:B", StringComparison.Ordinal) && split < 0) split = songs.Count;
            else if (s.StartsWith("#EXTART:", StringComparison.Ordinal)) artist = s[8..].Trim();
            else if (s.StartsWith("#EXTINF:", StringComparison.Ordinal))
            {
                int comma = s.IndexOf(',');
                string number = comma < 0 ? s[8..] : s[8..comma];
                int digits = 0;
                while (digits < number.Length && digits < 7 && char.IsAsciiDigit(number[digits])) digits++;
                seconds = digits > 0 ? int.Parse(number[..digits]) : 0;
                if (comma >= 0) song = s[(comma + 1)..].Trim();
            }
        }
        return new(title, kind, date, color, split < 0 || kind == "CD" ? songs.Count : split, songs);
    }

    // Only the line of the title changes. A list that is not UTF-8 keeps its bytes.
    internal static byte[] WithTitle(byte[] raw, string title)
    {
        if (Read(raw) == null) return raw;
        title = title.Replace('\n', ' ').Replace('\r', ' ');
        while (Encoding.UTF8.GetByteCount(title) > 95) title = title[..^(char.IsLowSurrogate(title[^1]) ? 2 : 1)];
        var line = Encoding.UTF8.GetBytes("#PLAYLIST:" + title);
        int at = raw.AsSpan().StartsWith("\ufeff"u8) ? 3 : 0, insert = at;
        for (int s = at; s < raw.Length;)
        {
            int n = raw.AsSpan(s).IndexOfAny((byte)'\n', (byte)'\r'), e = n < 0 ? raw.Length : s + n;
            var part = raw.AsSpan(s..e).Trim(" \t"u8);
            if (part.StartsWith("#PLAYLIST:"u8)) return [.. raw[..s], .. line, .. raw[e..]];
            if (part.Length > 0 && part[0] != '#') break;
            s = e + 1;
            if (e + 1 < raw.Length && raw[e] == '\r' && raw[e + 1] == '\n') s++;
            if (part.SequenceEqual("#EXTM3U"u8)) insert = Math.Min(s, raw.Length);
        }
        byte[] end = raw.AsSpan().IndexOf("\r\n"u8) >= 0 ? "\r\n"u8.ToArray() : "\n"u8.ToArray();
        byte[] first = insert > at && raw[insert - 1] is not ((byte)'\n' or (byte)'\r') ? end : [];
        return [.. raw[..insert], .. first, .. line, .. end, .. raw[insert..]];
    }
}

// What the list shows of a note and what a search looks at.
internal static class NoteWords
{
    // The console puts "[ ] " and "[x] " before the lines of a check list.
    internal static int Check(string s) => s.Length > 3 && s[0] == '[' && s[2] == ']' && s[3] == ' ' ? s[1] == ' ' ? 1 : s[1] == 'x' ? 2 : 0 : 0;

    internal static string First(string text)
    {
        int at = 0;
        while (at < text.Length && text[at] is '\n' or ' ' or '\t') at++;
        int end = text.IndexOf('\n', at);
        string line = (end < 0 ? text[at..] : text[at..end]).TrimEnd();
        if (Check(line + " ") > 0) line = line.Length > 4 ? line[4..] : "";
        if (line.Length > 160) line = line[..(char.IsHighSurrogate(line[159]) ? 159 : 160)];
        return line.Replace('\t', ' ');
    }

    /// <summary>Fills Head and Words. A file that cannot be read has none.</summary>
    internal static void Fill(DrawerStore store, Note n)
    {
        string head = "", words = "";
        try
        {
            string end = Path.GetExtension(n.File).ToLowerInvariant();
            if (n.Kind == NoteKind.Tape)
            {
                var list = TapeList.Read(DrawerStore.ReadSmall(store.Full(n.File), DrawerStore.TapeLimit));
                head = list?.Title ?? "";
                n.Songs = list?.Songs.Count ?? -1;
                if (list != null) words = string.Join('\n', list.Songs.Select(s => s.Title.Length > 0 ? s.Title + " " + s.Artist : s.Path));
            }
            else
            {
                string? file = end is ".txt" or ".md" ? n.File : n.Kind == NoteKind.Diary ? DrawerStore.Second(n.File, n.Kind) : null;
                if (file != null && (file == n.File || store.Taken(file)))
                    words = NoteText.Read(DrawerStore.ReadSmall(store.Full(file), 4 * DrawerStore.TextLimit))?.Text ?? "";
                head = First(words);
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        n.Words = words;
        n.Head = head;
    }
}
