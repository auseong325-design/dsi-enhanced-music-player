using System.Diagnostics;
using System.Security.Cryptography;
using System.Text;
using DsiMusic.Wifi;

namespace DsiMusic.Desktop;

// A copy of the drawer on this PC that only takes over what changed. A page,
// its words, its sound or its photo and its entry in month.ini are one thing
// and go together. What changed on both sides since the last time is kept
// twice, under two names; the two lists of the desk are joined line by line.
// Nothing is ever deleted: what a newer version replaces goes to the trash of
// that side's drawer, whole, and can be put back from there.
internal static class SyncDrawer
{
    /// <summary>One thing as it was when both sides were last the same, or known to differ.</summary>
    internal sealed class Base
    {
        // Sizes and dates, to see without reading that nothing happened
        public string CardStamp { get; set; } = "";
        public string PcStamp { get; set; } = "";
        // Contents by file name; "" is the entry in month.ini. Null: not on that side.
        public Dictionary<string, string>? Card { get; set; }
        public Dictionary<string, string>? Pc { get; set; }
        // Of a list of the desk: the lines that both sides had
        public string? Text { get; set; }
    }
    internal enum State { OnlyCard, OnlyPc, Card, Pc, Both, Same }
    internal sealed record Thing(string Folder, string Stem, State State, string[] CardFiles, string[] PcFiles)
    {
        // What it looked like when it was compared, and the contents that were read for that
        internal string CardStamp = "", PcStamp = "";
        internal Dictionary<string, string>? Card, Pc;
    }
    internal sealed class Plan
    {
        public required DrawerStore Pc;
        public readonly List<Thing> Things = [];
        public int Count(params State[] states) => Things.Count(t => states.Contains(t.State));
        public int ToPc => Count(State.OnlyCard, State.Card, State.Both);
        public int ToCard => Count(State.OnlyPc, State.Pc, State.Both);
    }

    private const string Root = TransferPaths.Drawer, Part = ".~sync-";
    private static readonly StringComparer AnyCase = StringComparer.OrdinalIgnoreCase;
    private static string Below(string folder, string name) => folder.Length == 0 ? name : folder + "/" + name;
    private static bool HasList(string folder) => folder.Length > 0 && !DrawerStore.Apart(folder);
    private static bool Wanted(string folder, string name) => DrawerStore.ValidName(name) && TransferPaths.Name(name) && !DrawerStore.Pending(name) &&
        (folder.Length > 0 ? !name.Equals("month.ini", StringComparison.OrdinalIgnoreCase) : DrawerStore.Loose.Contains(name, AnyCase));

    // ---- Looking -----------------------------------------------------------------

    private sealed class Side(string stem)
    {
        public readonly string Stem = stem;
        public readonly SortedDictionary<string, (long Size, uint Time)> Files = new(AnyCase);
        public readonly SortedDictionary<string, Note> Notes = new(AnyCase);    // their entries
        public string Entry = "";
        public string Stamp => string.Join('|', Files.Select(f => $"{f.Key.ToLowerInvariant()}:{f.Value.Size}:{f.Value.Time}")) + "|" +
            (Entry.Length == 0 ? "" : Convert.ToHexStringLower(MD5.HashData(Encoding.UTF8.GetBytes(Entry))));

        // What goes along with another file of this thing: words, a sound, a photo
        public bool Second(string name) => Files.Keys.Any(f => DrawerStore.Second("a/" + f, Notes.TryGetValue(f, out var n) ? n.Kind : DrawerStore.Fresh("a/" + f).Kind) is { } s &&
            s[2..].Equals(name, StringComparison.OrdinalIgnoreCase));
        /// <summary>The file with the entry first, what goes along with it last.</summary>
        public string[] Order() => [.. Files.Keys.OrderBy(Second).ThenBy(n => !Notes.ContainsKey(n))];
    }

    // One side of a folder. A long list is not read again for every note, but
    // often enough to see what somebody does there meanwhile.
    private sealed class Half(string folder, Func<IEnumerable<CardItem>> list, Func<byte[]?> ini)
    {
        private readonly Stopwatch age = new();
        private long took;
        public Dictionary<string, Side> Things = new(AnyCase);
        public HashSet<string> Names = new(AnyCase);
        public Half? Other;
        public bool Old => !age.IsRunning || age.ElapsedMilliseconds > took * 10;
        public Half Read()
        {
            long start = Stopwatch.GetTimestamp();
            var files = list().Where(f => !f.Directory && f.Size > 0 && Wanted(folder, f.Name)).ToArray();
            var notes = files.Length > 0 && HasList(folder) ? DrawerStore.Entries(folder, ini()) : [];
            Names = files.Select(f => f.Name).ToHashSet(AnyCase);
            Things = new(AnyCase);
            foreach (var f in files)
            {
                // The words of a photo may be on the other side.
                string stem = DrawerStore.Stem(f.Name, n => Names.Contains(n) || Other?.Names.Contains(n) == true);
                if (!Things.TryGetValue(stem, out var side)) Things[stem] = side = new(stem);
                side.Files[f.Name] = (f.Size, f.Time);
                if (!notes.TryGetValue(f.Name, out var n)) continue;
                n.File = folder + "/" + f.Name;
                side.Notes[f.Name] = n;
            }
            foreach (var side in Things.Values) side.Entry = string.Concat(side.Notes.Values.Select(n => Encoding.UTF8.GetString(DrawerStore.Rewrite([], "", n))));
            took = (long)Stopwatch.GetElapsedTime(start).TotalMilliseconds;
            age.Restart();
            return this;
        }
        public Side? this[string stem] => (Old ? Read() : this).Things.GetValueOrDefault(stem);
    }
    private static (Half Card, Half Pc) Look(SyncCard card, DrawerStore pc, string folder)
    {
        var there = new Half(folder, () => card.Folder(Below(Root, folder).TrimEnd('/')), () => card.Read($"{Root}/{folder}/month.ini", DrawerStore.IniLimit));
        var here = new Half(folder, () => Local(Path.Combine(pc.Root, folder)), () => { try { return pc.Ini(folder); } catch (DrawerError) { return null; } }) { Other = there };
        there.Other = here;
        // The other names are known when the first one is read again.
        here.Read();
        there.Read();
        return (there, here.Names.Count > 0 ? here.Read() : here);
    }

    private static IEnumerable<string> Places(IEnumerable<CardItem> items) => items.Where(i => i.Directory && DrawerStore.IsPlace(i.Name) &&
        !i.Name.Equals(DrawerStore.Trash, StringComparison.OrdinalIgnoreCase)).Select(i => i.Name).Append("");

    private static IEnumerable<CardItem> Local(string folder)
    {
        var d = new DirectoryInfo(folder);
        if (!d.Exists) return [];
        return [.. d.EnumerateFileSystemInfos().Where(f => !DrawerStore.Linked(f.FullName)).Select(f => new CardItem(f.Name, f is DirectoryInfo, f is FileInfo i ? i.Length : 0, FolderCard.Time(f.LastWriteTime)))];
    }

    // ---- Comparing ---------------------------------------------------------------

    /// <summary>Compares the drawer of the card with the copy in `folder` of this PC.</summary>
    public static Plan Compare(SyncCard card, SyncBook book, DrawerStore pc, IProgress<(int Done, int All)>? report = null)
    {
        var plan = new Plan { Pc = pc };
        var looks = new List<(string Folder, Half Card, Half Pc)>();
        foreach (string folder in Places(card.Folder(Root)).Concat(Places(Local(pc.Root))).Distinct(AnyCase).Order(AnyCase).ToArray())
        {
            card.Stop.ThrowIfCancellationRequested();
            // As the card does with its own: a page whose save was cut off has no name before that.
            pc.RecoverAll(folder);
            var (there, here) = Look(card, pc, folder);
            looks.Add((folder, there, here));
        }
        int all = looks.Sum(l => l.Card.Things.Keys.Union(l.Pc.Things.Keys, AnyCase).Count()), done = 0;
        foreach (var (folder, there, here) in looks)
            foreach (string stem in there.Things.Keys.Union(here.Things.Keys, AnyCase).Order(AnyCase))
            {
                card.Stop.ThrowIfCancellationRequested();
                report?.Report((++done, all));
                var c = there.Things.GetValueOrDefault(stem);
                var p = here.Things.GetValueOrDefault(stem);
                var t = new Thing(folder, stem, State.Same, c?.Files.Keys.ToArray() ?? [], p?.Files.Keys.ToArray() ?? []) { CardStamp = c?.Stamp ?? "", PcStamp = p?.Stamp ?? "" };
                var state = Decide(card, book, pc, t, c, p);    // keeps in t what it read
                plan.Things.Add(t with { State = state });
            }
        return plan;
    }

    private static State Decide(SyncCard card, SyncBook book, DrawerStore pc, Thing t, Side? c, Side? p)
    {
        string name = Below(t.Folder, t.Stem);
        book.Drawer.TryGetValue(name, out var b);
        if (p == null)
            // Kept twice: the PC has it under its first name.
            return b is { Pc: null, Card: not null } && b.CardStamp == t.CardStamp ? State.Same : State.OnlyCard;
        if (c == null) return b is { Card: null, Pc: not null } && b.PcStamp == t.PcStamp ? State.Same : State.OnlyPc;
        if (b is { Card: not null, Pc: not null } && b.CardStamp == t.CardStamp && b.PcStamp == t.PcStamp) return State.Same;
        var cs = t.Card = Contents(c, n => Convert.ToHexStringLower(card.Sum(Below(Root, Below(t.Folder, n))).Sum));
        var ps = t.Pc = Contents(p, n => Print(pc.Full(Below(t.Folder, n)), card.Stop));
        State Known()
        {
            book.Drawer[name] = new() { CardStamp = t.CardStamp, PcStamp = t.PcStamp, Card = cs, Pc = ps, Text = Had(pc, t.Folder, t.PcFiles[0]) };
            return State.Same;
        }
        if (Alike(cs, ps, true)) return Known();
        // A part that is the same on the other side is no change of this one, and
        // neither is one that is only missing: it may be a copy that was cut off.
        static bool Changed(Dictionary<string, string> now, Dictionary<string, string> other, Dictionary<string, string>? was) =>
            now.Any(x => (was == null || !was.TryGetValue(x.Key, out var w) || w != x.Value) && (other.TryGetValue(x.Key, out var o) ? o != x.Value : was != null));
        bool cardChanged = Changed(cs, ps, b?.Card), pcChanged = Changed(ps, cs, b?.Pc);
        // Two versions since the last time already
        if (b is { Card: not null, Pc: not null } && !Alike(b.Card, b.Pc, false)) return cardChanged || pcChanged ? State.Both : Known();
        // The same files with another entry: a title, a date. No reason for a second copy.
        if (cardChanged && pcChanged) return Alike(cs, ps, false) ? State.Card : State.Both;
        if (cardChanged || pcChanged) return cardChanged ? State.Card : State.Pc;
        // One of them only has more.
        return cs.Keys.All(ps.ContainsKey) ? State.Pc : State.Card;
    }
    private static bool Alike(Dictionary<string, string> a, Dictionary<string, string> b, bool entry) =>
        a.Keys.Union(b.Keys, AnyCase).All(k => k.Length == 0 && !entry || a.TryGetValue(k, out var x) && b.TryGetValue(k, out var y) && x == y);
    private static Dictionary<string, string> Contents(Side s, Func<string, string> sum)
    {
        var all = new Dictionary<string, string>(AnyCase);
        foreach (string n in s.Files.Keys) all[n] = sum(n);
        if (s.Entry.Length > 0) all[""] = s.Entry;
        return all;
    }
    private static string Print(string file, CancellationToken stop = default)
    {
        using var s = File.OpenRead(file);
        return Convert.ToHexStringLower(SyncCard.Print(s, stop));
    }

    // ---- The lists of the desk ---------------------------------------------------

    // Lines without the marks of the system that wrote them.
    private static string Words(byte[] raw) => (NoteText.Read(raw) ?? throw new DrawerError("글을 읽지 못했습니다.", "The text could not be read.")).Text.Replace("\r\n", "\n").Replace('\r', '\n');
    // The lines of a list of the desk to compare with the next time. Null: any other file, or no text.
    private static string? Had(DrawerStore pc, string folder, string name)
    {
        if (folder.Length > 0) return null;
        try { return Words(DrawerStore.ReadSmall(pc.Full(name), 4 * DrawerStore.TextLimit)); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return null; }
    }
    private static string[] Lines(string text) => text.Length == 0 ? [] : (text[^1] == '\n' ? text[..^1] : text).Split('\n');

    /// <summary>Both versions of a list, line by line. A line that was edited or removed on one side since `was` changes; without `was` every line stays.</summary>
    internal static string Join(string here, string there, string? was)
    {
        static Dictionary<string, int> Count(string text) => Lines(text).GroupBy(l => l).ToDictionary(g => g.Key, g => g.Count());
        var (a, b, c) = (Count(here), Count(there), was == null ? null : Count(was));
        int Wanted(string line)
        {
            int x = a.GetValueOrDefault(line), y = b.GetValueOrDefault(line), old = c?.GetValueOrDefault(line) ?? -1;
            return x == old ? y : y == old ? x : Math.Max(x, y);
        }
        var all = new LinkedList<string>();
        var known = new Dictionary<string, List<LinkedListNode<string>>>();
        List<LinkedListNode<string>> Of(string line) => known.TryGetValue(line, out var n) ? n : known[line] = [];
        foreach (string line in Lines(here)) if (Of(line).Count < Wanted(line)) Of(line).Add(all.AddLast(line));
        // What only the card has comes behind the line it follows there.
        LinkedListNode<string>? at = null;
        var seen = new Dictionary<string, int>();
        foreach (string line in Lines(there))
        {
            int n = seen[line] = seen.GetValueOrDefault(line) + 1;
            if (n <= Of(line).Count) at = Of(line)[n - 1];
            else if (Of(line).Count < Wanted(line)) Of(line).Add(at = at == null ? all.AddFirst(line) : all.AddAfter(at, line));
        }
        return string.Join('\n', all) + "\n";
    }

    // ---- Doing it ----------------------------------------------------------------

    /// <param name="Later">Changed since the comparison: left as they are for the next one.</param>
    internal sealed record Result(int Done, int Twice, int Failed, Exception? Why, int Later = 0);

    /// <summary>The changes of the card into the copy on this PC.</summary>
    public static Result ToPc(SyncCard card, SyncBook book, Plan plan, IProgress<(int Done, int All)>? report = null) =>
        Run(card, book, plan.Pc, plan.Things.Where(t => t.State is State.OnlyCard or State.Card or State.Both).ToArray(), true, report);

    /// <summary>What is newer in the copy, or missing on the card, back to the card.</summary>
    public static Result ToCard(SyncCard card, SyncBook book, Plan plan, IProgress<(int Done, int All)>? report = null) =>
        Run(card, book, plan.Pc, plan.Things.Where(t => t.State is State.OnlyPc or State.Pc or State.Both).ToArray(), false, report);

    private static Result Run(SyncCard card, SyncBook book, DrawerStore pc, Thing[] things, bool toPc, IProgress<(int Done, int All)>? report)
    {
        int done = 0, twice = 0, failed = 0, later = 0;
        Exception? why = null;
        foreach (var month in things.GroupBy(t => t.Folder, AnyCase))
        {
            Work? work = null;
            try
            {
                foreach (var t in month)
                {
                    card.Stop.ThrowIfCancellationRequested();
                    try
                    {
                        work ??= new(card, book, pc, month.Key, toPc);
                        if (!work.Do(t)) later++;
                        else { done++; if (t.State == State.Both && month.Key.Length > 0) twice++; }
                    }
                    catch (Exception e) when (e is IOException or UnauthorizedAccessException && e is not CardError { Gone: true } and not CardError { Full: true }) { failed++; why ??= e; }
                    report?.Report((done + failed + later, things.Length));
                }
            }
            finally
            {
                // The files are there. Their entries are one save of the list, also
                // when it was stopped in between; without them the next time adds them.
                var stop = card.Stop;
                card.Stop = default;
                int lost = 0;
                try { lost = work?.Finish(ref why) ?? 0; book.Save(); }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException) { why ??= e; }
                finally { card.Stop = stop; }
                done -= lost;
                failed += lost;
            }
        }
        return new(done, twice, failed, why, later);
    }

    // The things of one folder, on their way to one side.
    private sealed class Work
    {
        private sealed record Placed(Thing Thing, Side From, string Stem, bool Entry, Dictionary<string, string> Is, Dictionary<string, (long Size, uint Time)> Files);
        private readonly SyncCard card;
        private readonly SyncBook book;
        private readonly DrawerStore pc;
        private readonly string folder;
        private readonly bool toPc;
        private readonly Half there, here;
        private readonly List<Placed> placed = [];
        private readonly List<Note> notes = [];
        private readonly HashSet<string> given = new(AnyCase);
        private readonly uint now = DrawerStore.Minutes(DateTime.Now);

        public Work(SyncCard card, SyncBook book, DrawerStore pc, string folder, bool toPc)
        {
            (this.card, this.book, this.pc, this.folder, this.toPc) = (card, book, pc, folder, toPc);
            if (toPc)
            {
                pc.MakeFolder(folder);
                // Of a try that was cut off
                foreach (string f in Directory.EnumerateFiles(Path.Combine(pc.Root, folder), Part + "*.part").ToArray()) DrawerStore.TryDelete(f);
            }
            (there, here) = Look(card, pc, folder);
        }

        private bool Changed(Thing t) => (there[t.Stem]?.Stamp ?? "") != t.CardStamp || (here[t.Stem]?.Stamp ?? "") != t.PcStamp;
        // The list of the folder may be a moment old. These files are looked at now.
        private bool Untouched(Side? p) => p == null || p.Files.All(f => new FileInfo(pc.Full(Below(folder, f.Key))) is { Exists: true } i && i.Length == f.Value.Size && FolderCard.Time(i.LastWriteTime) == f.Value.Time);
        private string Temp(int i) => Path.Combine(pc.Root, folder, $"{Part}{i}.part");

        /// <summary>False: one of the sides changed since the comparison. Nothing is written then.</summary>
        public bool Do(Thing t)
        {
            if (Changed(t)) return false;
            bool twice = t.State == State.Both;
            if (twice && folder.Length == 0) return DoLines(t);
            var c = there.Things.GetValueOrDefault(t.Stem);
            var p = here.Things.GetValueOrDefault(t.Stem);
            var (from, to) = toPc ? (c!, p) : (p!, c);
            var (mine, other) = toPc ? (t.Card, t.Pc) : (t.Pc, t.Card);
            string stem = twice ? Free(t) : t.Stem;
            // A page of which a part differs makes way as a whole. Otherwise only
            // what is missing comes along.
            bool replace = !twice && to != null && mine!.Any(x => other!.TryGetValue(x.Key, out var y) && x.Value != y), all = to == null || twice || replace;
            string[] names = [.. from.Order().Where(n => all || !to!.Files.ContainsKey(n))];
            string As(string n) => stem + n[t.Stem.Length..];
            var one = new Placed(t, from, stem, from.Notes.Count > 0 && (all || to!.Notes.Count == 0), new(AnyCase), new(AnyCase));
            if (!(toPc ? Here(from, p, replace, names, As, one) : There(c, from, replace, names, As, one))) return false;
            // What was there already
            if (!all) foreach (string n in to!.Files.Keys) if (!one.Is.ContainsKey(n)) { one.Is[n] = other![n]; one.Files[n] = to.Files[n]; }
            if (one.Entry)
                foreach (var (n, note) in from.Notes)
                {
                    var copy = note.Clone();
                    copy.File = folder + "/" + As(n);
                    notes.Add(copy);
                }
            placed.Add(one);
            return true;
        }

        private bool Here(Side from, Side? old, bool replace, string[] names, Func<string, string> As, Placed one)
        {
            try
            {
                for (int i = 0; i < names.Length; i++)
                {
                    string temp = Temp(i), n = names[i];
                    DrawerStore.TryDelete(temp);
                    card.Fetch(Below(Root, Below(folder, n)), temp);
                    if (new FileInfo(temp).Length != from.Files[n].Size) return false;
                    // The date of the card stays readable in the copy.
                    if (from.Files[n].Time > 0) File.SetLastWriteTime(temp, new DateTime(1970, 1, 1, 0, 0, 0, DateTimeKind.Local).AddSeconds(from.Files[n].Time));
                    one.Is[As(n)] = Print(temp, card.Stop);
                    one.Files[As(n)] = (from.Files[n].Size, FolderCard.Time(File.GetLastWriteTime(temp)));
                }
                // That may have taken a while.
                if (names.Any(n => pc.Taken(Below(folder, As(n))) && !(replace && old!.Files.ContainsKey(n)))) return false;
                if (here.Old && (here[one.Thing.Stem]?.Stamp ?? "") != one.Thing.PcStamp || !Untouched(old)) return false;
                Swap(replace ? old : null, [.. names.Select((n, i) => (Temp(i), Below(folder, As(n))))]);
                return true;
            }
            finally { for (int i = 0; i < names.Length; i++) DrawerStore.TryDelete(Temp(i)); }
        }

        // The old page into the trash of the copy, then the new files get their names.
        private void Swap(Side? old, (string Temp, string To)[] files)
        {
            var away = new List<string>();
            var made = new List<string>();
            try
            {
                if (old != null)
                    foreach (string n in old.Order())
                        if (pc.Taken(Below(folder, n))) away.Add(pc.Throw(Below(folder, n), now));
                foreach (var (temp, to) in files)
                {
                    string path = pc.Full(to);
                    DrawerStore.Move(temp, path);
                    made.Add(path);
                }
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException)
            {
                foreach (string f in made) DrawerStore.TryDelete(f);
                foreach (string f in Enumerable.Reverse(away))
                    try { pc.Restore(f); } catch (Exception x) when (x is IOException or UnauthorizedAccessException) { }
                throw;
            }
        }

        private bool There(Side? old, Side from, bool replace, string[] names, Func<string, string> As, Placed one)
        {
            // What the new version does not have. The rest leaves when the new files come.
            if (replace) foreach (string n in old!.Order()) if (!from.Files.ContainsKey(n) && !old.Second(n)) card.Throw(Below(Root, Below(folder, n)));
            foreach (string n in names)
            {
                using var s = File.OpenRead(pc.Full(Below(folder, n)));
                uint time = card.Put(s, SyncMusic.Hash(s, card.Stop), Below(Root, Below(folder, As(n))), replace, true);
                one.Is[As(n)] = Convert.ToHexStringLower(SyncCard.Print(s, card.Stop));
                one.Files[As(n)] = (s.Length, time);
            }
            return true;
        }

        private bool DoLines(Thing t)
        {
            string name = t.CardFiles[0], file = pc.Full(name), temp = Temp(0);
            var c = there.Things[t.Stem];
            var p = here.Things[t.Stem];
            try
            {
                DrawerStore.TryDelete(temp);
                card.Fetch(Below(Root, name), temp);
                byte[] onCard = DrawerStore.ReadSmall(temp, 4 * DrawerStore.TextLimit), onPc = DrawerStore.ReadSmall(file, 4 * DrawerStore.TextLimit);
                if (onCard.Length != c.Files[name].Size) return false;
                byte[] both = Encoding.UTF8.GetBytes(Join(Words(onPc), Words(onCard), book.Drawer.GetValueOrDefault(t.Stem)?.Text));
                if (both.Length > DrawerStore.TextLimit) throw new DrawerError("양쪽을 합치면 목록이 너무 길어집니다. 끝난 줄을 지워 주세요.", "Together the list would be too long. Remove some lines that are done.");
                if (!both.AsSpan().SequenceEqual(toPc ? onPc : onCard))
                    if (toPc)
                    {
                        if (!Untouched(p)) return false;
                        DrawerStore.TryDelete(temp);
                        using (var output = new FileStream(temp, FileMode.CreateNew, FileAccess.Write)) { output.Write(both); output.Flush(true); }
                        Swap(p, [(temp, name)]);
                    }
                    else card.Put(both, Below(Root, name), true, true);
                // Both come from the version of the side that was only read. What
                // the other one has more is a change of that one now.
                byte[] first = toPc ? onCard : onPc;
                Dictionary<string, string> Is() => new() { [name] = Convert.ToHexStringLower(SyncCard.Print(new MemoryStream(first))) };
                book.Drawer[t.Stem] = new() { CardStamp = toPc ? t.CardStamp : "", PcStamp = toPc ? "" : t.PcStamp, Card = Is(), Pc = Is(), Text = Words(first) };
                return true;
            }
            finally { DrawerStore.TryDelete(temp); }
        }

        // As the console names a second page of the same minute: "1223-2114-2".
        private string Free(Thing t)
        {
            string[] files = [.. t.CardFiles.Concat(t.PcFiles)];
            for (int i = 2; i < 1000; i++)
            {
                string s = $"{t.Stem}-{i}";
                if (files.Any(n => Encoding.UTF8.GetByteCount(Below(folder, s + n[t.Stem.Length..])) >= DrawerStore.NotePath)) break;
                if (there.Things.ContainsKey(s) || here.Things.ContainsKey(s) || files.Any(n => pc.Taken(Below(folder, s + n[t.Stem.Length..]))) || !given.Add(s)) continue;
                return s;
            }
            throw new DrawerError("비어 있는 이름을 찾지 못했습니다.", "No free name was found.");
        }

        /// <summary>Writes the entries of all that came, and remembers how both sides are now.</summary>
        /// <returns>The things that are left without their entry.</returns>
        public int Finish(ref Exception? why)
        {
            if (placed.Count == 0) return 0;
            bool listed = true;
            if (notes.Count > 0)
                try { if (toPc) pc.Put(folder, notes); else card.Entries(folder, notes); }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException) { listed = false; why ??= e; }
            var target = (toPc ? here : there).Read();
            foreach (var one in placed)
            {
                var (t, side) = (one.Thing, target.Things.GetValueOrDefault(one.Stem));
                // Changed again meanwhile, or not complete: the next comparison reads it.
                if (one.Entry && !listed || side == null || side.Files.Count != one.Files.Count || side.Files.Any(f => !one.Files.TryGetValue(f.Key, out var f1) || f1 != f.Value)) continue;
                var there1 = Contents(side, n => one.Is[n]);
                string name = Below(folder, t.Stem);
                if (one.Stem != t.Stem)
                {
                    // Known to differ. The side it came from has the second copy under the first name.
                    book.Drawer[name] = new() { CardStamp = t.CardStamp, PcStamp = t.PcStamp, Card = t.Card, Pc = t.Pc };
                    book.Drawer[Below(folder, one.Stem)] = toPc ? new() { PcStamp = side.Stamp, Pc = there1 } : new() { CardStamp = side.Stamp, Card = there1 };
                    continue;
                }
                var here1 = Contents(one.From, n => one.Is[n]);
                string? text = Had(pc, folder, side.Files.Keys.First());
                book.Drawer[name] = toPc ? new() { CardStamp = t.CardStamp, PcStamp = side.Stamp, Card = here1, Pc = there1, Text = text } :
                    new() { CardStamp = side.Stamp, PcStamp = t.PcStamp, Card = there1, Pc = here1, Text = text };
            }
            return listed ? 0 : placed.Count(o => o.Entry);
        }
    }
}
