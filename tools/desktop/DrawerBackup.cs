using System.Globalization;
using System.Text;

namespace DsiMusic.Desktop;

// What a restore would do. Nothing is written before the user has seen it.
internal sealed class RestorePlan
{
    internal sealed record Item(string Folder, string[] Names, bool Newer);
    public required DrawerStore From, To;
    // Changed: the card has other contents under the same name.
    public readonly List<Item> Missing = [], Changed = [];
    public int Same, Trash;
    public int Newer => Changed.Count(i => i.Newer);
}

// Whole files between the drawer and folders of the PC.
internal static class DrawerCopy
{
    private const int Piece = 1 << 17;

    internal static bool SameFile(string a, string b, CancellationToken stop = default)
    {
        using var x = new FileStream(a, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete, 1);
        using var y = new FileStream(b, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete, 1);
        if (x.Length != y.Length) return false;
        byte[] p = new byte[Piece], q = new byte[Piece];
        while (true)
        {
            stop.ThrowIfCancellationRequested();
            int n = x.ReadAtLeast(p, Piece, false), m = y.ReadAtLeast(q, Piece, false);
            if (n != m || !p.AsSpan(0, n).SequenceEqual(q.AsSpan(0, m))) return false;
            if (n < Piece) return true;
        }
    }

    // A new file, read back before it counts. Never over another one.
    private static void CopyNew(string from, string to, DateTime written, CancellationToken stop)
    {
        try
        {
            using (var output = new FileStream(to, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                try { Pour(from, output, stop); }
                catch { output.Close(); File.Delete(to); throw; }
            if (!SameFile(from, to, stop))
                throw new DrawerError("복사한 내용이 맞지 않습니다. 카드를 확인해 주세요.", "The copy does not match. Check the card.");
            File.SetLastWriteTime(to, written);
        }
        catch (DrawerError) { DrawerStore.TryDelete(to); throw; }
    }

    private static void Pour(string from, Stream output, CancellationToken stop)
    {
        using var input = new FileStream(from, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete, 1);
        var piece = new byte[Piece];
        for (int n; (n = input.Read(piece)) > 0;)
        {
            stop.ThrowIfCancellationRequested();
            output.Write(piece, 0, n);
        }
    }

    private static bool Exists(string path) => File.Exists(path) || Directory.Exists(path);

    // "name (2).txt" and so on.
    private static string Free(string folder, string stem, params string[] ends)
    {
        for (int i = 1; i < 10_000; i++)
        {
            string name = i == 1 ? stem : $"{stem} ({i})";
            if (!ends.Any(e => Exists(Path.Combine(folder, name + e)))) return name;
        }
        throw new DrawerError("비어 있는 이름을 찾지 못했습니다.", "No free name was found.");
    }

    private static void Outside(DrawerStore store, string folder)
    {
        string full = Path.TrimEndingDirectorySeparator(Path.GetFullPath(folder));
        if ((full + Path.DirectorySeparatorChar).StartsWith(store.Root + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))
            throw new DrawerError("서랍 안이 아닌 다른 폴더를 골라 주세요.", "Choose a folder outside the drawer.");
        if (!Directory.Exists(full)) throw new DrawerError("폴더가 없습니다.", "The folder does not exist.");
    }

    private static void Room(string folder, long bytes)
    {
        long free;
        try { free = new DriveInfo(Path.GetPathRoot(Path.GetFullPath(folder))!).AvailableFreeSpace; }
        catch (Exception e) when (e is IOException or ArgumentException or UnauthorizedAccessException) { return; }
        if (free < bytes + (1 << 20)) throw new DrawerError("저장할 공간이 부족합니다.", "Not enough free space.");
    }

    // ---- Copies for the PC -------------------------------------------------

    // Names that the console made from the clock say when and what. A name that
    // was typed stays as it is.
    internal static string PlainName(Note n, bool english)
    {
        string stem = Path.GetFileNameWithoutExtension(n.Name);
        bool made = stem.Length >= 9 && stem[4] == '-' && stem.AsSpan(0, 4).IndexOfAnyExceptInRange('0', '9') < 0 && stem.AsSpan(5, 4).IndexOfAnyExceptInRange('0', '9') < 0;
        if (!made || DrawerStore.Clock(n.Date) is not { } t) return stem;
        return t.ToString("yyyy-MM-dd HHmm ", CultureInfo.InvariantCulture) + KindName(n.Kind, english);
    }
    internal static string KindName(Note n, bool english) => n.Making ?
        english ? "Making of" : "그린 과정" : KindName(n.Kind, english);
    internal static string KindName(NoteKind kind, bool english) => english ?
        kind switch { NoteKind.Memo => "Note", NoteKind.Sticky => "Sticky note", NoteKind.Paint => "Drawing", NoteKind.Diary => "Diary", NoteKind.Flip => "Flipbook",
            NoteKind.Voice => "Recording", NoteKind.Photo => "Photo", NoteKind.Tape => "Tape", NoteKind.Stamp => "Stamp", _ => "File" } :
        kind switch { NoteKind.Memo => "메모", NoteKind.Sticky => "스티커 메모", NoteKind.Paint => "그림", NoteKind.Diary => "그림일기", NoteKind.Flip => "플립북",
            NoteKind.Voice => "녹음", NoteKind.Photo => "사진", NoteKind.Tape => "테이프", NoteKind.Stamp => "도장", _ => "파일" };

    /// <param name="song">The place of a song of a tape on this PC, null if it is not here.</param>
    /// <returns>The files written.</returns>
    public static List<string> Out(DrawerStore store, IReadOnlyList<Note> notes, string folder, bool english,
        Func<string, string?>? song = null, CancellationToken stop = default)
    {
        store.Present();
        Outside(store, folder);
        Room(folder, notes.Sum(n => n.Size));
        var made = new List<string>();
        foreach (var n in notes)
        {
            stop.ThrowIfCancellationRequested();
            string from = store.Full(n.File), end = Path.GetExtension(n.Name);
            string? second = DrawerStore.Second(n.File, n.Kind);
            if (second != null && !store.Taken(second)) second = null;
            // ".txt", or "-p.jpg" of a memo
            string? other = second?[(n.File.Length - end.Length)..];
            string stem = Free(folder, PlainName(n, english), other == null ? [end] : [end, other]);
            var written = DrawerStore.Clock(n.Date) ?? File.GetLastWriteTime(from);
            string to = Path.Combine(folder, stem + end);
            if (n.Kind == NoteKind.Tape && song != null && Tape(DrawerStore.ReadSmall(from, DrawerStore.TapeLimit), song) is { } list)
            {
                using (var output = new FileStream(to, FileMode.CreateNew, FileAccess.Write)) output.Write(list);
                File.SetLastWriteTime(to, written);
            }
            else CopyNew(from, to, written, stop);
            made.Add(to);
            if (second == null) continue;
            to = Path.Combine(folder, stem + other);
            CopyNew(store.Full(second), to, written, stop);
            made.Add(to);
        }
        return made;
    }

    // Songs that are on this PC get their place here, all other lines stay.
    private static byte[]? Tape(byte[] raw, Func<string, string?> song)
    {
        if (TapeList.Read(raw) == null) return null;
        var lines = Encoding.UTF8.GetString(raw).Split('\n');
        for (int i = 0; i < lines.Length; i++)
        {
            string s = lines[i].Trim('\r', ' ', '\t', '\ufeff');
            if (s.Length > 0 && s[0] != '#' && song(s) is { } here) lines[i] = here + (lines[i].EndsWith('\r') ? "\r" : "");
        }
        return new UTF8Encoding(false).GetBytes(string.Join('\n', lines));
    }

    // ---- Backup ------------------------------------------------------------

    /// <summary>The whole drawer in a new folder named after the day.</summary>
    /// <returns>The folder, and the number of files in it.</returns>
    public static (string Folder, int Files) BackUp(DrawerStore store, string into, DateTime now,
        IProgress<(int Done, int All)>? report = null, CancellationToken stop = default)
    {
        store.Present();
        Outside(store, into);
        // A page whose save was cut off has its name again after this.
        foreach (string folder in Places(store)) store.RecoverAll(folder);
        var files = new List<(string Name, long Size)>();
        Walk(store.Root, "", files, 0);
        if (files.Count == 0) throw new DrawerError("서랍이 비어 있습니다.", "The drawer is empty.");
        Room(into, files.Sum(f => f.Size));
        string name = Free(into, now.ToString("'Drawer' yyyy-MM-dd HHmm", CultureInfo.InvariantCulture), "", ".part");
        string done = Path.Combine(into, name), part = done + ".part";
        var folders = new List<string> { part };
        var made = new List<string>();
        Directory.CreateDirectory(part);
        try
        {
            foreach (var (file, _) in files)
            {
                stop.ThrowIfCancellationRequested();
                string from = Path.Combine(store.Root, file), to = Path.Combine(part, file), folder = Path.GetDirectoryName(to)!;
                if (!folders.Contains(folder)) { Directory.CreateDirectory(folder); folders.Add(folder); }
                made.Add(to);
                CopyNew(from, to, File.GetLastWriteTime(from), stop);
                report?.Report((made.Count, files.Count));
            }
            // A list whose last write was cut off is there under another name.
            foreach (string month in Directory.EnumerateDirectories(store.Root).Select(d => Path.GetFileName(d)!).Where(DrawerStore.IsPlace))
            {
                string to = Path.Combine(part, month, "month.ini");
                if (!Directory.Exists(Path.Combine(part, month)) || File.Exists(to) || store.Ini(month) is not { Length: > 0 } ini) continue;
                made.Add(to);
                File.WriteAllBytes(to, ini);
            }
            Directory.Move(part, done);
        }
        catch
        {
            // Only what was made here.
            foreach (string f in made) DrawerStore.TryDelete(f);
            foreach (string d in Enumerable.Reverse(folders))
                try { Directory.Delete(d); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
            throw;
        }
        return (done, made.Count);
    }

    private static void Walk(string root, string below, List<(string, long)> files, int depth)
    {
        foreach (var e in new DirectoryInfo(Path.Combine(root, below)).EnumerateFileSystemInfos())
        {
            if (!DrawerStore.ValidName(e.Name) || DrawerStore.Pending(e.Name) || DrawerStore.Linked(e.FullName)) continue;
            string name = Path.Combine(below, e.Name);
            if (e is FileInfo f) files.Add((name, f.Length));
            else if (depth < 8) Walk(root, name, files, depth + 1);
        }
    }

    // ---- Restore -----------------------------------------------------------

    private static string Below(string folder, string name) => folder.Length == 0 ? name : folder + "/" + name;
    // "" is the drawer itself with the two lists of the desk.
    private static string[] Places(DrawerStore store) =>
        [.. Directory.EnumerateDirectories(store.Root).Select(d => Path.GetFileName(d)!).Where(DrawerStore.IsPlace).Append("").Order(StringComparer.Ordinal)];

    /// <summary>Compares a backup with the drawer. Writes nothing new, it only finishes saves of the drawer that were cut off.</summary>
    public static RestorePlan Compare(DrawerStore from, DrawerStore to, CancellationToken stop = default)
    {
        from.Present();
        to.Present();
        if (string.Equals(from.Root, to.Root, StringComparison.OrdinalIgnoreCase))
            throw new DrawerError("지금 열려 있는 서랍입니다. 백업한 폴더를 골라 주세요.", "That is the open drawer. Choose the folder of a backup.");
        var plan = new RestorePlan { From = from, To = to };
        foreach (string folder in Places(from))
        {
            string path = Path.Combine(from.Root, folder);
            if (DrawerStore.Linked(path)) continue;
            to.RecoverAll(folder);
            var names = new DirectoryInfo(path).EnumerateFiles().Where(f => DrawerStore.ValidName(f.Name) && f.Name[0] != '.' && f.Length > 0 && !DrawerStore.Pending(f.Name) &&
                (folder.Length > 0 ? !f.Name.Equals("month.ini", StringComparison.OrdinalIgnoreCase) : DrawerStore.Loose.Contains(f.Name, StringComparer.OrdinalIgnoreCase)) &&
                !DrawerStore.Linked(f.FullName)).Select(f => f.Name).ToArray();
            if (folder.Equals(DrawerStore.Trash, StringComparison.OrdinalIgnoreCase)) { plan.Trash += names.Length; continue; }
            // A page and its words go together, so files of one stem are one thing.
            foreach (var group in names.GroupBy(n => DrawerStore.Stem(n, m => names.Contains(m, StringComparer.OrdinalIgnoreCase)), StringComparer.OrdinalIgnoreCase))
            {
                stop.ThrowIfCancellationRequested();
                bool missing = false, changed = false, newer = false;
                foreach (string n in group)
                {
                    string file = Below(folder, n), a = from.Full(file), b = to.Full(file);
                    if (!to.Taken(file)) missing = true;
                    else if (!SameFile(a, b, stop))
                    {
                        changed = true;
                        // FAT keeps times in steps of two seconds.
                        newer |= File.GetLastWriteTimeUtc(b) > File.GetLastWriteTimeUtc(a).AddSeconds(2);
                    }
                }
                if (!missing && !changed) plan.Same++;
                else (changed ? plan.Changed : plan.Missing).Add(new(folder, group.ToArray(), newer));
            }
        }
        return plan;
    }

    // The whole thing that a backup replaces, into the trash of the drawer.
    private static void Away(DrawerStore to, RestorePlan.Item item, List<string> away)
    {
        string folder = Path.Combine(to.Root, item.Folder);
        var names = new DirectoryInfo(folder).EnumerateFiles().Select(f => f.Name).ToHashSet(StringComparer.OrdinalIgnoreCase);
        string Stem(string n) => DrawerStore.Stem(n, names.Contains);
        var files = names.Where(n => item.Folder.Length > 0 ? Stem(n).Equals(Stem(item.Names[0]), StringComparison.OrdinalIgnoreCase) : item.Names.Contains(n, StringComparer.OrdinalIgnoreCase))
            .Where(n => DrawerStore.ValidName(n) && !DrawerStore.Pending(n)).Select(n => Below(item.Folder, n)).ToArray();
        if (files.Any(f => (File.GetAttributes(to.Full(f)) & FileAttributes.ReadOnly) != 0))
            throw new DrawerError("읽기 전용 파일이라 고칠 수 없습니다.", "The file is read-only.");
        // Words, a sound and a photo go along with their page.
        var second = item.Folder.Length == 0 ? [] : files.Select(f => DrawerStore.Second(f, to.Info(f).Kind)).OfType<string>().ToHashSet(StringComparer.OrdinalIgnoreCase);
        foreach (string f in files.OrderBy(second.Contains))
            if (to.Taken(f)) away.Add(to.Throw(f, DrawerStore.Minutes(DateTime.Now)));
    }

    /// <param name="over">Also replace the files that differ. What was there is in the trash then.</param>
    /// <returns>Things restored and things that failed, with the first reason.</returns>
    public static (int Done, int Failed, Exception? Why) Apply(RestorePlan plan, bool over,
        IProgress<(int Done, int All)>? report = null, CancellationToken stop = default)
    {
        var items = over ? plan.Missing.Concat(plan.Changed).ToArray() : plan.Missing.ToArray();
        long bytes = 0;
        foreach (var i in items) foreach (string n in i.Names) bytes += new FileInfo(plan.From.Full(Below(i.Folder, n))).Length;
        plan.To.Present();
        Room(plan.To.Root, bytes);
        int done = 0, failed = 0;
        Exception? why = null;
        foreach (var month in items.GroupBy(i => i.Folder, StringComparer.OrdinalIgnoreCase))
        {
            var written = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (var item in month)
            {
                stop.ThrowIfCancellationRequested();
                List<string> away = [], made = [];
                try
                {
                    plan.To.MakeFolder(item.Folder);
                    // Any other one that was saved there meanwhile as well
                    if (over && item.Names.Any(n => plan.To.Taken(Below(item.Folder, n)) && !SameFile(plan.From.Full(Below(item.Folder, n)), plan.To.Full(Below(item.Folder, n)), stop)))
                        Away(plan.To, item, away);
                    foreach (string n in item.Names)
                    {
                        string file = Below(item.Folder, n), a = plan.From.Full(file), b = plan.To.Full(file);
                        // Made after the comparison: leave it.
                        if (!over && plan.To.Taken(file)) throw new DrawerError("그사이에 파일이 바뀌었습니다. 다시 해 주세요.", "Files have changed meanwhile. Try again.");
                        if (plan.To.Taken(file) && SameFile(a, b, stop)) continue;
                        DrawerStore.Replace(b, output => Pour(a, output, stop), fresh => SameFile(a, fresh, stop), File.GetLastWriteTime(a));
                        made.Add(b);
                    }
                    written.UnionWith(item.Names);
                    done++;
                }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException or OperationCanceledException)
                {
                    // Half a page is none: the one before comes back.
                    if (away.Count > 0) foreach (string f in made) DrawerStore.TryDelete(f);
                    foreach (string f in Enumerable.Reverse(away))
                        try { plan.To.Restore(f); } catch (Exception x) when (x is IOException or UnauthorizedAccessException) { }
                    if (e is OperationCanceledException) throw;
                    plan.To.Present();
                    failed++;
                    why ??= e;
                }
                report?.Report((done + failed, items.Length));
            }
            if (written.Count == 0 || month.Key.Length == 0 || DrawerStore.Apart(month.Key)) continue;
            try { if (plan.From.Ini(month.Key) is { } ini) plan.To.Merge(month.Key, ini, written.Contains, _ => true); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { plan.To.Present(); why ??= e; }
        }
        return (done, failed, why);
    }

    // ---- Stamps ------------------------------------------------------------

    /// <summary>Pictures for the console's stamps, made as small as it wants them.</summary>
    public static (List<string> Files, Exception? Why) AddStamps(DrawerStore store, IEnumerable<string> pictures, CancellationToken stop = default)
    {
        store.Present();
        string folder = Path.Combine(store.Root, DrawerStore.Stamps);
        int next = 1, count = 0;
        if (Directory.Exists(folder))
            foreach (string f in Directory.EnumerateFiles(folder, "*.png"))
            {
                string stem = Path.GetFileNameWithoutExtension(f);
                count++;
                // The highest number is the newest for the console.
                if (stem.StartsWith("stamp-", StringComparison.OrdinalIgnoreCase) && stem.Length <= 14 &&
                    int.TryParse(stem.AsSpan(6), NumberStyles.None, CultureInfo.InvariantCulture, out int n)) next = Math.Max(next, n + 1);
            }
        var made = new List<string>();
        Exception? why = null;
        foreach (string picture in pictures)
        {
            stop.ThrowIfCancellationRequested();
            try
            {
                if (count >= DrawerStore.StampLimit)
                    throw new DrawerError($"도장은 {DrawerStore.StampLimit}개까지 넣을 수 있습니다.", $"There is room for {DrawerStore.StampLimit} stamps.");
                byte[] small = NotePicture.Stamp(DrawerStore.ReadSmall(picture, NotePicture.Limit));
                store.MakeFolder(DrawerStore.Stamps);
                string file = $"{DrawerStore.Stamps}/stamp-{next:000}.png";
                if (store.Taken(file)) throw new DrawerError("같은 이름이 이미 있습니다.", "That name is taken.");
                DrawerStore.Replace(store.Full(file), small);
                made.Add(file);
                next++;
                count++;
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { store.Present(); why ??= e; }
        }
        return (made, why);
    }
}
