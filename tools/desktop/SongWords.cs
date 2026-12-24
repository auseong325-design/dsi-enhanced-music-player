using System.Globalization;
using System.Text;
using System.Text.RegularExpressions;

namespace DsiMusic.Desktop;

// Words for a song that some player of this PC plays: from the songs of the
// library and from a folder of .lrc files that the user has chosen. Never from
// the internet.
internal sealed partial class SongWords(Func<string, uint> lengthOf)
{
    internal readonly record struct Track(string Path, string Title, string Artist);
    private sealed record Sheet(string Path, SongMatch.Names Names, uint Length);
    internal const int MaxSheets = 20000;
    private const long Fresh = 60_000;

    private string folder = "";
    private List<Sheet> sheets = [];
    private long readAt;
    private readonly Lock one = new();

    [GeneratedRegex(@"^\s*\[(ti|ar|length)\s*:\s*([^\]]*)\]", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant | RegexOptions.Multiline)]
    private static partial Regex Tag();

    internal SongLyrics? Find(string title, string artist, uint length, IReadOnlyList<Track> library, string lrcFolder, CancellationToken stop)
    {
        // The search for the last song ends at its next look at stop.
        lock (one) return Search(title, artist, length, library, lrcFolder, stop);
    }
    private SongLyrics? Search(string title, string artist, uint length, IReadOnlyList<Track> library, string lrcFolder, CancellationToken stop)
    {
        var song = SongMatch.Of(title, artist);
        if (song.Titles.Count == 0) return null;
        var found = new List<(int Rank, string Path, bool Sheet)>();
        foreach (var track in library)
        {
            stop.ThrowIfCancellationRequested();
            if (!Hint(song, track.Title)) continue;
            var names = SongMatch.Of(track.Title, track.Artist);
            if (!song.Titles.Overlaps(names.Titles)) continue;
            int rank = SongMatch.Rank(song, length, names, length == 0 ? 0 : lengthOf(track.Path));
            if (rank > 0) found.Add((rank, track.Path, false));
        }
        if (Best(found, length, stop) is { } own) return own;
        if (lrcFolder.Length == 0) return null;
        found.Clear();
        long now = Environment.TickCount64;
        if (folder != lrcFolder || readAt == 0 || now - readAt > Fresh)
        {
            sheets = Index(lrcFolder, sheets, folder == lrcFolder, stop);
            (folder, readAt) = (lrcFolder, now);
        }
        foreach (var sheet in sheets)
            if (SongMatch.Rank(song, length, sheet.Names, sheet.Length) is > 0 and var rank) found.Add((rank, sheet.Path, true));
        return Best(found, length, stop);
    }
    // Cheap: most titles of a library have nothing in common with the song.
    private static bool Hint(SongMatch.Names song, string title)
    {
        string key = SongMatch.Key(title);
        foreach (string t in song.Titles) if (key.Contains(t, StringComparison.Ordinal) || t.Contains(key, StringComparison.Ordinal)) return true;
        return false;
    }

    private static SongLyrics? Best(List<(int Rank, string Path, bool Sheet)> found, uint length, CancellationToken stop)
    {
        SongLyrics? plain = null;
        foreach (var (_, path, sheet) in found.OrderByDescending(f => f.Rank).Take(8))
        {
            stop.ThrowIfCancellationRequested();
            var words = sheet ? Read(path) : SongLyrics.Load(path, stop);
            // Words that go on long after the end are those of another recording.
            if (words == null || words.Timed && length > 0 && words.Lines[^1].At * 1000 > length + 2000d) continue;
            if (words.Timed) return words;
            plain ??= words;
        }
        return plain;
    }
    private static SongLyrics? Read(string path)
    {
        try { return new FileInfo(path) is { Exists: true, Length: > 0 and <= SongLyrics.MaxBytes } ? SongLyrics.Parse(SongLyrics.Decode(File.ReadAllBytes(path))) : null; }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException) { return null; }
    }

    // [ti:], [ar:] and [length:] of each file, and the name of the file itself.
    private static List<Sheet> Index(string root, List<Sheet> old, bool same, CancellationToken stop)
    {
        var known = same ? old.ToDictionary(s => s.Path, StringComparer.OrdinalIgnoreCase) : [];
        var list = new List<Sheet>();
        var head = new byte[2048];
        try
        {
            var walk = new EnumerationOptions { IgnoreInaccessible = true, RecurseSubdirectories = true, MaxRecursionDepth = 6 };
            foreach (string path in Directory.EnumerateFiles(root, "*.lrc", walk).Take(MaxSheets))
            {
                stop.ThrowIfCancellationRequested();
                if (known.TryGetValue(path, out var last)) { list.Add(last); continue; }
                try
                {
                    int got;
                    using (var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read | FileShare.Delete)) got = file.ReadAtLeast(head, head.Length, false);
                    list.Add(Describe(path, head.AsSpan(0, got)));
                }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException) { }
        return list;
    }
    private static Sheet Describe(string path, ReadOnlySpan<byte> head)
    {
        // The end may lie inside a character.
        int end = head.Length;
        if (end == 2048 && head.LastIndexOf((byte)'\n') is > 0 and var line) end = line;
        if (head.Length > 1 && head[0] + head[1] == 0xff + 0xfe) end &= ~1;
        string title = "", artist = "";
        uint length = 0;
        foreach (Match m in Tag().Matches(SongLyrics.Decode(head[..end])))
        {
            string value = m.Groups[2].Value.Trim();
            switch (m.Groups[1].Value.ToLowerInvariant())
            {
                case "ti": title = value; break;
                case "ar": artist = value; break;
                default:
                    var t = value.Split(':');
                    if (t.Length == 2 && uint.TryParse(t[0], NumberStyles.None, CultureInfo.InvariantCulture, out uint min) && min < 1000 &&
                        double.TryParse(t[1], NumberStyles.AllowDecimalPoint, CultureInfo.InvariantCulture, out double sec) && sec < 60) length = (uint)(min * 60000 + sec * 1000);
                    break;
            }
        }
        string name = System.IO.Path.GetFileNameWithoutExtension(path);
        var names = SongMatch.Of(title.Length > 0 ? title : name, artist);
        if (title.Length > 0)
        {
            var file = SongMatch.Of(name, artist);
            names.Titles.UnionWith(file.Titles);
            if (artist.Length == 0) names.Artists.UnionWith(file.Artists);
        }
        return new(path, names, length);
    }
}
