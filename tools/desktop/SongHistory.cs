using System.Globalization;
using System.Text;

namespace DsiMusic.Desktop;

// Songs heard on this PC, only while the user wants it and only on this PC:
// one UTF-8 file for each month, songs\2026-12.tsv beside the settings.
//   #songs 1
//   2026-12-23T21:04:10 <tab> seconds heard <tab> length in seconds, 0 = not known <tab> title <tab> artist <tab> album
internal static class SongHistory
{
    internal sealed record Entry(DateTime At, int Seconds, int Length, string Title, string Artist, string Album);
    private const string Head = "#songs 1", Stamp = "yyyy-MM-dd'T'HH:mm:ss";
    internal const int MaxBytes = 4 * 1024 * 1024, MaxField = 200;

    internal static string FileOf(string folder, int year, int month) =>
        Path.Combine(folder, string.Create(CultureInfo.InvariantCulture, $"{year:0000}-{month:00}.tsv"));

    /// <summary>Heard long enough to count: 30 seconds, or half of a song shorter than a minute.</summary>
    internal static bool Counts(double heardMs, uint lengthMs) => heardMs >= (lengthMs is > 0 and < 60000 ? lengthMs / 2d : 30000);

    private static string Field(string text)
    {
        var clean = new StringBuilder();
        foreach (var rune in text.EnumerateRunes())
        {
            if (clean.Length >= MaxField) break;
            clean.Append(Rune.IsControl(rune) ? " " : rune.ToString());
        }
        return clean.ToString().Trim();
    }

    internal static void Add(string folder, Entry e)
    {
        Directory.CreateDirectory(folder);
        using var file = new FileStream(FileOf(folder, e.At.Year, e.At.Month), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.Read);
        string line = string.Create(CultureInfo.InvariantCulture,
            $"{e.At.ToString(Stamp, CultureInfo.InvariantCulture)}\t{Math.Max(0, e.Seconds)}\t{Math.Max(0, e.Length)}\t{Field(e.Title)}\t{Field(e.Artist)}\t{Field(e.Album)}\n");
        if (file.Length > MaxBytes) return;
        if (file.Length == 0) line = Head + "\n" + line;
        else
        {
            // A line that a power cut left without its end.
            file.Position = file.Length - 1;
            if (file.ReadByte() != '\n') line = "\n" + line;
        }
        file.Position = file.Length;
        file.Write(Encoding.UTF8.GetBytes(line));
    }

    /// <summary>One month, oldest first. Lines that are damaged are left out.</summary>
    internal static List<Entry> Read(string folder, int year, int month)
    {
        var list = new List<Entry>();
        var file = new FileInfo(FileOf(folder, year, month));
        if (!file.Exists || file.Length > MaxBytes + 4096) return list;
        using var input = new StreamReader(new FileStream(file.FullName, FileMode.Open, FileAccess.Read, FileShare.ReadWrite), Encoding.UTF8);
        if (input.ReadLine() != Head) return list;
        while (input.ReadLine() is { } line)
        {
            var f = line.Split('\t');
            if (f.Length < 6 || !DateTime.TryParseExact(f[0], Stamp, CultureInfo.InvariantCulture, DateTimeStyles.None, out var at) ||
                at.Year != year || at.Month != month ||
                !int.TryParse(f[1], NumberStyles.None, CultureInfo.InvariantCulture, out int seconds) ||
                !int.TryParse(f[2], NumberStyles.None, CultureInfo.InvariantCulture, out int length) || f[3].Length == 0) continue;
            list.Add(new(at, seconds, length, f[3], f[4], f[5]));
        }
        return list;
    }

    private static IEnumerable<string> Files(string folder) => !Directory.Exists(folder) ? [] :
        Directory.EnumerateFiles(folder, "????-??.tsv").Where(f => Path.GetFileNameWithoutExtension(f) is { Length: 7 } n &&
            n[4] == '-' && int.TryParse(n.AsSpan(0, 4), out _) && int.TryParse(n.AsSpan(5), out _));
    internal static bool Any(string folder)
    {
        try { return Files(folder).Any(); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return false; }
    }
    /// <summary>Deletes the months written by this program, nothing else.</summary>
    internal static void Clear(string folder)
    {
        foreach (string file in Files(folder).ToArray()) File.Delete(file);
    }
}
