using System.Globalization;
using System.Text;

namespace DsiMusic.Desktop;

// What was heard in a month, on the console and on this PC. The format and the
// rules are those of player/arm9/source/heard.h.
internal sealed class HeardMonth(int year, int month)
{
    internal const int Rows = 500, Bytes = 60000, Room = 1000, Marks = 200;
    internal sealed class Row
    {
        public uint Me, Count, Days, Last, Length, Cue;
        public string Path = "", Title = "", Artist = "";
        internal uint PathHash, TitleHash, ArtistHash;
        internal Row Clone() => (Row)MemberwiseClone();
    }
    internal sealed record Top(Row Song, uint Count, uint Days, uint Last);

    public int Year { get; } = year;
    public int Month { get; } = month;
    public List<Row> Songs { get; } = [];
    /// <summary>The sides that deleted their history. They have no rows here any more.</summary>
    public SortedSet<uint> Gone { get; } = [];
    public bool Changed { get; private set; }

    internal static string FileOf(int year, int month) => $"_dsimusic/heard/{year:0000}-{month:00}.dat";
    private string Head => string.Create(CultureInfo.InvariantCulture, $"#heard 1 {Year:0000}-{Month:00}");

    // The path decides first, then title, artist and length. Without an artist
    // the length has to be the same and known, or there is no path to go by.
    private static bool SamePath(Row a, Row b) => a.PathHash != 0 && a.PathHash == b.PathHash && a.Cue == b.Cue;
    private static bool SameName(Row a, Row b)
    {
        if (a.TitleHash == 0 || a.TitleHash != b.TitleHash || a.ArtistHash != b.ArtistHash) return false;
        uint d = a.Length > b.Length ? a.Length - b.Length : b.Length - a.Length;
        return a.ArtistHash != 0 ? d <= 2 || a.Length == 0 || b.Length == 0 : d == 0 && (a.Length != 0 || a.PathHash == 0 && b.PathHash == 0);
    }

    /// <summary>Adds the rows of a file. False: not such a file, another month or a later version.</summary>
    public bool Merge(ReadOnlySpan<byte> text)
    {
        int end = text.IndexOf((byte)'\n');
        if (!text[..(end < 0 ? text.Length : end)].SequenceEqual(Encoding.ASCII.GetBytes(Head))) return false;
        while (end >= 0)
        {
            text = text[(end + 1)..];
            if (text.Length == 0) break;
            end = text.IndexOf((byte)'\n');
            var line = end < 0 ? text : text[..end];
            if (Mark(line) is { } gone) Forget(gone);
            else if (Read(line) is { } row) Put(row, false, Room);
        }
        return true;
    }
    public void Merge(HeardMonth other)
    {
        foreach (uint me in other.Gone.ToArray()) Forget(me);
        foreach (var row in other.Songs.ToArray()) Put(row.Clone(), false);
    }

    /// <summary>Side me deleted its history: a mark for it, and no rows of it from now on.</summary>
    public void Forget(uint me)
    {
        if (me == 0 || !Gone.Add(me)) return;
        // Of too many the same ones stay on both sides.
        if (Gone.Count > Marks)
        {
            uint last = Gone.Max;
            Gone.Remove(last);
            if (last == me) return;
        }
        Songs.RemoveAll(r => r.Me == me);
        Changed = true;
    }

    /// <summary>The marks and rows that the other one does not have as they are here.</summary>
    public HeardMonth Without(HeardMonth other)
    {
        var known = other.Songs.Select(Line).ToHashSet();
        var m = new HeardMonth(Year, Month);
        m.Gone.UnionWith(Gone.Except(other.Gone));
        foreach (var r in Songs) if (!known.Contains(Line(r))) m.Songs.Add(r.Clone());
        return m;
    }

    private static uint? Mark(ReadOnlySpan<byte> line) => line.StartsWith("gone\t"u8) && CardText.Decode(line) is { } text &&
        CardText.Hex(text.Split('\t')[1], out uint me) ? me : null;
    private static Row? Read(ReadOnlySpan<byte> line)
    {
        if (CardText.Decode(line) is not { } text) return null;
        var f = text.Split('\t');
        var r = new Row();
        if (f.Length < 9 || !CardText.Hex(f[0], out r.Me) || !CardText.Number(f[1], out r.Count) || !CardText.Hex(f[2], out r.Days) ||
            !CardText.Number(f[3], out r.Last) || !CardText.Number(f[4], out r.Length) || !CardText.Number(f[5], out r.Cue)) return null;
        if (r.Me == 0 || r.Count is 0 or > 65535 || Encoding.UTF8.GetByteCount(f[6]) >= 256) return null;
        r.Days &= 0x7fffffff;
        Name(r, f[6], f[7], f[8]);
        return r.PathHash == 0 && r.TitleHash == 0 ? null : r;
    }
    private static void Name(Row r, string path, string title, string artist)
    {
        r.PathHash = CardText.Hash(r.Path = CardText.Clean(path, 256));
        r.TitleHash = CardText.Hash(r.Title = CardText.Clean(title, 96));
        r.ArtistHash = CardText.Hash(r.Artist = CardText.Clean(artist, 64));
    }

    /// <summary>One more time heard.</summary>
    public void Add(uint me, string path, uint cue, string title, string artist, uint length, uint now)
    {
        if (DrawerStore.Clock(now) is not { } t || me == 0) return;
        var r = new Row { Me = me, Count = 1, Days = 1u << (t.Day - 1), Last = now, Length = length, Cue = cue };
        Name(r, Encoding.UTF8.GetByteCount(path) < 256 ? path : "", title, artist);
        if (r.PathHash != 0 || r.TitleHash != 0) Put(r, true);
    }

    private void Put(Row r, bool more, int room = int.MaxValue)
    {
        if (Gone.Contains(r.Me)) return;
        var old = Songs.Find(s => s.Me == r.Me && SamePath(s, r)) ?? Songs.Find(s => s.Me == r.Me && SameName(s, r));
        if (old == null)
        {
            if (Songs.Count == room) Trim();       // as the console has to; no file of ours has that many
            Songs.Add(r);
            Changed = true;
            return;
        }
        bool other = false;
        uint count = more ? Math.Min(old.Count + r.Count, 65535) : Math.Max(old.Count, r.Count), days = old.Days | r.Days;
        if (count != old.Count || days != old.Days) Changed = true;
        (old.Count, old.Days) = (count, days);
        if (r.Last <= old.Last) return;
        Changed = true;
        old.Last = r.Last;
        if (r.Length != 0 && r.Length != old.Length) { old.Length = r.Length; other = true; }
        if (r.PathHash != 0 && (r.PathHash != old.PathHash || r.Cue != old.Cue)) { (old.Path, old.PathHash, old.Cue) = (r.Path, r.PathHash, r.Cue); other = true; }
        if (r.TitleHash != 0 && r.TitleHash != old.TitleHash) { (old.Title, old.TitleHash) = (r.Title, r.TitleHash); other = true; }
        if (r.ArtistHash != 0 && r.ArtistHash != old.ArtistHash) { (old.Artist, old.ArtistHash) = (r.Artist, r.ArtistHash); other = true; }
        if (other) Settle(Songs.IndexOf(old));
    }

    // A row got another name and may now be the same song as a second one. The
    // larger count stays: a sum would count twice on the other side.
    private void Settle(int i)
    {
        for (int k = 0; k < Songs.Count; k++)
        {
            Row a = Songs[i], b = Songs[k];
            if (k == i || a.Me != b.Me || !(SamePath(a, b) || SameName(a, b))) continue;
            var r = (a.Last >= b.Last ? a : b).Clone();
            r.Count = Math.Max(a.Count, b.Count);
            r.Days = a.Days | b.Days;
            int first = Math.Min(i, k);
            Songs[first] = r;
            Songs.RemoveAt(Math.Max(i, k));
            i = first;
            k = -1;
        }
    }

    private static string Line(Row r) => string.Create(CultureInfo.InvariantCulture,
        $"{r.Me:x8}\t{r.Count}\t{r.Days:x8}\t{r.Last}\t{r.Length}\t{r.Cue}\t{r.Path}\t{r.Title}\t{r.Artist}\n");

    private static int Size(Row r) => Encoding.UTF8.GetByteCount(Line(r));
    private int Start => Head.Length + 1 + 14 * Gone.Count;

    // What has room, as the console chooses it: the sides take turns, and each keeps by turns the
    // song it heard last and the one it heard most of those left. The rows that stay keep their order.
    private void Trim()
    {
        var turns = new List<(int Turn, Row Song)>();
        foreach (var side in Songs.GroupBy(r => r.Me))
        {
            var last = new Queue<Row>(BySong(side.OrderByDescending(r => r.Last).ThenByDescending(r => r.Count)));
            var most = new Queue<Row>(BySong(side.OrderByDescending(r => r.Count).ThenByDescending(r => r.Last)));
            var taken = new HashSet<Row>();
            for (int turn = 0, n = last.Count; turn < n; turn++)
            {
                var from = turn % 2 == 0 ? last : most;
                Row r;
                do r = from.Dequeue(); while (!taken.Add(r));
                turns.Add((turn, r));
            }
        }
        int total = Start;
        var kept = turns.OrderBy(t => t.Turn).ThenBy(t => t.Song.Me).Select(t => t.Song).Take(Rows).TakeWhile(r => (total += Size(r)) <= Bytes).ToHashSet();
        Songs.RemoveAll(r => !kept.Contains(r));
    }
    // No two rows of a side are the same in all of these.
    private static IEnumerable<Row> BySong(IOrderedEnumerable<Row> rows) =>
        rows.ThenBy(r => r.PathHash).ThenBy(r => r.TitleHash).ThenBy(r => r.ArtistHash).ThenBy(r => r.Cue).ThenBy(r => r.Length);

    /// <summary>The file's text. Rows that have no room are dropped, see Trim.</summary>
    public byte[] Text()
    {
        if (Songs.Count > Rows || Start + Songs.Sum(Size) > Bytes) Trim();
        var text = new StringBuilder(Head).Append('\n');
        foreach (uint me in Gone) text.Append(CultureInfo.InvariantCulture, $"gone\t{me:x8}\n");
        foreach (var r in Songs) text.Append(Line(r));
        return Encoding.UTF8.GetBytes(text.ToString());
    }

    /// <summary>The songs heard most, counted over all sides.</summary>
    public List<Top> Most(int max)
    {
        var all = new List<Top>();
        var seen = new bool[Songs.Count];
        for (int i = 0; i < Songs.Count; i++)
        {
            if (seen[i]) continue;
            Row a = Songs[i], shown = a;
            uint count = a.Count, days = a.Days, last = a.Last;
            for (int k = i + 1; k < Songs.Count; k++)
            {
                var b = Songs[k];
                if (seen[k] || !(SamePath(a, b) || SameName(a, b))) continue;
                seen[k] = true;
                count += b.Count;
                days |= b.Days;
                last = Math.Max(last, b.Last);
                // A row with a path can be played.
                if (shown.Path.Length == 0 && b.Path.Length > 0) shown = b;
            }
            int at = all.Count;
            while (at > 0 && (count > all[at - 1].Count || count == all[at - 1].Count && last > all[at - 1].Last)) at--;
            all.Insert(at, new(shown, count, days, last));
            if (all.Count > max) all.RemoveAt(max);
        }
        return all;
    }

    /// <summary>The month on a card or in this program's folder. Null: written by a later version, leave it alone.</summary>
    internal static HeardMonth? Load(string root, int year, int month)
    {
        var m = new HeardMonth(year, month);
        string path = Path.Combine(root, FileOf(year, month));
        byte[]? data = CardRecord.Read(path, Bytes);
        if (data == null) return File.Exists(path) && new FileInfo(path).Length > Bytes + 24 ? null : m;
        if (!m.Merge(data)) return null;
        m.Changed = false;
        return m;
    }
    internal void Save(string root)
    {
        CardRecord.Write(Path.Combine(root, FileOf(Year, Month)), Text());
        Changed = false;
    }
    internal static IEnumerable<(int Year, int Month)> Months(string root)
    {
        string folder = Path.Combine(root, "_dsimusic", "heard");
        if (!Directory.Exists(folder)) yield break;
        foreach (string file in Directory.EnumerateFiles(folder, "*.dat").Select(f => Path.GetFileName(f)).Order(StringComparer.Ordinal))
            if (Named(file) is { } m) yield return m;
    }
    /// <summary>The month of "2026-12.dat". Null: another file.</summary>
    internal static (int Year, int Month)? Named(string file)
    {
        string name = Path.GetFileNameWithoutExtension(file);
        return DrawerStore.IsMonth(name) && int.Parse(name.AsSpan(5), CultureInfo.InvariantCulture) is >= 1 and <= 12 and var m ?
            (int.Parse(name.AsSpan(0, 4), CultureInfo.InvariantCulture), m) : null;
    }
}

/// <summary>_dsimusic/heard.dat: whether this side counts, and under which name.</summary>
internal sealed record HeardSwitch(bool On, uint Me)
{
    internal const string File = "_dsimusic/heard.dat";
    internal static HeardSwitch Load(string root)
    {
        uint version = 0, on = 0, me = 0;
        if (CardRecord.Read(Path.Combine(root, File), 64) is { } data)
            foreach (string line in Encoding.Latin1.GetString(data).Split('\n'))
                if (line.StartsWith("heard=")) CardText.Number(line[6..], out version);
                else if (line.StartsWith("on=")) CardText.Number(line[3..], out on);
                else if (line.StartsWith("me=")) CardText.Hex(line[3..], out me);
        return version == 1 && me != 0 ? new(on == 1, me) : new(false, 0);
    }
    internal HeardSwitch Save(string root)
    {
        var s = Me != 0 ? this : this with { Me = (uint)Random.Shared.NextInt64(1, 1L << 32) };
        CardRecord.Write(Path.Combine(root, File), Encoding.ASCII.GetBytes(string.Create(CultureInfo.InvariantCulture, $"heard=1\non={(s.On ? 1 : 0)}\nme={s.Me:x8}\n")));
        return s;
    }
}

// Brings the months of the card and of this PC together.
internal static class SyncHeard
{
    /// <param name="root">The folder of this program that has its copy of the months.</param>
    /// <param name="songs">The folder with the songs heard on this PC, SongHistory's "2026-12.tsv".</param>
    /// <param name="onCard">The place on the card of a song with this title, artist and length, or null.</param>
    /// <returns>The months that both sides have now.</returns>
    internal static List<(int Year, int Month)> Merge(SyncCard card, string root, string songs, Func<string, string, uint, string?> onCard)
    {
        var me = HeardSwitch.Load(root);
        if (me.Me == 0) me = me.Save(root);
        var months = card.Months().Union(HeardMonth.Months(root)).Union(PcMonths(songs)).Order().ToList();
        var done = new List<(int, int)>();
        foreach (var (year, month) in months)
        {
            card.Stop.ThrowIfCancellationRequested();
            // From a later version of either side: leave it alone.
            if (card.Month(year, month) is not { } there || HeardMonth.Load(root, year, month) is not { } here) continue;
            // Deleted under this name, but a cut or an old copy of the settings kept the name.
            if (here.Gone.Contains(me.Me) || there.Gone.Contains(me.Me))
            {
                here.Merge(there);
                here.Save(root);
                Forget(root);
                return Merge(card, root, songs, onCard);
            }
            here.Merge(FromPc(songs, year, month, me.Me, onCard));
            here.Merge(there);
            if (here.Changed) here.Save(root);
            card.Merge(here.Without(there));
            done.Add((year, month));
        }
        return done;
    }

    /// <summary>Deletes what this PC counted: here at once, on a card with the next merge. The songs of
    /// SongHistory are not touched. True: there was something that had been merged.</summary>
    /// <param name="root">The folder of this program that has its copy of the months.</param>
    internal static bool Forget(string root)
    {
        var me = HeardSwitch.Load(root);
        if (me.Me == 0) return false;
        var months = HeardMonth.Months(root).ToList().Select(m => HeardMonth.Load(root, m.Year, m.Month)).OfType<HeardMonth>().ToList();
        // Without a row nothing was merged under this name. With a mark already there, a cut came in between.
        if (!months.Any(m => m.Gone.Contains(me.Me) || m.Songs.Any(s => s.Me == me.Me))) return false;
        foreach (var m in months)
        {
            m.Forget(me.Me);
            if (m.Changed) m.Save(root);
        }
        // New songs count under a new name. It comes last: until then the marks show that it is missing.
        (me with { Me = 0 }).Save(root);
        return true;
    }

    private static IEnumerable<(int, int)> PcMonths(string folder) => !Directory.Exists(folder) ? [] :
        Directory.EnumerateFiles(folder, "????-??.tsv").Select(f => HeardMonth.Named(f)).OfType<(int, int)>();

    // Counted afresh from the whole month each time, so the count never goes back.
    internal static HeardMonth FromPc(string folder, int year, int month, uint me, Func<string, string, uint, string?> onCard)
    {
        var m = new HeardMonth(year, month);
        var file = new FileInfo(Path.Combine(folder, string.Create(CultureInfo.InvariantCulture, $"{year:0000}-{month:00}.tsv")));
        if (!file.Exists || file.Length > 8 << 20) return m;
        using var input = new StreamReader(new FileStream(file.FullName, FileMode.Open, FileAccess.Read, FileShare.ReadWrite), Encoding.UTF8);
        if (input.ReadLine() != "#songs 1") return m;
        while (input.ReadLine() is { } line)
        {
            var f = line.Split('\t');
            if (f.Length < 6 || !DateTime.TryParseExact(f[0], "yyyy-MM-dd'T'HH:mm:ss", CultureInfo.InvariantCulture, DateTimeStyles.None, out var at) ||
                at.Year != year || at.Month != month || !CardText.Number(f[2], out uint length) || f[3].Length == 0) continue;
            m.Add(me, onCard(f[3], f[4], length) ?? "", 0, f[3], f[4], length, DrawerStore.Minutes(at));
        }
        return m;
    }
}
