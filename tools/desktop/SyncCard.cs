using System.Buffers.Binary;
using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using DsiMusic.Wifi;

namespace DsiMusic.Desktop;

// What went wrong on a card. Gone: the card or the connection is not there any more.
internal sealed class CardError(string ko, string en, bool gone = false, bool full = false) : IOException(ko)
{
    public string English { get; } = en;
    public bool Gone { get; } = gone;
    public bool Full { get; } = full;
}

internal sealed record CardItem(string Name, bool Directory, long Size, uint Time);

// A card the same way whether it is plugged into this PC or in the console at
// the other end of the Wi-Fi link. Paths have slashes and start at its root.
// Everything here runs on a worker thread and may take a while.
internal abstract class SyncCard
{
    public const string Trash = "_dsimusic/trash", Parts = "_dsimusic/wifi";
    public const int Sample = 65536, MaxParts = 8;
    /// <summary>The name the card counts under, and what this PC knows it by.</summary>
    public uint Id { get; protected init; }
    public bool Counts { get; protected init; }
    public long Free { get; protected init; }
    public abstract bool Wireless { get; }
    public CancellationToken Stop { get; set; }
    /// <summary>Bytes done and bytes of the file on its way.</summary>
    public Action<long, long>? Progress { get; set; }
    public int FilesSent { get; protected set; }
    public long BytesSent { get; protected set; }

    /// <summary>What is in a folder. Empty if there is none. In the drawer, saves that were cut off are finished first.</summary>
    public abstract IReadOnlyList<CardItem> Folder(string path);
    /// <summary>A small file. Null: there is none, or it is larger than `most`.</summary>
    public abstract byte[]? Read(string path, int most);
    /// <summary>A file into a new one of this PC.</summary>
    public abstract void Fetch(string path, string output);
    /// <summary>Puts a file on the card. A try that was cut off goes on where it stopped.</summary>
    /// <param name="keep">The file it replaces goes to the trash of the card. In the drawer it always goes to the drawer's own.</param>
    /// <returns>Its date on the card.</returns>
    public abstract uint Put(Stream source, byte[] sha, string path, bool replace, bool keep);
    public abstract void Throw(string path);
    /// <summary>SHA-256 over the size and the first, middle and last 64 KiB; see Print.</summary>
    public abstract (long Size, byte[] Sum) Sum(string path);
    /// <summary>The song heard last on the console.</summary>
    public abstract ResumePoint? Song();
    public abstract void Leave(ResumePoint song);
    protected abstract void Merge(HeardMonth month, byte[] text);
    /// <summary>The entries in the list of a month of files that are in the drawer already, written at once.</summary>
    public abstract void Entries(string month, IReadOnlyList<Note> notes);
    /// <summary>Which PC sends which folder of the music, SyncOwners.</summary>
    public abstract byte[]? ReadOwners();
    public abstract void WriteOwners(byte[] text);

    public uint Put(byte[] data, string path, bool replace, bool keep) => Put(new MemoryStream(data, false), SHA256.HashData(data), path, replace, keep);

    // ---- What was heard ----
    /// <summary>A month on the card. Null: from a later version, to be left alone.</summary>
    public HeardMonth? Month(int year, int month)
    {
        var m = new HeardMonth(year, month);
        string file = HeardMonth.FileOf(year, month);
        foreach (string end in new[] { "", ".tmp", ".bak" })
            if (Read(file + end, HeardMonth.Bytes + 24) is { } raw && CardRecord.Parse(raw, HeardMonth.Bytes) is { } text)
                return m.Merge(text) ? m : null;
        return m;
    }
    public IEnumerable<(int Year, int Month)> Months() => Folder(TransferPaths.Heard).Where(f => !f.Directory && f.Name.EndsWith(".dat", StringComparison.OrdinalIgnoreCase))
        .Select(f => HeardMonth.Named(f.Name)).OfType<(int, int)>();
    public void Merge(HeardMonth rows)
    {
        if (rows.Songs.Count > 0 || rows.Gone.Count > 0) Merge(rows, rows.Text());
    }

    internal static byte[] Print(Stream s, CancellationToken stop = default)
    {
        using var sha = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        long size = s.Length;
        var head = new byte[4];
        BinaryPrimitives.WriteUInt32LittleEndian(head, (uint)size);
        sha.AppendData(head);
        var piece = new byte[Sample];
        void Part(long from, long count)
        {
            s.Position = from;
            for (; count > 0; count -= piece.Length)
            {
                stop.ThrowIfCancellationRequested();
                int n = (int)Math.Min(count, piece.Length);
                s.ReadExactly(piece, 0, n);
                sha.AppendData(piece, 0, n);
            }
        }
        if (size <= 3 * Sample) Part(0, size);
        else
        {
            Part(0, Sample);
            Part((size / 2 - Sample / 2) & ~511L, Sample);
            Part(size - Sample, Sample);
        }
        return sha.GetHashAndReset();
    }
}

// The card in a reader of this PC, or any folder that looks like one.
internal sealed class FolderCard : SyncCard
{
    private static readonly DateTime Epoch = new(1970, 1, 1);
    public string Root { get; }
    public override bool Wireless => false;

    public FolderCard(string root)
    {
        Root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root)) + Path.DirectorySeparatorChar;
        if (!Is(Root)) throw new CardError("DSi Fliptune을 설치한 카드가 아니에요.", "DSi Fliptune is not installed on this card.");
        var me = HeardSwitch.Load(Root);
        if (me.Me == 0) me = me.Save(Root);
        (Id, Counts) = (me.Me, me.On);
        try { Free = new DriveInfo(Path.GetPathRoot(Root)!).AvailableFreeSpace; }
        catch (Exception e) when (e is IOException or ArgumentException or UnauthorizedAccessException) { Free = long.MaxValue; }
    }

    internal static bool Is(string root) => Directory.Exists(Path.Combine(root, "_dsimusic")) && !DrawerStore.Linked(Path.Combine(root, "_dsimusic"));
    /// <summary>The cards in this PC now.</summary>
    internal static string[] Find()
    {
        var found = new List<string>();
        foreach (var d in DriveInfo.GetDrives())
            try { if (d.DriveType == DriveType.Removable && d.IsReady && Is(d.RootDirectory.FullName)) found.Add(d.RootDirectory.FullName); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        return [.. found];
    }

    private string At(string path) => Path.Combine(Root, path.Replace('/', Path.DirectorySeparatorChar));
    internal static uint Time(DateTime local) => local < Epoch ? 0 : (uint)Math.Min(uint.MaxValue, (local - Epoch).TotalSeconds);
    private T Do<T>(Func<T> act)
    {
        try { return act(); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException && e is not CardError and not DrawerError)
        {
            if (!Is(Root)) throw new CardError("카드가 빠졌어요. 다시 꽂으면 이어서 할 수 있어요.", "The card is gone. Put it back to go on.", gone: true);
            // ERROR_DISK_FULL, ERROR_HANDLE_DISK_FULL
            if ((e.HResult & 0xffff) is 112 or 39) throw new CardError("카드에 자리가 모자라요.", "The card is full.", full: true);
            throw;
        }
    }
    private void Allowed(string path)
    {
        if (!TransferPaths.Matched(path)) throw new CardError("카드에 쓸 수 없는 이름이에요.", "This name cannot be on the card.");
        // A folder that is a link leads out of the card.
        for (int slash = path.IndexOf('/'); slash > 0; slash = path.IndexOf('/', slash + 1))
            if (DrawerStore.Linked(At(path[..slash]))) throw new CardError("카드 밖으로 이어진 폴더예요.", "That folder leads off the card.");
    }

    private DrawerStore Drawer => new(At(TransferPaths.Drawer));
    /// <summary>"2026-12/a.png" of "Drawer/2026-12/a.png". Null: not in the drawer.</summary>
    private static string? InDrawer(string path) => path.StartsWith(TransferPaths.Drawer + "/", StringComparison.OrdinalIgnoreCase) ? path[(TransferPaths.Drawer.Length + 1)..] : null;

    public override IReadOnlyList<CardItem> Folder(string path) => Do<IReadOnlyList<CardItem>>(() =>
    {
        var folder = new DirectoryInfo(At(path));
        if (!folder.Exists || DrawerStore.Linked(folder.FullName)) return [];
        if (path.Equals(TransferPaths.Drawer, StringComparison.OrdinalIgnoreCase)) Drawer.RecoverAll("");
        else if (InDrawer(path) is { } month) Drawer.RecoverAll(month);
        return [.. folder.EnumerateFileSystemInfos().Where(f => TransferPaths.Name(f.Name) && (f.Attributes & FileAttributes.ReparsePoint) == 0)
            .Select(f => new CardItem(f.Name, f is DirectoryInfo, f is FileInfo file ? file.Length : 0, Time(f.LastWriteTime)))];
    });

    public override byte[]? Read(string path, int most) => Do(() =>
    {
        var file = new FileInfo(At(path));
        return file.Exists && file.Length <= most ? File.ReadAllBytes(file.FullName) : null;
    });

    public override void Fetch(string path, string output) => Do(() =>
    {
        using var from = new FileStream(At(path), FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
        using var to = new FileStream(output, FileMode.CreateNew, FileAccess.Write, FileShare.None);
        Pour(from, to, null);
        to.Flush(true);
        return 0;
    });

    private void Pour(Stream from, Stream to, IncrementalHash? sha)
    {
        var piece = new byte[1 << 18];
        for (int n; (n = from.Read(piece)) > 0;)
        {
            Stop.ThrowIfCancellationRequested();
            CardDisk.Write(to, piece.AsSpan(0, n));
            sha?.AppendData(piece, 0, n);
            Progress?.Invoke(from.Position, from.Length);
        }
    }

    // The same names as on the console: what one way began the other can finish.
    private static bool PartName(string name) => name.Length == 21 && name.EndsWith(".part", StringComparison.OrdinalIgnoreCase) && name.AsSpan(0, 16).IndexOfAnyExcept("0123456789abcdefABCDEF") < 0;
    private void LimitParts()
    {
        foreach (var old in new DirectoryInfo(At(Parts)).EnumerateFiles("*.part").Where(f => PartName(f.Name)).OrderByDescending(f => f.LastWriteTimeUtc).Skip(MaxParts - 1).ToArray())
            CardDisk.Delete(old.FullName);
    }

    public override uint Put(Stream source, byte[] sha, string path, bool replace, bool keep) => Do(() =>
    {
        Allowed(path);
        if (InDrawer(path) != null) DrawerStore.Recover(At(path));
        string final = At(path), part = At($"{Parts}/{Convert.ToHexStringLower(sha.AsSpan(0, 8))}.part");
        if (Directory.Exists(final) || !replace && File.Exists(final)) throw new CardError("같은 이름의 파일이 카드에 있어요.", "The card has a file of that name.");
        CardDisk.MakeFolder(Path.GetDirectoryName(final)!);
        CardDisk.MakeFolder(At(Parts));
        long total = source.Length;
        if (File.Exists(part) && new FileInfo(part).Length > total) CardDisk.Delete(part);
        if (!File.Exists(part)) LimitParts();
        long before = 0;
        using (var sum = IncrementalHash.CreateHash(HashAlgorithmName.SHA256))
        using (var output = new FileStream(part, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None))
        {
            before = output.Length;
            if (before > 0)
            {
                var piece = new byte[1 << 18];
                for (int n; (n = output.Read(piece)) > 0;) { Stop.ThrowIfCancellationRequested(); sum.AppendData(piece, 0, n); }
            }
            source.Position = before;
            Pour(source, output, sum);
            output.Flush(true);
            if (output.Length != total || !sum.GetHashAndReset().AsSpan().SequenceEqual(sha))
            {
                output.Close();
                CardDisk.Delete(part);
                throw new CardError("보내는 동안 내용이 바뀌었어요. 다시 해 주세요.", "The file changed on its way. Try again.");
            }
        }
        string? old = null, away = null;
        if (File.Exists(final))
            // A page goes whole, with its second file and all its list knows.
            if (InDrawer(path) is { } page) away = Drawer.Throw(page, DrawerStore.Minutes(DateTime.Now));
            else CardDisk.Move(final, old = TrashName(path));
        try { CardDisk.Move(part, final); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException && Is(Root))
        {
            if (!File.Exists(final) && old != null) CardDisk.Move(old, final);
            if (!File.Exists(final) && away != null) Drawer.Restore(away);
            throw;
        }
        if (old != null && !keep) CardDisk.Delete(old);
        FilesSent++;
        BytesSent += total - before;
        return Time(File.GetLastWriteTime(final));
    });

    private string TrashName(string path)
    {
        string end = Path.GetExtension(path), stem = path[..^end.Length];
        for (int i = 1; ; i++)
        {
            string to = At($"{Trash}/{stem}{(i == 1 ? "" : $" ({i})")}{end}");
            if (i == 1) CardDisk.MakeFolder(Path.GetDirectoryName(to)!);
            if (!File.Exists(to) && !Directory.Exists(to)) return to;
        }
    }

    public override void Throw(string path) => Do(() =>
    {
        Allowed(path);
        if (InDrawer(path) is { } page) Drawer.Throw(page, DrawerStore.Minutes(DateTime.Now));
        else CardDisk.Move(At(path), TrashName(path));
        return 0;
    });

    public override (long, byte[]) Sum(string path) => Do(() =>
    {
        using var file = new FileStream(At(path), FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
        return (file.Length, Print(file, Stop));
    });

    public override ResumePoint? Song() => Do(() => ResumePoint.FromConsole(Root));
    public override void Leave(ResumePoint song) => Do(() => { CardRecord.Write(At(ResumePoint.File), song.Text()); return 0; });
    protected override void Merge(HeardMonth month, byte[] text) => Do(() =>
    {
        if (HeardMonth.Load(Root, month.Year, month.Month) is not { } there) return 0;
        there.Merge(text);
        if (there.Changed) there.Save(Root);
        return 0;
    });
    public override void Entries(string month, IReadOnlyList<Note> notes) => Do(() => { Drawer.Put(month, notes); return 0; });
    public override byte[]? ReadOwners() => Do(() => CardRecord.Read(At(SyncOwners.File), SyncOwners.Limit));
    public override void WriteOwners(byte[] text) => Do(() => { CardRecord.Write(At(SyncOwners.File), text); return 0; });
}

// The card in the console, over the Wi-Fi link. Every call is one or a few
// requests in their turn between the others, so the remote control stays alive.
internal sealed class LinkCard : SyncCard
{
    private readonly IDeviceLink link;
    public override bool Wireless => true;

    /// <summary>Asks the console who it is. Throws with a word about an update if its player is too old.</summary>
    public LinkCard(IDeviceLink link)
    {
        this.link = link;
        var hello = Ask("", (w, _, _) => w.Hello()) ?? throw new CardError(
            "DSi의 플레이어가 맞추기를 몰라요. 카드에 1.0 이상을 설치해 주세요.", "The player on the DSi cannot do this yet. Install 1.0 or later on the card.");
        (Id, Counts, Free) = (hello.Card, hello.Counts, hello.Free);
        if (Id == 0) throw new CardError("DSi의 카드에 쓸 수 없어요.", "The DSi cannot write to its card.");
    }

    private T Ask<T>(string label, Func<Wire, Func<bool>, Action<long, long, long>, Task<T>> work)
    {
        try
        {
            return link.Ask(label, (w, cancelled, progress) => work(w, () => cancelled() || Stop.IsCancellationRequested, (done, all, speed) =>
            {
                if (label.Length > 0) progress(done, all, speed);
                Progress?.Invoke(done, all);
            })).GetAwaiter().GetResult();
        }
        catch (DeviceError e)
        {
            Stop.ThrowIfCancellationRequested();
            throw new CardError(e.Message, LinkMessages.English(e.Message), gone: !link.View.Connected || e.CancelQueue, full: e.Status == 8);
        }
        catch (IOException e) when (!link.View.Connected)
        {
            throw new CardError(e.Message, LinkMessages.English(e.Message), gone: true);
        }
    }
    private void Ask(string label, Func<Wire, Func<bool>, Action<long, long, long>, Task> work) =>
        Ask(label, async (w, c, p) => { await work(w, c, p); return 0; });

    // DISK is also the answer for a file or a folder that is not there.
    private static async Task<T> There<T>(Func<Task<T>> ask, T none)
    {
        try { return await ask(); }
        catch (DeviceError e) when (e.Status == 4) { return none; }
    }

    public override IReadOnlyList<CardItem> Folder(string path)
    {
        Stop.ThrowIfCancellationRequested();
        return Ask("", (w, _, _) => There<IReadOnlyList<CardItem>>(async () =>
            [.. (await w.Folder(path)).Select(f => new CardItem(f.Name, f.Directory, f.Size, f.Time))], []));
    }
    public override byte[]? Read(string path, int most) => Ask("", (w, cancelled, progress) => There(async () =>
    {
        using var data = new MemoryStream();
        return await w.Fetch(path, data, most, cancelled, progress) ? data.ToArray() : null;
    }, null));
    public override void Fetch(string path, string output)
    {
        using var file = new FileStream(output, FileMode.CreateNew, FileAccess.Write, FileShare.None);
        Ask("받기  " + path, (w, cancelled, progress) => (Task)w.Fetch(path, file, int.MaxValue, cancelled, progress));
        file.Flush(true);
    }
    public override uint Put(Stream source, byte[] sha, string path, bool replace, bool keep)
    {
        long from = -1, total = source.Length;
        uint time = Ask("보내기  " + path, (w, cancelled, progress) => w.SendOn(source, total, sha, path, replace, keep, cancelled, (done, all, speed) =>
        {
            progress(done, all, speed);
            if (speed == 0) from = done;
        }));
        FilesSent++;
        BytesSent += total - Math.Max(0, from);
        return time;
    }
    public override void Throw(string path) => Ask("", (w, _, _) => (Task)w.Trash(path));
    public override (long, byte[]) Sum(string path)
    {
        Stop.ThrowIfCancellationRequested();
        return Ask("", (w, _, _) => w.Sum(path));
    }
    public override ResumePoint? Song()
    {
        var s = Ask("", (w, _, _) => w.Resume());
        if (s == null) return null;
        return new() { Song = s.Path, Title = s.Title.Length > 0 ? s.Title : Path.GetFileNameWithoutExtension(s.Path), Artist = s.Artist,
            At = s.Ms, Length = s.Seconds, When = DrawerStore.Minutes(DateTime.Now) };
    }
    public override void Leave(ResumePoint song) => Ask("", (w, _, _) => w.Leave(song.Text()));

    // In parts that fit into one request. Each has the first line of the file.
    protected override void Merge(HeardMonth month, byte[] text)
    {
        int head = Array.IndexOf(text, (byte)'\n') + 1;
        for (int from = head; from < text.Length;)
        {
            int to = Math.Min(text.Length, from + Wire.Chunk - head);
            if (to < text.Length) to = Array.LastIndexOf(text, (byte)'\n', to - 1, to - from) + 1;
            byte[] part = [.. text[..head], .. text[from..to]];
            Ask("", (w, _, _) => w.Heard(part));
            from = to;
        }
    }
    // As many as fit into one request are one save of the list there.
    public override void Entries(string month, IReadOnlyList<Note> notes)
    {
        var all = new MemoryStream();
        void Send()
        {
            if (all.Length == 0) return;
            byte[] data = all.ToArray();
            all.SetLength(0);
            Ask("", (w, _, _) => w.Note(data));
        }
        foreach (var n in notes)
        {
            byte[] one = Entry(n);
            if (all.Length + one.Length > Wire.Chunk) Send();
            all.Write(one);
        }
        Send();
    }
    private static byte[] Entry(Note n)
    {
        var data = new MemoryStream();
        data.Write([(byte)n.Kind, (byte)n.Pin, (byte)n.Color, (byte)n.Weather]);
        Span<byte> number = stackalloc byte[4];
        foreach (uint v in new[] { n.Date, n.At, n.Length }) { BinaryPrimitives.WriteUInt32LittleEndian(number, v); data.Write(number); }
        foreach (var (s, size) in new[] { (n.File, DrawerStore.NotePath), (n.Song, 256), (n.Title, 96), (n.Artist, 64) })
        {
            data.Write(Encoding.UTF8.GetBytes(CardText.Clean(s, size)));
            data.WriteByte(0);
        }
        return data.ToArray();
    }
    public override byte[]? ReadOwners() => Ask("", (w, _, _) => w.Book()) is { Length: > 0 } text ? text : null;
    public override void WriteOwners(byte[] text) => Ask("", (w, _, _) => w.Book(text));
}
