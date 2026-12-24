using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using DsiMusic.Wifi;

namespace DsiMusic.Desktop;

/// <summary>A folder or a playlist of this PC that a card shall have as well.</summary>
internal sealed class SyncList
{
    public string Path { get; set; } = "";
    /// <summary>Songs that are gone from the list leave the card too, into its trash.</summary>
    public bool Remove { get; set; }
    [System.Text.Json.Serialization.JsonIgnore] public bool Playlist => System.IO.Path.GetExtension(Path).ToLowerInvariant() is ".m3u" or ".m3u8";
    [System.Text.Json.Serialization.JsonIgnore] public string Name => Playlist ? System.IO.Path.GetFileNameWithoutExtension(Path) :
        System.IO.Path.GetFileName(System.IO.Path.TrimEndingDirectorySeparator(Path)) is { Length: > 0 } n ? n : Path;
}

// What this PC knows about the files it put on a card. It only saves work:
// without it, or when it does not fit any more, contents are compared.
internal sealed class SyncBook
{
    internal sealed class Entry
    {
        public string Pc { get; set; } = "";
        public long Size { get; set; }
        public long Written { get; set; }       // ticks of the file here, UTC
        public string Sha { get; set; } = "";   // of the whole file, "" = compared by its fingerprint only
        public long CardSize { get; set; }
        public uint CardTime { get; set; }
        public string List { get; set; } = "";
    }
    public int Version { get; set; } = 1;
    public Dictionary<string, Entry> Files { get; set; } = new(StringComparer.OrdinalIgnoreCase);
    // The playlists it wrote there: no other one of that name is touched.
    public Dictionary<string, Entry> Lists { get; set; } = new(StringComparer.OrdinalIgnoreCase);
    // Song and position of the console that were seen here, and the drawer (SyncDrawer.cs)
    public string Heard { get; set; } = "";
    public Dictionary<string, SyncDrawer.Base> Drawer { get; set; } = new(StringComparer.OrdinalIgnoreCase);

    private string? file;
    internal static SyncBook Load(string folder, uint card)
    {
        string path = Path.Combine(folder, $"card-{card:x8}.json");
        SyncBook? book = null;
        try
        {
            if (File.Exists(path) && new FileInfo(path).Length < 64 << 20) book = JsonSerializer.Deserialize<SyncBook>(File.ReadAllBytes(path));
        }
        catch (Exception e) when (e is IOException or JsonException or UnauthorizedAccessException) { }
        if (book is not { Version: 1, Files: not null, Drawer: not null }) book = new();
        // The reader makes dictionaries that know upper from lower case.
        book.Files = new(book.Files.Where(f => f.Value != null).DistinctBy(f => f.Key, StringComparer.OrdinalIgnoreCase), StringComparer.OrdinalIgnoreCase);
        book.Drawer = new(book.Drawer.Where(f => f.Value != null).DistinctBy(f => f.Key, StringComparer.OrdinalIgnoreCase), StringComparer.OrdinalIgnoreCase);
        book.Lists = new((book.Lists ?? []).Where(f => f.Value != null).DistinctBy(f => f.Key, StringComparer.OrdinalIgnoreCase), StringComparer.OrdinalIgnoreCase);
        book.Heard ??= "";
        book.file = path;
        return book;
    }
    internal void Save()
    {
        if (file != null) Write(file, this);
    }
    /// <summary>The number of this PC on the cards. Made once, never sent anywhere else.</summary>
    internal uint Me
    {
        get
        {
            if (me != 0 || file == null) return me;
            string path = Path.Combine(Path.GetDirectoryName(file)!, "pc.json");
            try { if (File.Exists(path)) me = JsonSerializer.Deserialize<uint>(File.ReadAllBytes(path)); }
            catch (Exception e) when (e is IOException or JsonException or UnauthorizedAccessException) { }
            if (me == 0) Write(path, me = (uint)RandomNumberGenerator.GetInt32(1, int.MaxValue));
            return me;
        }
    }
    private uint me;
    internal static void Write<T>(string path, T value)
    {
        string fresh = path + ".tmp";
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        using (var output = new FileStream(fresh, FileMode.Create, FileAccess.Write)) { JsonSerializer.Serialize(output, value); output.Flush(true); }
        File.Move(fresh, path, true);
    }
}

// _dsimusic/sync.dat on the card: which PC sends which folder below music. Two
// PCs with a folder of the same name would else remove each other's songs.
//   #sync 1
//   1a2b3c4d<TAB>Album
internal sealed class SyncOwners
{
    internal const string File = "_dsimusic/sync.dat";
    internal const int Limit = 15872;
    public readonly Dictionary<string, uint> Folders = new(StringComparer.OrdinalIgnoreCase);

    internal static SyncOwners Parse(byte[]? raw)
    {
        var all = new SyncOwners();
        if (raw == null || CardText.Decode(raw) is not { } text) return all;
        var lines = text.Split('\n');
        if (lines[0].TrimEnd('\r') != "#sync 1") return all;
        foreach (string line in lines.Skip(1))
        {
            var p = line.TrimEnd('\r').Split('\t');
            if (p.Length >= 2 && CardText.Hex(p[0], out uint pc) && pc != 0 && TransferPaths.Name(p[1])) all.Folders.TryAdd(p[1], pc);
        }
        return all;
    }
    internal byte[] Text()
    {
        var text = new StringBuilder("#sync 1\n");
        int size = text.Length;
        foreach (var (folder, pc) in Folders.OrderBy(f => f.Key, StringComparer.Ordinal))
        {
            string line = $"{pc:x8}\t{folder}\n";
            if ((size += Encoding.UTF8.GetByteCount(line)) > Limit) break;
            text.Append(line);
        }
        return Encoding.UTF8.GetBytes(text.ToString());
    }
    /// <summary>"Album" of "music/Album/01.mp3". Empty: right below music.</summary>
    internal static string Folder(string path)
    {
        int from = path.IndexOf('/') + 1, to = path.IndexOf('/', from);
        return to < 0 ? "" : path[from..to];
    }
}

internal enum SyncWhat { New, Changed, Gone }
/// <param name="Keep">What it replaces was not put there by this PC and goes to the trash of the card.</param>
internal sealed record SyncItem(SyncWhat What, string Pc, string Card, long Size, bool Keep, SyncList List);

internal sealed class SyncPlan
{
    public readonly List<SyncItem> Send = [], Gone = [];
    public readonly List<(string File, string Ko, string En)> Left = [];
    // Playlists for the card, written when their songs are there. Replace: as this PC wrote it the last time.
    public readonly List<(string Card, byte[] Text, bool Replace, SyncList List)> Lists = [];
    // Folders below music with files on the card, and whose they were
    internal readonly HashSet<string> There = new(StringComparer.OrdinalIgnoreCase);
    internal SyncOwners Owners = new();
    public int Same;
    public long Bytes => Send.Sum(i => i.Size);
    public bool Empty => Send.Count + Gone.Count(g => g.List.Remove) + Lists.Count == 0;
}

// Sends what is missing or different and nothing else. Size and date decide
// first, the contents when those leave a doubt.
internal static class SyncMusic
{
    // Notes and the history of the console keep paths of up to 255 bytes.
    internal const int MaxPath = 250, MaxDepth = 8, MaxFiles = 20_000;
    private const long MaxCover = 4 << 20;

    // ---- Names ---------------------------------------------------------------

    /// <summary>A name for the card, as close to this one as FAT and the player allow.</summary>
    internal static string CardName(string name, int most = 120)
    {
        var clean = new StringBuilder(name.Length);
        foreach (char ch in name.Normalize(NormalizationForm.FormC))
            clean.Append(ch < ' ' || ch is '\u007f' or (>= '\u0080' and < '\u00a0') or (>= '\u202a' and <= '\u202e') or (>= '\u2066' and <= '\u2069') || "<>:\"/\\|?*".Contains(ch) ? '_' : ch);
        string s = clean.ToString().Trim(' ').TrimEnd('.', ' ');
        if (s.Length == 0 || s[0] == '.') s = "_" + s.TrimStart('.');
        string end = Path.GetExtension(s);
        if (Encoding.UTF8.GetByteCount(end) > 12) end = "";
        string stem = Cut(s[..^end.Length], most - Encoding.UTF8.GetByteCount(end));
        s = stem + end;
        return TransferPaths.Name(s) ? s : TransferPaths.Name("_" + s) ? "_" + s : "_";
    }
    private static string Cut(string s, int bytes)
    {
        if (Encoding.UTF8.GetByteCount(s) <= bytes) return s;
        int n = 0, used = 0;
        foreach (var rune in s.EnumerateRunes())
        {
            if (used + rune.Utf8SequenceLength > bytes) break;
            used += rune.Utf8SequenceLength;
            n += rune.Utf16SequenceLength;
        }
        return s[..n].TrimEnd(' ', '.');
    }

    // "a/b.mp3" or, if that is taken, "a/b (2).mp3".
    private static string? Place(string path, Func<string, bool> taken)
    {
        string end = Path.GetExtension(path), stem = path[..^end.Length];
        int slash = stem.LastIndexOf('/') + 1;
        for (int i = 1; i < 100; i++)
        {
            string tail = (i == 1 ? "" : $" ({i})") + end;
            string name = Cut(stem[slash..], MaxPath - Encoding.UTF8.GetByteCount(stem[..slash]) - Encoding.UTF8.GetByteCount(tail));
            if (name.Length == 0) return null;
            string to = stem[..slash] + name + tail;
            if (TransferPaths.Matched(to) && !taken(to)) return to;
            if (!TransferPaths.Matched(to)) return null;
        }
        return null;
    }

    // ---- The lists here --------------------------------------------------------

    /// <summary>The songs of a playlist in their order, also those that are not there now.</summary>
    internal static List<string> ReadPlaylist(string file)
    {
        var songs = new List<string>();
        if (NoteText.Read(DrawerStore.ReadSmall(file, 16 << 20)) is not { } text) throw new IOException(file);
        string folder = Path.GetDirectoryName(Path.GetFullPath(file))!;
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (string raw in text.Text.Split('\n'))
        {
            string line = raw.Trim().TrimStart('\ufeff');
            if (line.Length == 0 || line[0] == '#') continue;
            string? path = null;
            try
            {
                if (Uri.TryCreate(line, UriKind.Absolute, out var uri) && uri.IsFile) path = uri.LocalPath;
                else if (!line.Contains("://")) path = Path.GetFullPath(Path.Combine(folder, line.Replace('/', Path.DirectorySeparatorChar)));
            }
            catch (Exception e) when (e is ArgumentException or NotSupportedException or PathTooLongException) { }
            if (path != null && TransferPaths.Playable(path) && seen.Add(path)) songs.Add(path);
        }
        return songs;
    }

    // Songs, and what the player shows with them: words, sheets, covers.
    internal static bool Belongs(FileInfo f) => TransferPaths.Classify(f.Name) == "music" ||
        f.Extension.ToLowerInvariant() is ".jpg" or ".jpeg" or ".png" && f.Length <= MaxCover;

    private static List<FileInfo> Walk(string folder, CancellationToken stop)
    {
        var found = new List<FileInfo>();
        void In(DirectoryInfo d, int depth)
        {
            stop.ThrowIfCancellationRequested();
            var files = d.EnumerateFiles().Where(f => (f.Attributes & (FileAttributes.Hidden | FileAttributes.System)) == 0 && Belongs(f)).OrderBy(f => f.Name, StringComparer.OrdinalIgnoreCase).ToList();
            // Pictures alone are an album of photos, not a cover.
            if (files.Any(f => TransferPaths.Classify(f.Name) == "music")) found.AddRange(files);
            if (found.Count > MaxFiles) throw new CardError($"폴더에 파일이 {MaxFiles:N0}개보다 많아요.", $"The folder has more than {MaxFiles:N0} files.");
            if (depth < MaxDepth) foreach (var sub in d.EnumerateDirectories().Where(s => (s.Attributes & (FileAttributes.Hidden | FileAttributes.System | FileAttributes.ReparsePoint)) == 0).OrderBy(s => s.Name, StringComparer.OrdinalIgnoreCase)) In(sub, depth + 1);
        }
        In(new DirectoryInfo(folder), 0);
        return found;
    }

    // ---- Comparing -------------------------------------------------------------

    private sealed class Files
    {
        public readonly Dictionary<string, (string Path, CardItem Item)> All = new(StringComparer.OrdinalIgnoreCase);
        public readonly ILookup<(string, long), string> Same;
        public Files(SyncCard card)
        {
            void In(string folder, int depth)
            {
                foreach (var f in card.Folder(folder))
                {
                    string path = folder + "/" + f.Name;
                    if (!f.Directory) All[path] = (path, f);
                    else if (depth < MaxDepth) In(path, depth + 1);
                }
            }
            In("music", 1);
            Same = All.Values.ToLookup(f => (f.Item.Name.ToLowerInvariant(), f.Item.Size), f => f.Path);
        }
    }

    internal static byte[] Hash(Stream s, CancellationToken stop)
    {
        using var sha = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        var piece = new byte[1 << 18];
        s.Position = 0;
        for (int n; (n = s.Read(piece)) > 0;) { stop.ThrowIfCancellationRequested(); sha.AppendData(piece, 0, n); }
        return sha.GetHashAndReset();
    }
    private static FileStream Open(string file) => new(file, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 16, FileOptions.SequentialScan);
    // FAT counts in steps of two seconds.
    private static bool Near(uint a, uint b) => (a > b ? a - b : b - a) <= 2;

    /// <summary>What a sync would do. Changes nothing on the card.</summary>
    public static SyncPlan Compare(SyncCard card, SyncBook book, IReadOnlyList<SyncList> lists, IProgress<(int Done, int All)>? report = null)
    {
        var stop = card.Stop;
        var plan = new SyncPlan();
        var on = new Files(card);
        foreach (string at in on.All.Keys) plan.There.Add(SyncOwners.Folder(at));
        // Nothing goes into a folder with songs of another PC: the one of this PC
        // is called "Album (2)" there.
        plan.Owners = SyncOwners.Parse(card.ReadOwners());
        bool Foreign(string folder) => plan.Owners.Folders.TryGetValue(folder, out uint pc) && pc != book.Me && plan.There.Contains(folder);
        string Own(string folder)
        {
            string name = folder;
            for (int i = 2; Foreign(name) && i < 100; i++) name = CardName(folder, 112) + $" ({i})";
            return name;
        }
        var byPc = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        foreach (var (at, e) in book.Files) if (on.All.ContainsKey(at)) byPc.TryAdd(e.Pc, at);
        // Path on the card of every song that belongs there, by its place here.
        var places = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        var claimed = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var whole = new HashSet<SyncList>();
        var songs = new List<(FileInfo Pc, string? Wish, SyncList List)>();
        var orders = new List<(SyncList List, List<string> Songs)>();
        foreach (var list in lists)
        {
            stop.ThrowIfCancellationRequested();
            try
            {
                if (list.Playlist)
                {
                    var order = ReadPlaylist(list.Path);
                    var there = order.Where(File.Exists).ToArray();
                    int missing = order.Count - there.Length;
                    if (missing > 0) plan.Left.Add((list.Path, $"PC에 없는 곡 {missing}개", missing == 1 ? "1 song is not on this PC" : $"{missing} songs are not on this PC"));
                    else whole.Add(list);
                    orders.Add((list, order));
                    foreach (string f in there)
                    {
                        string folder = Path.GetFileName(Path.GetDirectoryName(f)) is { Length: > 0 } n ? CardName(n) : "PC";
                        songs.Add((new(f), $"music/{Own(folder)}/{CardName(Path.GetFileName(f))}", list));
                    }
                }
                else
                {
                    string root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(list.Path));
                    if (!Directory.Exists(root)) throw new DirectoryNotFoundException(root);
                    var there = Walk(root, stop);
                    string folder = "music/" + Own(CardName(list.Name)) + "/";
                    foreach (var f in there)
                    {
                        var parts = Path.GetRelativePath(root, f.FullName).Split(Path.DirectorySeparatorChar);
                        string to = folder + string.Join('/', parts.Select(p => CardName(p)));
                        songs.Add((f, parts.Length <= MaxDepth - 2 ? to : null, list));
                    }
                    whole.Add(list);
                }
            }
            // A drive that is not there now is no reason to clear the card.
            catch (Exception e) when (e is IOException or UnauthorizedAccessException && e is not CardError)
            { plan.Left.Add((list.Path, "PC에서 찾을 수 없음", "Not found on this PC")); }
        }
        // Whatever cannot be read here keeps its place there.
        foreach (var (at, e) in book.Files) if (!whole.Any(l => Same(l, e.List)) && lists.Any(l => Same(l, e.List))) claimed.Add(at);

        // Known places first, so that a new song never takes one of them.
        foreach (var (f, _, _) in songs) if (byPc.TryGetValue(f.FullName, out var at) && places.TryAdd(f.FullName, at)) claimed.Add(at);
        int done = 0;
        foreach (var (f, wish, list) in songs)
        {
            stop.ThrowIfCancellationRequested();
            report?.Report((++done, songs.Count));
            bool known = places.ContainsKey(f.FullName);
            if (known && !byPc.ContainsKey(f.FullName)) continue;       // in two lists
            if (known) byPc.Remove(f.FullName);
            long size, written;
            try { size = f.Length; written = f.LastWriteTimeUtc.Ticks; }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { plan.Left.Add((f.FullName, "파일을 읽을 수 없음", "Cannot be read")); continue; }
            if (size > int.MaxValue) { plan.Left.Add((f.FullName, "2 GB보다 큼", "Larger than 2 GB")); continue; }
            SyncBook.Entry Now(CardItem item, string sha) => new() { Pc = f.FullName, Size = size, Written = written, Sha = sha, CardSize = item.Size, CardTime = item.Time, List = list.Path };
            try
            {
                if (known)
                {
                    string at = places[f.FullName];
                    var item = on.All[at].Item;
                    var e = book.Files[at];
                    bool cardSame = e.CardSize == item.Size && Near(e.CardTime, item.Time), pcSame = e.Size == size && e.Written == written;
                    if (!pcSame && cardSame && e.Size == size && e.Sha.Length > 0)
                        using (var s = Open(f.FullName)) pcSame = Convert.ToHexStringLower(Hash(s, stop)) == e.Sha;
                    if (!(cardSame && pcSame) && item.Size == size && Equal(card, at, f.FullName)) cardSame = pcSame = true;
                    if (cardSame && pcSame) { plan.Same++; book.Files[at] = Now(item, e.Size == size && e.Written == written ? e.Sha : ""); continue; }
                    // The same song came from another PC, which would send its own version again.
                    if (!Foreign(SyncOwners.Folder(at)))
                    {
                        plan.Send.Add(new(SyncWhat.Changed, f.FullName, at, size, !cardSame, list));
                        continue;
                    }
                    places.Remove(f.FullName);
                    book.Files.Remove(at);
                }
                if (wish == null || Encoding.UTF8.GetByteCount(wish) > MaxPath + 100) { plan.Left.Add((f.FullName, "폴더가 너무 깊음", "Too many folders deep")); continue; }
                // It may be there already, put by hand or by another PC.
                string? found = null;
                foreach (string at in on.Same[(Path.GetFileName(wish).ToLowerInvariant(), size)].Prepend(wish).Distinct(StringComparer.OrdinalIgnoreCase))
                    if (!claimed.Contains(at) && on.All.TryGetValue(at, out var there) && there.Item.Size == size && Equal(card, there.Path, f.FullName)) { found = there.Path; break; }
                if (found != null)
                {
                    places[f.FullName] = found;
                    claimed.Add(found);
                    book.Files[found] = Now(on.All[found].Item, "");
                    plan.Same++;
                    continue;
                }
                // Another file under that name is an older version of this one,
                // unless it is the song of a different folder.
                bool replace = on.All.ContainsKey(wish) && !claimed.Contains(wish) && !book.Files.ContainsKey(wish);
                string? place = replace ? on.All[wish].Path : Place(wish, p => claimed.Contains(p) || on.All.ContainsKey(p));
                if (place == null) { plan.Left.Add((f.FullName, "이름이 너무 김", "The name is too long")); continue; }
                places[f.FullName] = place;
                claimed.Add(place);
                plan.Send.Add(new(replace ? SyncWhat.Changed : SyncWhat.New, f.FullName, place, size, replace, list));
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException && e is not CardError) { plan.Left.Add((f.FullName, "파일을 읽을 수 없음", "Cannot be read")); }
        }

        foreach (var (list, order) in orders)
        {
            var text = new StringBuilder("#EXTM3U\n");
            foreach (string f in order)
                if (places.TryGetValue(f, out var p) || byPc.TryGetValue(f, out p)) text.Append(p["music/".Length..]).Append('\n');
            byte[] data = Encoding.UTF8.GetBytes(text.ToString());
            string wish = "music/" + CardName(list.Name + ".m3u8"), sha = Convert.ToHexStringLower(SHA256.HashData(data));
            bool Is(string path) => on.All.TryGetValue(path, out var f) && f.Item.Size == data.Length && card.Read(f.Path, data.Length) is { } now && now.AsSpan().SequenceEqual(data);
            string? at = book.Lists.FirstOrDefault(l => Same(list, l.Value.Pc) && on.All.ContainsKey(l.Key) && !claimed.Contains(l.Key)).Key;
            if (at != null && !Is(at) && book.Lists[at] is var was && !(was.CardSize == on.All[at].Item.Size && Near(was.CardTime, on.All[at].Item.Time)))
            {
                // Changed on the console, or by another PC. That one stays; what is new here gets a name of its own.
                claimed.Add(at);
                if (was.Sha == sha) continue;
                book.Lists.Remove(at);
                at = null;
            }
            bool ours = at != null;
            // One that somebody made there keeps its name. The same one is found again without the book.
            at ??= on.All.Keys.Where(p => p.StartsWith(wish[..^5], StringComparison.OrdinalIgnoreCase) && p.EndsWith(".m3u8", StringComparison.OrdinalIgnoreCase) && p.IndexOf('/', 6) < 0 && !claimed.Contains(p))
                .Order(StringComparer.OrdinalIgnoreCase).FirstOrDefault(Is) is { } same ? on.All[same].Path : Place(wish, p => claimed.Contains(p) || on.All.ContainsKey(p));
            if (at == null) { plan.Left.Add((list.Path, "이름이 너무 김", "The name is too long")); continue; }
            claimed.Add(at);
            if (Is(at)) book.Lists[at] = new() { Pc = list.Path, Sha = sha, CardSize = on.All[at].Item.Size, CardTime = on.All[at].Item.Time };
            else plan.Lists.Add((at, data, ours, list));
        }

        // What the card has of these lists and this PC has not any more.
        foreach (var list in lists.Where(whole.Contains))
        {
            foreach (var (path, item) in on.All.Values.OrderBy(f => f.Path, StringComparer.OrdinalIgnoreCase))
            {
                // Only what came from this PC. Songs put there by hand or by another one stay.
                if (claimed.Contains(path) || !book.Files.TryGetValue(path, out var e) || !Same(list, e.List) || Foreign(SyncOwners.Folder(path))) continue;
                claimed.Add(path);
                plan.Gone.Add(new(SyncWhat.Gone, "", path, item.Size, true, list));
            }
        }
        return plan;
    }
    private static bool Same(SyncList a, string path) => string.Equals(a.Path, path, StringComparison.OrdinalIgnoreCase);
    private static bool Equal(SyncCard card, string at, string file)
    {
        using var s = Open(file);
        var (size, sum) = card.Sum(at);
        return size == s.Length && sum.AsSpan().SequenceEqual(SyncCard.Print(s, card.Stop));
    }

    // ---- Doing it ----------------------------------------------------------------

    internal sealed record Result(int Sent, int Removed, int Failed, Exception? Why);

    /// <summary>Does what the plan says. A cut leaves no half file under a name; the next Compare and Apply go on from there.</summary>
    public static Result Apply(SyncCard card, SyncBook book, SyncPlan plan, IProgress<(int Done, int All)>? report = null)
    {
        int sent = 0, removed = 0, failed = 0, n = 0;
        Exception? why = null;
        var gone = plan.Gone.Where(g => g.List.Remove).ToArray();
        int all = plan.Send.Count + gone.Length;
        long saved = Environment.TickCount64;
        // One bad file does not end the rest, a card that is gone or full does.
        void Try(Action act)
        {
            card.Stop.ThrowIfCancellationRequested();
            try { act(); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException && e is not CardError { Gone: true } and not CardError { Full: true }) { failed++; why ??= e; }
            report?.Report((++n, all));
            if (Environment.TickCount64 - saved < 5000) return;
            book.Save();
            saved = Environment.TickCount64;
        }
        try
        {
            if (card.Free < plan.Bytes) throw new CardError("카드에 자리가 모자라요.", "There is not enough room on the card.", full: true);
            Claim(card, book, plan);
            foreach (var i in plan.Send)
                Try(() =>
                {
                    using var s = Open(i.Pc);
                    long written = File.GetLastWriteTimeUtc(i.Pc).Ticks;
                    byte[] sha = Hash(s, card.Stop);
                    uint time = card.Put(s, sha, i.Card, i.What == SyncWhat.Changed, i.Keep);
                    book.Files[i.Card] = new() { Pc = i.Pc, Size = s.Length, Written = written, Sha = Convert.ToHexStringLower(sha), CardSize = s.Length, CardTime = time, List = i.List.Path };
                    sent++;
                });
            // Playlists after their songs, removals last.
            foreach (var (at, text, replace, list) in plan.Lists)
            {
                Try(() => book.Lists[at] = new() { Pc = list.Path, Sha = Convert.ToHexStringLower(SHA256.HashData(text)), CardSize = text.Length, CardTime = card.Put(text, at, replace, false) });
                n--;
            }
            foreach (var g in gone) Try(() => { card.Throw(g.Card); book.Files.Remove(g.Card); removed++; });
        }
        finally { book.Save(); }
        return new(sent, removed, failed, why);
    }

    // Before the first file. A folder that is claimed but still empty is no harm.
    private static void Claim(SyncCard card, SyncBook book, SyncPlan plan)
    {
        var owners = SyncOwners.Parse(card.ReadOwners());
        var mine = plan.Send.Select(s => SyncOwners.Folder(s.Card)).Where(f => f.Length > 0).ToHashSet(StringComparer.OrdinalIgnoreCase);
        if (mine.All(f => owners.Folders.GetValueOrDefault(f) == book.Me)) return;
        foreach (string folder in mine)
        {
            uint pc = owners.Folders.GetValueOrDefault(folder);
            if (pc != book.Me && pc != plan.Owners.Folders.GetValueOrDefault(folder))
                throw new CardError("그사이 다른 PC가 이 카드에 곡을 보냈어요. 다시 비교해 주세요.", "Another PC has sent songs to this card meanwhile. Compare again.");
            owners.Folders[folder] = book.Me;
        }
        foreach (string gone in plan.Owners.Folders.Keys.Where(f => !mine.Contains(f) && !plan.There.Contains(f))) owners.Folders.Remove(gone);
        card.WriteOwners(owners.Text());
    }

    /// <summary>Where a song of this PC is on the card. Null: not sent from here.</summary>
    public static string? OnCard(SyncBook book, string file) => book.Files.FirstOrDefault(f => string.Equals(f.Value.Pc, file, StringComparison.OrdinalIgnoreCase)).Key;
    /// <summary>The file of this PC that is this song on the card.</summary>
    public static string? OnPc(SyncBook book, string card) => book.Files.TryGetValue(card, out var e) && File.Exists(e.Pc) ? e.Pc : null;
}
