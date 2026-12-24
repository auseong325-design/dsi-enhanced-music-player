using System.Globalization;
using System.Text;

namespace DsiMusic.Desktop;

// The console's small files in _dsimusic, as arm9/source/storage.c and heard.h
// write them. Everything a sync writes to a card goes through CardDisk, so the
// tests can end it at any step.
internal static class CardDisk
{
    /// <summary>Called before every change of a file. A test throws here: from then on the card is gone.</summary>
    internal static Action<string>? Step { get => DrawerStore.Step; set => DrawerStore.Step = value; }

    internal static void Move(string from, string to) { Step?.Invoke("move"); File.Move(from, to); }
    internal static void Delete(string path)
    {
        if (!File.Exists(path)) return;
        Step?.Invoke("delete");
        File.Delete(path);
    }
    internal static void MakeFolder(string path)
    {
        if (Directory.Exists(path)) return;
        Step?.Invoke("folder");
        Directory.CreateDirectory(path);
    }
    internal static void Write(Stream output, ReadOnlySpan<byte> data)
    {
        if (Step != null)
        {
            // Half of it arrives.
            try { Step("write"); }
            catch { output.Write(data[..(data.Length / 2)]); output.Flush(); throw; }
        }
        output.Write(data);
    }
    internal static void Create(string path, ReadOnlySpan<byte> data)
    {
        Step?.Invoke("create");
        using var output = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None);
        Write(output, data);
        output.Flush(true);
    }
}

// "#DSM1 length crc" before the data; the new file is written as .tmp and read
// back, the one before stays as .bak.
internal static class CardRecord
{
    private const int Header = 24;
    private static readonly uint[] table = Enumerable.Range(0, 256).Select(i =>
    {
        uint c = (uint)i;
        for (int k = 0; k < 8; k++) c = (c & 1) != 0 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        return c;
    }).ToArray();
    internal static uint Crc(ReadOnlySpan<byte> data)
    {
        uint crc = ~0u;
        foreach (byte b in data) crc = table[(crc ^ b) & 255] ^ (crc >> 8);
        return ~crc;
    }

    private static byte[]? One(string path, int most)
    {
        var info = new FileInfo(path);
        if (!info.Exists || info.Length <= Header || info.Length > most + Header) return null;
        return Parse(File.ReadAllBytes(path), most);
    }
    /// <summary>The data of a record. Null: damaged.</summary>
    internal static byte[]? Parse(byte[] raw, int most)
    {
        if (raw.Length <= Header || raw.Length > (long)most + Header) return null;
        string head = Encoding.Latin1.GetString(raw, 0, Header);
        if (!head.StartsWith("#DSM1 ", StringComparison.Ordinal) || head[14] != ' ' || head[23] != '\n' ||
            !uint.TryParse(head.AsSpan(6, 8), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out uint length) ||
            !uint.TryParse(head.AsSpan(15, 8), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out uint crc)) return null;
        byte[] data = raw[Header..];
        return length == data.Length && Crc(data) == crc ? data : null;
    }

    /// <summary>The last whole copy. Null: there is none.</summary>
    internal static byte[]? Read(string path, int most) => One(path, most) ?? One(path + ".tmp", most) ?? One(path + ".bak", most);

    internal static void Write(string path, byte[] data)
    {
        if (data.Length == 0) throw new ArgumentException("Empty record", nameof(data));
        string fresh = path + ".tmp", old = path + ".bak";
        CardDisk.MakeFolder(Path.GetDirectoryName(path)!);
        byte[]? now = One(path, int.MaxValue - Header);
        // What a cut left as .tmp may be the only whole copy.
        if (now == null && One(fresh, int.MaxValue - Header) != null)
        {
            CardDisk.Delete(path);
            CardDisk.Move(fresh, path);
            now = [];
        }
        CardDisk.Delete(fresh);
        byte[] head = Encoding.ASCII.GetBytes($"#DSM1 {data.Length:X8} {Crc(data):X8}\n");
        CardDisk.Create(fresh, [.. head, .. data]);
        if (One(fresh, data.Length) is not { } check || !check.AsSpan().SequenceEqual(data))
            throw new DrawerError("저장한 내용이 맞지 않습니다. 카드를 확인해 주세요.", "The saved file does not match. Check the card.");
        if (now != null) { CardDisk.Delete(old); CardDisk.Move(path, old); }
        else CardDisk.Delete(path);
        CardDisk.Move(fresh, path);
    }
}

// Rules both sides follow to the byte: heard.twl.c and tests/sync/cases.
internal static class CardText
{
    internal static readonly UTF8Encoding Utf8 = new(false, true);

    // FNV-1a over the bytes; FAT names ignore ASCII case. 0 = nothing.
    internal static uint Hash(string s)
    {
        uint h = 2166136261u;
        if (s.Length == 0) return 0;
        foreach (byte b in Encoding.UTF8.GetBytes(s))
        {
            byte c = b is >= (byte)'A' and <= (byte)'Z' ? (byte)(b + 32) : b == '\\' ? (byte)'/' : b;
            h = (h ^ c) * 16777619u;
        }
        return h == 0 ? 1 : h;
    }

    // One line of at most `size` bytes with its zero, cut between characters.
    internal static string Clean(string s, int size)
    {
        byte[] raw = Encoding.UTF8.GetBytes(s);
        int n = raw.Length;
        if (n > size - 1) for (n = size - 1; n > 0 && (raw[n] & 0xc0) == 0x80;) n--;
        for (int i = 0; i < n; i++) if (raw[i] < 32 || raw[i] == 127) raw[i] = (byte)' ';
        return Encoding.UTF8.GetString(raw, 0, n);
    }

    internal static bool Number(string s, out uint v)
    {
        v = 0;
        if (s.Length is 0 or > 10 || !s.All(char.IsAsciiDigit)) return false;
        ulong x = ulong.Parse(s, CultureInfo.InvariantCulture);
        v = unchecked((uint)x);
        return x <= uint.MaxValue;
    }
    internal static bool Hex(string s, out uint v)
    {
        v = 0;
        return s.Length == 8 && s.All(char.IsAsciiHexDigit) && uint.TryParse(s, NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out v);
    }
    internal static string? Decode(ReadOnlySpan<byte> data)
    {
        try { return Utf8.GetString(data); }
        catch (DecoderFallbackException) { return null; }
    }
}

/// <summary>_dsimusic/resume.dat: the song of the PC and its position.</summary>
internal sealed class ResumePoint
{
    internal const string File = "_dsimusic/resume.dat";
    internal const int Limit = 640;
    public string Song = "", Title = "", Artist = "";
    public uint When, At, Length;
    public bool Done;

    internal static ResumePoint? Parse(ReadOnlySpan<byte> data)
    {
        if (CardText.Decode(data) is not { } text) return null;
        var r = new ResumePoint();
        uint version = 0, done = 0;
        foreach (string raw in text.Split('\n'))
        {
            string line = raw.EndsWith('\r') ? raw[..^1] : raw;
            int q = line.IndexOf('=');
            if (q < 0) continue;
            string value = line[(q + 1)..];
            switch (line[..q])
            {
                case "resume": if (!CardText.Number(value, out version)) return null; break;
                case "when": if (!CardText.Number(value, out r.When)) return null; break;
                case "at": if (!CardText.Number(value, out r.At)) return null; break;
                case "len": if (!CardText.Number(value, out r.Length)) return null; break;
                case "done": if (!CardText.Number(value, out done)) return null; break;
                case "song":
                    if (Encoding.UTF8.GetByteCount(value) >= 256) return null;
                    r.Song = CardText.Clean(value, 256);
                    break;
                case "title": r.Title = CardText.Clean(value, 96); break;
                case "artist": r.Artist = CardText.Clean(value, 64); break;
            }
        }
        r.Done = done != 0;
        if (r.Song.Contains(':') || r.Song.Contains('\\') || r.Song.StartsWith('/') || r.Song.Contains("..")) r.Song = "";
        return version == 1 && (r.Song.Length > 0 || r.Title.Length > 0) ? r : null;
    }

    internal byte[] Text() => Encoding.UTF8.GetBytes(string.Create(CultureInfo.InvariantCulture,
        $"resume=1\nwhen={When}\nat={At}\nlen={Length}\ndone={(Done ? 1 : 0)}\nsong={CardText.Clean(Song, 256)}\ntitle={CardText.Clean(Title, 96)}\nartist={CardText.Clean(Artist, 64)}\n"));

    /// <summary>What the console played last, from its own settings: path= and pos_ms= of _dsimusic.cfg.</summary>
    internal static ResumePoint? FromConsole(string card)
    {
        string path = Path.Combine(card, "_dsimusic.cfg");
        byte[]? data = CardRecord.Read(path, 8192);
        if (data == null || CardText.Decode(data) is not { } text) return null;
        var r = new ResumePoint();
        foreach (string line in text.Split('\n'))
            if (line.StartsWith("path=", StringComparison.Ordinal)) r.Song = OnCard(line[5..].TrimEnd('\r'));
            else if (line.StartsWith("pos_ms=", StringComparison.Ordinal) && !CardText.Number(line[7..].TrimEnd('\r'), out r.At)) r.At = 0;
        if (r.Song.Length == 0) return null;
        r.Title = Path.GetFileNameWithoutExtension(r.Song);
        try { r.When = DrawerStore.Minutes(System.IO.File.GetLastWriteTime(path)); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        return r;
    }

    // "sd:/Music/a.mp3" is "Music/a.mp3" from the root of the card.
    private static string OnCard(string path)
    {
        int colon = path.IndexOf(":/", StringComparison.Ordinal);
        if (colon >= 0) path = path[(colon + 2)..];
        return path.Split('/').All(DrawerStore.ValidName) ? path : "";
    }
}
