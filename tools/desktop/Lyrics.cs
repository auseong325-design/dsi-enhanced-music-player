using System.Buffers.Binary;
using System.Globalization;
using System.Text;

namespace DsiMusic.Desktop;

// Lyrics of one PC song: a .lrc file next to it, as on the DSi, or the text
// kept in its ID3v2 or FLAC tags. Read on a worker, immutable afterwards.
internal sealed class SongLyrics
{
    // At is in seconds. Plain text without times has -1 everywhere.
    internal readonly record struct Line(double At, string Text);
    internal const int MaxBytes = 256 * 1024, MaxLines = 2048;

    public IReadOnlyList<Line> Lines { get; }
    public bool Timed { get; }
    private SongLyrics(List<Line> lines, bool timed) { Lines = lines; Timed = timed; }

    /// <summary>The line being sung, or -1 before the first one and for plain text.</summary>
    public int Index(double seconds)
    {
        if (!Timed) return -1;
        int low = 0, high = Lines.Count - 1, found = -1;
        while (low <= high)
        {
            int mid = (low + high) / 2;
            if (Lines[mid].At <= seconds + .0005) { found = mid; low = mid + 1; }
            else high = mid - 1;
        }
        return found;
    }

    /// <summary>How far the line at index has been sung (0..1). 0 without a next line.</summary>
    public double Progress(int index, double seconds)
    {
        if (!Timed || index < 0 || index + 1 >= Lines.Count) return 0;
        double length = Lines[index + 1].At - Lines[index].At;
        return length <= 0 ? 1 : Math.Clamp((seconds - Lines[index].At) / length, 0, 1);
    }

    public static SongLyrics? Load(string song, CancellationToken cancel = default)
    {
        try
        {
            string side = Path.ChangeExtension(song, ".lrc");
            if (File.Exists(side) && new FileInfo(side).Length is > 0 and <= MaxBytes)
            {
                var own = Parse(Decode(File.ReadAllBytes(side)));
                if (own != null) return own;
            }
            cancel.ThrowIfCancellationRequested();
            return Embedded(song, cancel);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or NotSupportedException or ArgumentException)
        {
            return null;
        }
    }

    // UTF-8 or UTF-16 with a mark, else UTF-8 if it is valid, else the Korean
    // code page that lyric files of the 2000s were saved in.
    internal static string Decode(ReadOnlySpan<byte> raw)
    {
        if (raw.StartsWith(new byte[] { 0xff, 0xfe })) return Encoding.Unicode.GetString(raw[2..]);
        if (raw.StartsWith(new byte[] { 0xfe, 0xff })) return Encoding.BigEndianUnicode.GetString(raw[2..]);
        if (raw.StartsWith(new byte[] { 0xef, 0xbb, 0xbf })) raw = raw[3..];
        try { return new UTF8Encoding(false, true).GetString(raw); }
        catch (DecoderFallbackException) { }
        Encoding.RegisterProvider(CodePagesEncodingProvider.Instance);
        return Encoding.GetEncoding(949).GetString(raw);
    }

    /// <summary>LRC when any line carries a time, else plain text. Null without a line.</summary>
    internal static SongLyrics? Parse(string text)
    {
        var timed = new List<Line>();
        var plain = new List<Line>();
        double shift = 0;
        Span<double> times = stackalloc double[16];
        foreach (var each in text.AsSpan().EnumerateLines())
        {
            var line = each.Trim("\0\ufeff \t");
            if (line.StartsWith("[offset:", StringComparison.OrdinalIgnoreCase) && line.EndsWith("]"))
            {
                if (int.TryParse(line[8..^1].Trim(), NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out int ms))
                    shift = ms / 1000d;
                continue;
            }
            int n = 0;
            while (n < times.Length && Stamp(line, '[', ']', out double at, out var tail)) { times[n++] = at; line = tail.TrimStart(); }
            string words = Words(line);
            if (n == 0)
            {
                // [ti:], [ar:] and the like describe the file. Other brackets are lyrics.
                bool note = line.Length > 3 && line[0] == '[' && line[^1] == ']' && line.IndexOf(':') is > 1 and < 8 &&
                            char.IsAsciiLetter(line[1]);
                if (!note && plain.Count < MaxLines) plain.Add(new(-1, words));
            }
            for (int i = 0; i < n && timed.Count < MaxLines; i++) timed.Add(new(times[i], words));
        }
        if (timed.Count > 0)
            return new(timed.Select(l => l with { At = Math.Max(0, l.At - shift) }).OrderBy(l => l.At).ToList(), true);
        while (plain.Count > 0 && plain[^1].Text.Length == 0) plain.RemoveAt(plain.Count - 1);
        while (plain.Count > 0 && plain[0].Text.Length == 0) plain.RemoveAt(0);
        return plain.Count > 0 ? new(plain, false) : null;
    }

    // Word times inside a line (<mm:ss.xx>) are dropped: one line at a time is lit.
    private static string Words(ReadOnlySpan<char> line)
    {
        if (line.IndexOf('<') < 0) return line.ToString();
        var text = new StringBuilder(line.Length);
        while (line.Length > 0)
        {
            if (line[0] == '<' && Stamp(line, '<', '>', out _, out var tail)) { line = tail; continue; }
            text.Append(line[0]);
            line = line[1..];
        }
        return text.ToString().Trim();
    }

    // [mm:ss], [mm:ss.x], [mm:ss.xx], [mm:ss.xxx] and [mm:ss:xx], like the DSi.
    private static bool Stamp(ReadOnlySpan<char> s, char open, char close, out double at, out ReadOnlySpan<char> tail)
    {
        at = 0;
        tail = s;
        int end = s.IndexOf(close);
        if (s.Length < 6 || s[0] != open || end is < 5 or > 16) return false;
        var body = s[1..end];
        int colon = body.IndexOf(':');
        if (colon < 1 || !Digits(body[..colon], out int minutes) || minutes > 5999) return false;
        var rest = body[(colon + 1)..];
        int dot = rest.IndexOfAny('.', ':');
        var fraction = dot < 0 ? default : rest[(dot + 1)..];
        if (!Digits(dot < 0 ? rest : rest[..dot], out int seconds) || seconds >= 60) return false;
        double part = 0, unit = .1;
        foreach (char c in fraction)
        {
            if (!char.IsAsciiDigit(c)) return false;
            part += (c - '0') * unit;
            unit /= 10;
        }
        at = minutes * 60 + seconds + part;
        tail = s[(end + 1)..];
        return true;
    }
    private static bool Digits(ReadOnlySpan<char> s, out int value) =>
        int.TryParse(s, NumberStyles.None, CultureInfo.InvariantCulture, out value);

    private static SongLyrics? Embedded(string song, CancellationToken cancel)
    {
        using var input = File.Open(song, FileMode.Open, FileAccess.Read, FileShare.Read);
        Span<byte> head = stackalloc byte[10];
        if (input.Length < 10) return null;
        input.ReadExactly(head);
        if (head[..3].SequenceEqual("ID3"u8) && head[3] is 3 or 4 && (head[5] & 0xc0) == 0)
        {
            long end = Math.Min(input.Length, 10 + Sync(head[6..]));
            bool v4 = head[3] == 4;
            SongLyrics? text = null;
            for (int i = 0; i < 256 && input.Position + 10 <= end; i++)
            {
                cancel.ThrowIfCancellationRequested();
                input.ReadExactly(head);
                int size = v4 ? Sync(head[4..8]) : BinaryPrimitives.ReadInt32BigEndian(head[4..]);
                if (size <= 0 || size > end - input.Position) break;
                bool synced = head[..4].SequenceEqual("SYLT"u8);
                if ((!synced && !head[..4].SequenceEqual("USLT"u8)) || head[9] != 0 || size > MaxBytes)
                {
                    input.Position += size;
                    continue;
                }
                var frame = new byte[size];
                input.ReadExactly(frame);
                if (synced) { if (Synced(frame) is { } lines) return lines; }
                else text ??= Unsynced(frame);
                if (text is { Timed: true }) return text;
            }
            return text;
        }
        if (!head[..4].SequenceEqual("fLaC"u8)) return null;
        input.Position = 4;
        for (int i = 0; i < 128 && input.Position + 4 <= input.Length; i++)
        {
            cancel.ThrowIfCancellationRequested();
            input.ReadExactly(head[..4]);
            int size = (head[1] << 16) | (head[2] << 8) | head[3];
            if (size > input.Length - input.Position) break;
            if ((head[0] & 127) == 4 && size is > 0 and <= 4 * MaxBytes)
            {
                var block = new byte[size];
                input.ReadExactly(block);
                return Comments(block);
            }
            if ((head[0] & 128) != 0) break;
            input.Position += size;
        }
        return null;
    }

    // USLT: encoding, language, description, text.
    private static SongLyrics? Unsynced(ReadOnlySpan<byte> frame)
    {
        if (frame.Length < 6) return null;
        int start = End(frame, 4, frame[0]);
        return start < 0 ? null : Parse(Text(frame[start..], frame[0]));
    }

    // SYLT: encoding, language, unit of the times, content type, description,
    // then text and time in turn. Only milliseconds can be used without a decoder.
    private static SongLyrics? Synced(ReadOnlySpan<byte> frame)
    {
        if (frame.Length < 12 || frame[4] != 2 || frame[5] != 1) return null;
        int at = End(frame, 6, frame[0]);
        var lines = new List<Line>();
        while (at >= 0 && at < frame.Length && lines.Count < MaxLines)
        {
            int next = End(frame, at, frame[0]);
            if (next < 0 || next + 4 > frame.Length) break;
            uint ms = BinaryPrimitives.ReadUInt32BigEndian(frame[next..]);
            string words = Text(frame[at..next], frame[0]);
            bool fresh = lines.Count == 0 || words.StartsWith('\n') || words.StartsWith('\r');
            words = words.Trim('\0', '\r', '\n');
            // Some writers store syllables and mark a new line with a break.
            if (fresh || !Syllables(frame)) lines.Add(new(ms / 1000d, words.Trim()));
            else lines[^1] = lines[^1] with { Text = lines[^1].Text + words };
            at = next + 4;
        }
        return lines.Count > 0 ? new(lines.OrderBy(l => l.At).ToList(), true) : null;
    }
    private static bool Syllables(ReadOnlySpan<byte> frame) =>
        frame[0] is 0 or 3 ? frame[6..].Contains((byte)'\n') : frame[6..].IndexOf(new byte[] { 0, (byte)'\n' }) >= 0 ||
                                                               frame[6..].IndexOf(new byte[] { (byte)'\n', 0 }) >= 0;

    // The position after the terminator of a string that starts at 'at'.
    private static int End(ReadOnlySpan<byte> data, int at, byte encoding)
    {
        if (encoding is 0 or 3)
        {
            int n = data[at..].IndexOf((byte)0);
            return n < 0 ? -1 : at + n + 1;
        }
        for (; at + 1 < data.Length; at += 2) if (data[at] == 0 && data[at + 1] == 0) return at + 2;
        return -1;
    }
    private static string Text(ReadOnlySpan<byte> raw, byte encoding) => (encoding switch
    {
        // Players of that time wrote the local code page and called it Latin-1.
        0 => Decode(raw.TrimEnd((byte)0)),
        1 when raw.Length > 1 && raw[0] == 0xfe && raw[1] == 0xff => Encoding.BigEndianUnicode.GetString(raw),
        2 => Encoding.BigEndianUnicode.GetString(raw),
        1 => Encoding.Unicode.GetString(raw),
        _ => Encoding.UTF8.GetString(raw)
    }).Trim('\0', '\ufeff');

    private static SongLyrics? Comments(ReadOnlySpan<byte> data)
    {
        static bool Chunk(ref ReadOnlySpan<byte> from, out ReadOnlySpan<byte> item)
        {
            item = default;
            if (from.Length < 4) return false;
            int size = BinaryPrimitives.ReadInt32LittleEndian(from);
            if (size < 0 || size > from.Length - 4) return false;
            item = from.Slice(4, size);
            from = from[(4 + size)..];
            return true;
        }
        if (!Chunk(ref data, out _) || data.Length < 4) return null;
        int count = BinaryPrimitives.ReadInt32LittleEndian(data);
        data = data[4..];
        SongLyrics? best = null;
        for (int i = 0; i < Math.Min(count, 1024) && Chunk(ref data, out var pair); i++)
        {
            int split = pair.IndexOf((byte)'=');
            if (split <= 0 || pair.Length > MaxBytes) continue;
            if (Encoding.ASCII.GetString(pair[..split]).ToUpperInvariant() is not
                ("LYRICS" or "SYNCEDLYRICS" or "UNSYNCEDLYRICS" or "UNSYNCED LYRICS")) continue;
            var found = Parse(Encoding.UTF8.GetString(pair[(split + 1)..]));
            if (found != null && (best == null || (found.Timed && !best.Timed))) best = found;
        }
        return best;
    }
    private static int Sync(ReadOnlySpan<byte> raw) =>
        ((raw[0] & 127) << 21) | ((raw[1] & 127) << 14) | ((raw[2] & 127) << 7) | (raw[3] & 127);
}
