using System.Text;

namespace DsiMusic.Desktop;

// The first eight have the numbers and names of the console (studio.twl/notes.h).
internal enum NoteKind { Memo, Sticky, Paint, Diary, Flip, Voice, Photo, Other, Tape, Stamp }

// A message in both languages. Everything else that can go wrong is an
// exception of the system and speaks the language of Windows.
internal sealed class DrawerError(string ko, string en) : IOException(ko)
{
    public string English { get; } = en;
}

internal sealed class Note
{
    public const uint Unknown = uint.MaxValue;
    public string File = "";            // "2026-12/1223-2114.txt", below the drawer
    public NoteKind Kind;
    public int Pin, Color, Weather;
    public uint Date, Gone, At = Unknown, Length;   // minutes since 2000, at: ms in the song, length: seconds
    public string Song = "", Title = "", Artist = "", From = "";
    public long Size;
    // Filled by a worker: the first line, and everything a search looks at.
    public string? Head, Words;
    public int Songs = -1;              // of a tape
    public bool Trashed => File.StartsWith(DrawerStore.Trash + "/", StringComparison.OrdinalIgnoreCase);
    // The film of how a drawing was made. It starts on clean paper.
    public bool Making => Folder.Equals(DrawerStore.Films, StringComparison.OrdinalIgnoreCase);
    public string Folder => File[..File.IndexOf('/')];
    public string Name => File[(File.IndexOf('/') + 1)..];
    public DateTime? When => DrawerStore.Clock(Trashed ? Gone : Date);
    public Note Clone() => (Note)MemberwiseClone();
}

// The drawer of the console, on its card or in a backup: Drawer/YYYY-MM and a
// month.ini in each month, as studio.twl/notes.c reads and writes them. There
// is no window here. Reading changes nothing, also not the leftovers of an
// interrupted write, and every name is checked before it becomes a path.
internal sealed class DrawerStore
{
    internal const string Trash = "Trash", Undated = "undated", Tapes = "Mixtapes", Stamps = "Stickers", Films = "GIF";
    // Limits of the console. A backup may hold more notes than it lists.
    internal const int NotePath = 80, IniLimit = 256 * 1024, TextLimit = 65000, StampLimit = 256, StampName = 48, StampSide = 64;
    internal const int ListLimit = 20_000, TapeLimit = 1 << 20;
    // The two lists of the console's desk lie in the drawer itself. They are
    // no notes, but belong to a backup.
    internal static readonly string[] Loose = ["Todo.txt", "Days.txt"];
    private static readonly string[] Kinds = ["memo", "sticky", "paint", "diary", "flip", "voice", "photo", "file"];
    private static readonly string[] Pins = ["", "song", "page", "photo", "list", "home", "cover"];
    private static readonly DateTime Start = new(2000, 1, 1);

    public string Root { get; }
    // The folder around the drawer. Songs are named from here.
    public string Card { get; }

    public DrawerStore(string root)
    {
        Root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root));
        Card = Path.GetDirectoryName(Root) ?? Root;
    }

    /// <summary>The drawer in a chosen folder: the card, the drawer itself or a backup of it. Null: none.</summary>
    public static string? Find(string folder)
    {
        folder = Path.GetFullPath(folder);
        string below = Path.Combine(folder, "Drawer");
        if (Directory.Exists(below)) return below;
        if (!Directory.Exists(folder)) return null;
        if (string.Equals(Path.GetFileName(Path.TrimEndingDirectorySeparator(folder)), "Drawer", StringComparison.OrdinalIgnoreCase)) return folder;
        return Directory.EnumerateDirectories(folder).Take(4096).Any(d => IsPlace(Path.GetFileName(d))) ? folder : null;
    }

    // ---- Names -------------------------------------------------------------

    internal static bool IsMonth(string s) => s.Length == 7 && s[4] == '-' && Digits(s, 0, 4) >= 0 && Digits(s, 5, 2) >= 0;
    private static bool Is(string a, string b) => string.Equals(a, b, StringComparison.OrdinalIgnoreCase);
    internal static bool IsPlace(string s) => IsMonth(s) || Is(s, Undated) || Is(s, Trash) || Apart(s);
    // Folders without a month.ini. What is in them goes by its place on the card.
    internal static bool Apart(string s) => Is(s, Tapes) || Is(s, Stamps) || Is(s, Films);

    // The rules of FAT and Windows, and no way out of the folder.
    internal static bool ValidName(string s)
    {
        if (s.Length is 0 or > 255 || s is "." or ".." || s[^1] is '.' or ' ' || s[0] == ' ') return false;
        foreach (char c in s) if (c < ' ' || c == 127 || "<>:\"/\\|?*".Contains(c)) return false;
        for (int i = 0; i < s.Length; i++)
            if (char.IsSurrogate(s[i]) && !(char.IsHighSurrogate(s[i]) && i + 1 < s.Length && char.IsLowSurrogate(s[++i]))) return false;
        int dot = s.IndexOf('.');
        string stem = (dot < 0 ? s : s[..dot]).TrimEnd().ToUpperInvariant();
        return stem is not ("CON" or "PRN" or "AUX" or "NUL" or "CONIN$" or "CONOUT$" or "CLOCK$") &&
            !(stem.Length == 4 && (stem.StartsWith("COM") || stem.StartsWith("LPT")) && "0123456789\u00b9\u00b2\u00b3".Contains(stem[3]));
    }

    // Leftovers of a write that was cut off, and the list of the month itself.
    private static bool Skipped(string name) => name[0] == '.' || Is(name, "month.ini") || Pending(name);
    internal static bool Pending(string name) => name.Length > 6 &&
        (name.EndsWith(".dsnew", StringComparison.OrdinalIgnoreCase) || name.EndsWith(".dsold", StringComparison.OrdinalIgnoreCase));

    private static int Bytes(string s) => Encoding.UTF8.GetByteCount(s);

    /// <summary>The path of "folder/name". Throws for everything else, and for a folder that is a link to another place.</summary>
    internal string Full(string file)
    {
        if (Array.Exists(Loose, n => Is(n, file)))
        {
            string list = Path.Combine(Root, file);
            if (Linked(Root) || Linked(list)) throw new DrawerError("다른 곳으로 이어진 폴더는 열지 않습니다.", "Links to other folders are not followed.");
            return list;
        }
        var parts = file.Split('/');
        if (parts.Length != 2 || !IsPlace(parts[0]) || !ValidName(parts[1]))
            throw new DrawerError("서랍 밖의 파일은 다루지 않습니다.", "That file is not in the drawer.");
        string folder = Path.Combine(Root, parts[0]), path = Path.Combine(folder, parts[1]);
        if (Linked(folder) || Linked(path))
            throw new DrawerError("다른 곳으로 이어진 폴더는 열지 않습니다.", "Links to other folders are not followed.");
        return path;
    }

    internal static bool Linked(string path)
    {
        // Files kept online also carry the attribute, but have no target.
        try { return (File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0 && new FileInfo(path).LinkTarget != null; }
        catch (Exception e) when (e is FileNotFoundException or DirectoryNotFoundException) { return false; }
    }

    // The card may be gone. A folder must never be made again in its place.
    internal void Present()
    {
        if (!Directory.Exists(Root)) throw new DrawerError("카드나 폴더가 없어졌습니다. 다시 연결해 주세요.", "The card or folder is gone. Connect it again.");
    }

    internal void MakeFolder(string name)
    {
        Present();
        if (name.Length == 0) return;
        string path = Path.Combine(Root, name);
        if (Linked(path)) throw new DrawerError("다른 곳으로 이어진 폴더는 열지 않습니다.", "Links to other folders are not followed.");
        Directory.CreateDirectory(path);
    }

    internal bool Taken(string file)
    {
        // Anything but a clear "not there" counts as there.
        try { File.GetAttributes(Full(file)); return true; }
        catch (Exception e) when (e is FileNotFoundException or DirectoryNotFoundException) { return false; }
    }

    /// <summary>Where a song of a note or a tape is on this card. Null: not a place on the card.</summary>
    internal string? OnCard(string song, bool tape)
    {
        song = song.Replace('\\', '/');
        bool top = !tape;
        foreach (string drive in new[] { "sd:/", "fat:/" })
            if (song.StartsWith(drive, StringComparison.OrdinalIgnoreCase)) { song = song[drive.Length..]; top = true; }
        if (song.StartsWith('/')) top = true;
        // A tape names its songs from its own folder.
        var parts = top ? new List<string>() : ["Drawer", Tapes];
        foreach (string p in song.Split('/'))
        {
            if (p.Length == 0 || p == ".") continue;
            if (p == "..") { if (parts.Count == 0) return null; parts.RemoveAt(parts.Count - 1); }
            else if (!ValidName(p)) return null;
            else parts.Add(p);
        }
        if (parts.Count == 0) return null;
        if (!tape || parts.Count < 3 || parts[0] != "Drawer") return Path.Combine([Card, .. parts]);
        return Path.Combine([Root, .. parts.Skip(1)]);
    }

    // ---- Dates -------------------------------------------------------------

    private static int Digits(ReadOnlySpan<char> s, int at, int n)
    {
        int v = 0;
        if (at + n > s.Length) return -1;
        for (int i = at; i < at + n; i++)
        {
            if (s[i] is < '0' or > '9') return -1;
            v = v * 10 + s[i] - '0';
        }
        return v;
    }

    // A console with an empty clock battery starts at 2000.
    internal static uint Minutes(int y, int m, int d, int h, int min) =>
        y is < 2005 or > 2199 || m is < 1 or > 12 || d < 1 || d > DateTime.DaysInMonth(y, m) || h is < 0 or > 23 || min is < 0 or > 59 ? 0 :
            (uint)(new DateTime(y, m, d, h, min, 0) - Start).TotalMinutes;
    internal static uint Minutes(DateTime t) => Minutes(t.Year, t.Month, t.Day, t.Hour, t.Minute);
    internal static DateTime? Clock(uint minutes) => minutes is 0 or > 105_190_000 ? null : Start.AddMinutes(minutes);

    private static uint DateOf(string file)
    {
        // "GIF/20261223-211455.gif", how a drawing was made
        if (file.Length >= 19 && file[3] == '/' && file[12] == '-' && Is(file[..3], Films))
            return Minutes(Digits(file, 4, 4), Digits(file, 8, 2), Digits(file, 10, 2), Digits(file, 13, 2), Digits(file, 15, 2));
        // "2026-12/1223-2114"
        if (file.Length < 17 || file[4] != '-' || file[7] != '/' || file[12] != '-') return 0;
        int m = Digits(file, 5, 2);
        return m == Digits(file, 8, 2) ? Minutes(Digits(file, 0, 4), m, Digits(file, 10, 2), Digits(file, 13, 2), Digits(file, 15, 2)) : 0;
    }

    private static NoteKind KindOf(string file)
    {
        string folder = file[..file.IndexOf('/')];
        if (Is(folder, Tapes)) return NoteKind.Tape;
        if (Is(folder, Stamps)) return NoteKind.Stamp;
        return Path.GetExtension(file).ToLowerInvariant() switch
        {
            ".txt" or ".md" => NoteKind.Memo,
            ".png" => NoteKind.Paint,
            ".gif" => NoteKind.Flip,
            ".wav" => NoteKind.Voice,
            ".jpg" or ".jpeg" => NoteKind.Photo,
            _ => NoteKind.Other
        };
    }

    // A diary page keeps its words, a flipbook its sound, a memo its photo, in
    // a second file of the same name. That one goes wherever the first goes
    // and is not listed.
    private const string Photo = "-p.jpg";
    internal static string? Second(string file, NoteKind kind)
    {
        string? end = kind switch { NoteKind.Diary => ".txt", NoteKind.Flip => ".wav", NoteKind.Memo => Photo, _ => null };
        if (end == null) return null;
        int dot = file.LastIndexOf('.'), slash = file.IndexOf('/');
        string name = (dot > slash ? file[..dot] : file) + end;
        return Is(name, file) ? null : name;
    }

    /// <summary>What the files of one thing have in common: "1223-2114" of "1223-2114.txt" and of its photo "1223-2114-p.jpg".</summary>
    /// <param name="there">Whether a file of that name lies in the same folder.</param>
    internal static string Stem(string name, Func<string, bool> there)
    {
        string stem = Path.GetFileNameWithoutExtension(name);
        if (name.Length <= Photo.Length || !name.EndsWith(Photo, StringComparison.OrdinalIgnoreCase)) return stem;
        string memo = name[..^Photo.Length];
        // The console gave it the name of the minute, or there is a text of that name.
        return memo.Length > 5 && Digits(memo, 0, 4) >= 0 && memo[4] == '-' && Digits(memo, 5, 1) >= 0 || there(memo + ".txt") || there(memo + ".md") ? memo : stem;
    }

    // ---- month.ini ---------------------------------------------------------

    private ref struct Lines(ReadOnlySpan<byte> data)
    {
        private readonly ReadOnlySpan<byte> text = data;
        private int next = 0;
        public int Start;
        public bool Section;
        public ReadOnlySpan<byte> Key, Value;
        public bool Next()
        {
            while (next < text.Length)
            {
                int s = next, n = text[s..].IndexOf((byte)'\n'), e = n < 0 ? text.Length : s + n;
                next = n < 0 ? text.Length : e + 1;
                Start = s;
                if (text[s..e].StartsWith("\ufeff"u8)) s += 3;
                while (e > s && text[e - 1] is (byte)'\r' or (byte)' ' or (byte)'\t') e--;
                while (s < e && text[s] is (byte)' ' or (byte)'\t') s++;
                if (s == e || text[s] is (byte)';' or (byte)'#') continue;
                if (text[s] == '[')
                {
                    if (text[e - 1] != ']') continue;
                    Section = true;
                    Key = text[(s + 1)..(e - 1)];
                    return true;
                }
                int q = text[s..e].IndexOf((byte)'=');
                if (q < 0) continue;
                Section = false;
                Key = text[s..(s + q)].TrimEnd((byte)' ');
                Value = text[(s + q + 1)..e].TrimStart((byte)' ');
                return true;
            }
            return false;
        }
        public readonly bool Named(ReadOnlySpan<byte> name)
        {
            // FAT names ignore ASCII case.
            if (Key.Length != name.Length) return false;
            for (int i = 0; i < name.Length; i++) if (Lower(Key[i]) != Lower(name[i])) return false;
            return true;
        }
        private static byte Lower(byte c) => c is >= (byte)'A' and <= (byte)'Z' ? (byte)(c + 32) : c;
    }

    // Never cut a letter in half.
    private static string Cut(ReadOnlySpan<byte> s, int most)
    {
        int n = s.Length;
        if (n >= most) { n = most - 1; while (n > 0 && (s[n] & 0xc0) == 0x80) n--; }
        return Encoding.UTF8.GetString(s[..n]);
    }

    private static uint Number(ReadOnlySpan<byte> s)
    {
        uint v = 0;
        foreach (byte c in s)
        {
            if (c is < (byte)'0' or > (byte)'9' || v >= 400_000_000) break;
            v = v * 10 + c - '0';
        }
        return v;
    }

    private static int Word(ReadOnlySpan<byte> s, string[] words)
    {
        string v = Encoding.Latin1.GetString(s);
        return v.Length == 0 ? -1 : Array.FindIndex(words, w => Is(w, v));
    }

    private static void Field(Note n, in Lines l)
    {
        int v;
        var s = l.Value;
        if (l.Named("kind"u8)) { if ((v = Word(s, Kinds)) >= 0) n.Kind = (NoteKind)v; }
        else if (l.Named("pin"u8)) { if ((v = Word(s, Pins)) >= 0) n.Pin = v; }
        else if (l.Named("color"u8)) n.Color = (int)(Number(s) % 8);
        else if (l.Named("weather"u8)) n.Weather = (int)(Number(s) % 8);
        else if (l.Named("at"u8)) n.At = Number(s);
        else if (l.Named("len"u8)) n.Length = Number(s);
        else if (l.Named("song"u8)) n.Song = Cut(s, 256);
        else if (l.Named("title"u8)) n.Title = Cut(s, 96);
        else if (l.Named("artist"u8)) n.Artist = Cut(s, 64);
        else if (l.Named("from"u8)) n.From = Cut(s, 256);
        else if (s.Length >= 16 && (l.Named("date"u8) || l.Named("deleted"u8)))
        {
            string t = Encoding.Latin1.GetString(s);
            uint when = Minutes(Digits(t, 0, 4), Digits(t, 5, 2), Digits(t, 8, 2), Digits(t, 11, 2), Digits(t, 14, 2));
            if (when == 0) return;
            if (l.Key.Length == 4) n.Date = when; else n.Gone = when;
        }
    }

    internal static Note Fresh(string file) => new() { File = file, Kind = KindOf(file), Date = DateOf(file) };

    // Without the list itself, what an interrupted write left of it, in the
    // order in which the console takes them. Nothing is repaired by reading.
    private byte[]? LoadIni(string month)
    {
        string path = Full(month + "/month.ini");
        foreach (string p in new[] { path, path + ".dsnew", path + ".dsold" })
        {
            var file = new FileInfo(p);
            if (!file.Exists || (p != path && file.Length == 0)) continue;
            if (file.Length > IniLimit) throw new DrawerError($"{month}/month.ini 파일이 너무 큽니다.", $"{month}/month.ini is too large.");
            return File.ReadAllBytes(p);
        }
        return null;
    }

    // Takes the section of old out and, with a note, writes it again at the end.
    internal static byte[] Rewrite(ReadOnlySpan<byte> text, string old, Note? note)
    {
        var name = Encoding.UTF8.GetBytes(old[(old.IndexOf('/') + 1)..]);
        var output = new List<byte>(text.Length + 1200);
        int from = 0, cut = -1;
        var l = new Lines(text);
        while (l.Next())
        {
            if (!l.Section) continue;
            if (cut >= 0) from = l.Start;
            bool hit = l.Named(name);
            if (hit && cut < 0) output.AddRange(text[from..l.Start]);
            cut = hit ? l.Start : -1;
        }
        if (cut < 0) output.AddRange(text[from..]);
        while (output.Count > 0 && output[^1] is (byte)'\n' or (byte)'\r') output.RemoveAt(output.Count - 1);
        if (output.Count > 0) output.Add((byte)'\n');
        if (note == null) return output.ToArray();
        var s = new StringBuilder(output.Count > 0 ? "\n" : "").Append('[').Append(note.Name).Append("]\n");
        void Put(string key, string value)
        {
            if (value.Length == 0) return;
            s.Append(key).Append('=');
            // One value is one line, whatever a tag contains.
            foreach (char c in value) s.Append(c < ' ' ? ' ' : c);
            s.Append('\n');
        }
        string Time(uint t) => Clock(t) is { } d ? d.ToString("yyyy-MM-dd HH:mm", System.Globalization.CultureInfo.InvariantCulture) : "";
        Put("kind", Kinds[Math.Min((int)note.Kind, Kinds.Length - 1)]);
        Put("date", Time(note.Date));
        Put("deleted", Time(note.Gone));
        Put("pin", Pins[note.Pin]);
        if (note.At != Note.Unknown) Put("at", note.At.ToString());
        if (note.Color != 0) Put("color", note.Color.ToString());
        if (note.Weather != 0) Put("weather", note.Weather.ToString());
        Put("song", note.Song);
        Put("title", note.Title);
        Put("artist", note.Artist);
        if (note.Length != 0) Put("len", note.Length.ToString());
        Put("from", note.From);
        output.AddRange(Encoding.UTF8.GetBytes(s.ToString()));
        return output.ToArray();
    }

    private void SaveIni(string month, string old, Note? note) => WriteIni(month, Rewrite(LoadIni(month), old, note));

    private void WriteIni(string month, byte[] text)
    {
        string path = Full(month + "/month.ini");
        if (text.Length > IniLimit && Is(month, Trash)) text = Newest(text);
        if (text.Length > IniLimit) throw new DrawerError($"{month}/month.ini 파일이 너무 커집니다.", $"{month}/month.ini would become too large.");
        Recover(path);
        // A list that was cut off while it was new would be taken for a whole one.
        if (text.Length > 0) { if (!File.Exists(path)) Create(path); Replace(path, text); }
        else Delete(path);
    }

    // The trash is never emptied here. Of a list that gets too long for the
    // console the oldest entries leave; their files stay.
    private static byte[] Newest(byte[] text)
    {
        var l = new Lines(text);
        while (l.Next()) if (l.Section && text.Length - l.Start <= IniLimit * 3 / 4) return text[l.Start..];
        return text;
    }

    /// <summary>Everything a list says, by the names of the files. The last section of a name counts.</summary>
    internal static Dictionary<string, Note> Entries(string folder, byte[]? text)
    {
        var all = new Dictionary<string, Note>(StringComparer.OrdinalIgnoreCase);
        Note? at = null;
        var l = new Lines(text);
        while (l.Next())
            if (l.Section)
            {
                string name = Encoding.UTF8.GetString(l.Key);
                at = null;
                if (ValidName(name)) all[name] = at = Fresh(folder + "/" + name);
            }
            else if (at != null) Field(at, l);
        return all;
    }

    /// <summary>The entries of several files of one month, written once.</summary>
    internal void Put(string month, IEnumerable<Note> notes)
    {
        var text = new List<byte>();
        foreach (var n in notes) { text.AddRange(Rewrite([], "", n)); text.Add((byte)'\n'); }
        if (text.Count > 0) Merge(month, [.. text], _ => true, _ => true);
    }

    /// <summary>What the list of the month says about one file, read again from the card.</summary>
    internal Note Info(string file)
    {
        var n = Fresh(file);
        if (Apart(n.Folder)) return n;
        Describe(n, LoadIni(n.Folder));
        return n;
    }

    internal static bool Describe(Note n, byte[]? text)
    {
        bool found = false, inside = false;
        var name = Encoding.UTF8.GetBytes(n.Name);
        var l = new Lines(text);
        while (l.Next())
            if (l.Section) found |= inside = l.Named(name);
            else if (inside) Field(n, l);
        return found;
    }

    // ---- The list ----------------------------------------------------------

    /// <summary>All notes, newest first, those without a date after them, the trash last.</summary>
    /// <param name="problems">Months that could not be read; the others are listed.</param>
    public List<Note> List(out int problems, CancellationToken stop = default)
    {
        Present();
        problems = 0;
        var all = new List<Note>();
        foreach (var folder in Directory.EnumerateDirectories(Root).Select(p => Path.GetFileName(p)!).Where(IsPlace)
                     .OrderByDescending(m => m, StringComparer.Ordinal).ToArray())
        {
            stop.ThrowIfCancellationRequested();
            if (all.Count >= ListLimit) break;
            try { ListFolder(folder, all); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException)
            {
                Present();
                problems++;
            }
        }
        all.Sort((a, b) =>
        {
            int k = a.Trashed.CompareTo(b.Trashed);
            if (k == 0) k = (b.Trashed ? b.Gone : b.Date).CompareTo(a.Trashed ? a.Gone : a.Date);
            return k != 0 ? k : string.Compare(b.File, a.File, StringComparison.OrdinalIgnoreCase);
        });
        return all;
    }

    private void ListFolder(string folder, List<Note> all)
    {
        string path = Path.Combine(Root, folder);
        if (Linked(path)) return;
        bool tapes = Is(folder, Tapes), stamps = Is(folder, Stamps), films = Is(folder, Films);
        var found = new Dictionary<string, Note>(StringComparer.OrdinalIgnoreCase);
        foreach (var e in new DirectoryInfo(path).EnumerateFiles())
        {
            string name = e.Name;
            if (!ValidName(name) || Skipped(name) || all.Count + found.Count >= ListLimit) continue;
            string end = Path.GetExtension(name).ToLowerInvariant();
            if (tapes && end is not (".m3u8" or ".m3u") || films && end != ".gif" || stamps && (end != ".png" || Bytes(name) >= StampName)) continue;
            if ((e.Attributes & FileAttributes.ReparsePoint) != 0 && e.LinkTarget != null) continue;
            var n = Fresh(folder + "/" + name);
            n.Size = e.Length;
            found[name] = n;
        }
        if (!Apart(folder))
        {
            byte[]? text = null;
            // Files without their list are still files.
            try { text = LoadIni(folder); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { if (found.Count == 0) throw; }
            Note? at = null;
            var l = new Lines(text);
            while (l.Next())
                if (l.Section)
                {
                    // The last section of a name is the valid one.
                    if (found.TryGetValue(Encoding.UTF8.GetString(l.Key), out var known))
                        found[known.Name] = at = new Note { File = known.File, Kind = KindOf(known.File), Date = DateOf(known.File), Size = known.Size };
                    else at = null;
                }
                else if (at != null) Field(at, l);
            foreach (var n in found.Values.ToArray())
                if (Second(n.File, n.Kind) is { } second) found.Remove(second[(folder.Length + 1)..]);
        }
        all.AddRange(found.Values);
    }

    // ---- Safe writing ------------------------------------------------------

    /// <summary>Called before every change of a file. A test throws here: from then on the card is gone.</summary>
    [field: ThreadStatic] internal static Action<string>? Step { get; set; }
    // A list may be read again while the page writes a text.
    private static readonly Lock writing = new();

    internal static void Move(string from, string to) { Step?.Invoke("move"); File.Move(from, to); }
    internal static void Delete(string path)
    {
        if (!File.Exists(path)) return;
        Step?.Invoke("delete");
        File.Delete(path);
    }
    private static void Create(string path) { Step?.Invoke("create"); File.WriteAllBytes(path, "\n"u8); }

    // As the console does it: the new file is written beside the old one and
    // read back, then the names change. After a cut at any point one whole
    // file is left, and the console finds it by its name.
    internal static void Recover(string path)
    {
        string fresh = path + ".dsnew", old = path + ".dsold";
        lock (writing)
        {
            if (File.Exists(path)) { Delete(fresh); Delete(old); return; }
            if (new FileInfo(fresh) is { Exists: true, Length: > 0 }) { Move(fresh, path); Delete(old); }
            else if (File.Exists(old)) { Move(old, path); Delete(fresh); }
        }
    }

    /// <summary>Finishes or takes back every write that was cut off in a folder, "" for the drawer itself, as the console does before it lists one.</summary>
    internal void RecoverAll(string folder)
    {
        string path = Path.Combine(Root, folder);
        if (!Directory.Exists(path) || Linked(path)) return;
        foreach (string file in Directory.EnumerateFiles(path, "*.ds???").Where(Pending).Select(f => f[..^6]).Distinct(StringComparer.OrdinalIgnoreCase).ToArray())
            if (!Linked(file)) try { Recover(file); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        if (folder.Length == 0) try { Mend(); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
    }

    // A page that was on its way to the trash, or back, when it was cut off: its
    // second file follows, as on the console. Only the last ones are looked at.
    private void Mend()
    {
        foreach (var n in Entries(Trash, LoadIni(Trash)).Values.TakeLast(4))
        {
            if (n.From.Length == 0 || n.From.StartsWith('/') || Second(n.File, n.Kind) is not { } to || Second(n.From, n.Kind) is not { } from) continue;
            int slash = from.IndexOf('/');
            if (slash < 1 || !IsPlace(from[..slash]) || !ValidName(from[(slash + 1)..]) || !Taken(n.File) || Taken(n.From) || !Taken(from) || Taken(to)) continue;
            if (!Entries(from[..slash], LoadIni(from[..slash])).ContainsKey(from[(slash + 1)..])) Move(Full(from), Full(to));
        }
    }

    internal static void Replace(string path, byte[] data, DateTime? written = null)
    {
        if (data.Length == 0) throw new DrawerError("빈 파일은 저장하지 않습니다.", "An empty file is not saved.");
        Replace(path, output => output.Write(data), fresh => File.ReadAllBytes(fresh).AsSpan().SequenceEqual(data), written);
    }

    internal static void Replace(string path, Action<Stream> write, Func<string, bool> check, DateTime? written)
    {
        lock (writing) ReplaceNow(path, write, check, written);
    }
    private static void ReplaceNow(string path, Action<Stream> write, Func<string, bool> check, DateTime? written)
    {
        Recover(path);
        bool there = File.Exists(path);
        if (there && (File.GetAttributes(path) & FileAttributes.ReadOnly) != 0)
            throw new DrawerError("읽기 전용 파일이라 고칠 수 없습니다.", "The file is read-only.");
        string fresh = path + ".dsnew", old = path + ".dsold";
        try
        {
            Step?.Invoke("create");
            using (var output = new FileStream(fresh, FileMode.Create, FileAccess.Write, FileShare.None))
            {
                write(output);
                if (Step != null) try { Step("write"); } catch { output.SetLength(output.Length / 2); throw; }
                output.Flush(true);
            }
            if (!check(fresh)) throw new DrawerError("저장한 내용이 맞지 않습니다. 카드를 확인해 주세요.", "The saved file does not match. Check the card.");
            if (written is { } time) File.SetLastWriteTime(fresh, time);
        }
        catch { TryDelete(fresh); throw; }
        if (there)
            try { Move(path, old); }
            catch { TryDelete(fresh); throw; }
        try { Move(fresh, path); }
        catch { if (there) Move(old, path); TryDelete(fresh); throw; }
        TryDelete(old);
    }

    internal static void TryDelete(string path)
    {
        try { Delete(path); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
    }

    // ---- Moves -------------------------------------------------------------

    // A name that is free in the folder, "~2" and up behind the stem. Long
    // names lose their end, never their ending.
    private string FreeName(string folder, string name, NoteKind kind)
    {
        int dot = name.LastIndexOf('.');
        string stem = dot < 0 ? name : name[..dot], end = dot < 0 ? "" : name[dot..];
        for (int i = 1; i <= 999; i++)
        {
            string tail = i > 1 ? "~" + i : "";
            // With room for the longer ending of a second file.
            int most = NotePath - 2 - Bytes(folder) - tail.Length - Math.Max(Bytes(end), Second("a/a" + end, kind) is { } also ? Bytes(also) - 3 : 0);
            if (most < 1) break;
            string bare = folder + "/" + Cut(Encoding.UTF8.GetBytes(stem), most + 1) + tail, file = bare + end;
            if (!ValidName(file[(folder.Length + 1)..])) break;
            // No two things share a name, whatever their kind.
            if (!Taken(file) && (Second(file, kind) is not { } second || !Taken(second)) && !Ends.Any(e => Taken(bare + e))) return file;
        }
        throw new DrawerError("비어 있는 이름을 찾지 못했습니다.", "No free name was found.");
    }

    private static readonly string[] Ends = [".txt", ".png", ".gif", ".wav", ".jpg"];

    // The file and its second one. Both or none. Out of the trash the second
    // goes first: after a cut the file with the entry is always the one in the
    // trash, and the console finds the other one there or in the month.
    private void Move(string from, string to, NoteKind kind, bool back = false)
    {
        string? a = Second(from, kind), b = Second(to, kind);
        bool two = a != null && b != null && Taken(a);
        var (x, y, u, v) = two && back ? (a!, b!, from, to) : (from, to, a!, b!);
        Move(Full(x), Full(y));
        if (!two) return;
        try { Move(Full(u), Full(v)); }
        catch { Move(Full(y), Full(x)); throw; }
    }
    private void Unsave(string month, string file)
    {
        try { SaveIni(month, file, null); } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
    }

    /// <summary>Into the console's trash. Nothing is erased: the console itself keeps the newest 30.</summary>
    /// <returns>The new name below the drawer.</returns>
    public string Throw(string file, uint now)
    {
        Present();
        Full(file);
        bool list = !file.Contains('/');        // one of the two of the desk
        var n = list ? new Note { File = file } : Info(file);
        if (n.Trashed) return file;
        bool other = list || Apart(n.Folder);
        if (other) n.Kind = NoteKind.Other;
        if (!Taken(file)) throw new DrawerError("파일이 없어졌습니다.", "The file is gone.");
        MakeFolder(Trash);
        string to = FreeName(Trash, n.Name, n.Kind);
        n.From = other ? "/Drawer/" + file : file;
        if (Bytes(n.From) >= 256) throw new DrawerError("이름이 너무 깁니다.", "The name is too long.");
        n.Gone = now;
        n.File = to;
        // The entry first: after a cut in between the file and all that is
        // known about it are still in their place.
        SaveIni(Trash, to, n);
        try { Move(file, to, n.Kind); }
        catch { Unsave(Trash, to); throw; }
        // The file is safe already; its old line does no harm if it stays.
        if (!other) Unsave(file[..file.IndexOf('/')], file);
        return to;
    }

    /// <summary>Back to where it came from.</summary>
    public string Restore(string file)
    {
        Present();
        Full(file);
        var n = Info(file);
        if (!n.Trashed) return file;
        string to;
        if (n.From.StartsWith('/'))
        {
            // Another file of the card. Never over a new one, and only below the drawer.
            string below = n.From.StartsWith("/Drawer/", StringComparison.OrdinalIgnoreCase) ? n.From[8..] : "";
            var parts = below.Split('/');
            bool list = Array.Exists(Loose, l => Is(l, below));
            if (!list && (parts.Length != 2 || !IsPlace(parts[0]) || !ValidName(parts[1]) || Is(parts[0], Trash)))
                throw new DrawerError("서랍 밖에 있던 파일입니다. 본체에서 되살려 주세요.", "It came from outside the drawer. Put it back on the console.");
            to = below;
            MakeFolder(list ? "" : parts[0]);
            if (Taken(to)) throw new DrawerError("그 자리에 같은 이름의 파일이 있습니다.", "There is a file with that name in its place.");
            Move(Full(file), Full(to));
            Unsave(Trash, file);
            return to;
        }
        int slash = n.From.IndexOf('/');
        string month = slash > 0 ? n.From[..slash] : "", name = slash > 0 ? n.From[(slash + 1)..] : n.Name;
        if (!IsMonth(month)) month = Undated;
        if (!ValidName(name)) name = n.Name;
        MakeFolder(month);
        to = FreeName(month, name, n.Kind);
        n.File = to;
        n.From = "";
        n.Gone = 0;
        SaveIni(month, to, n);
        try { Move(file, to, n.Kind, true); }
        catch { Unsave(month, to); throw; }
        Unsave(Trash, file);
        return to;
    }

    /// <summary>A new name for a note, or a new title for a tape.</summary>
    public string Rename(string file, string typed)
    {
        Present();
        Full(file);
        var n = Info(file);
        if (n.Trashed) throw new DrawerError("휴지통에서 꺼낸 다음 바꿔 주세요.", "Put it back first.");
        string end = Path.GetExtension(file);
        typed = typed.Trim().Normalize(NormalizationForm.FormC);
        if (typed.EndsWith(end, StringComparison.OrdinalIgnoreCase)) typed = typed[..^end.Length];
        string to = n.Folder + "/" + typed + end;
        if (typed.Length == 0 || typed[0] == '.' || !ValidName(typed + end) || !ValidName(typed) || Pending(typed + end))
            throw new DrawerError("이름에 쓸 수 없는 글자가 있습니다.", "That name can't be used.");
        int most = n.Kind switch { NoteKind.Tape => 132, NoteKind.Stamp => n.Folder.Length + StampName, _ => NotePath - 1 };
        if (Bytes(to) > most) throw new DrawerError("이름이 너무 깁니다.", "The name is too long.");
        if (to == file) return file;
        // No two things share a name, whatever their kind.
        string? second = Second(file, n.Kind), next = Second(to, n.Kind);
        if (second != null && Taken(second) && Bytes(next!) > most) throw new DrawerError("이름이 너무 깁니다.", "The name is too long.");
        string[] ends = Apart(n.Folder) ? [end] : n.Kind == NoteKind.Memo ? [end, .. Ends, Photo] : [end, .. Ends];
        foreach (string e in ends)
        {
            string other = n.Folder + "/" + typed + e;
            if (!Is(other, file) && !(second != null && Is(other, second)) && Taken(other))
                throw new DrawerError("같은 이름이 이미 있습니다.", "That name is taken.");
        }
        // Nor does another picture become the photo of a memo.
        if (!Apart(n.Folder) && !Is(Stem(typed + end, o => Taken(n.Folder + "/" + o)), typed)) throw new DrawerError("같은 이름이 이미 있습니다.", "That name is taken.");
        if (n.Kind == NoteKind.Tape) return RenameTape(file, to, typed);
        bool listed = !Apart(n.Folder) && (Describe(Fresh(file), LoadIni(n.Folder)) || n.Date != 0);
        n.File = to;
        if (!listed || Is(file, to))
        {
            Move(file, to, n.Kind);
            if (listed) SaveIni(n.Folder, file, n);
            return to;
        }
        // The new entry, with the date that was in the old name, then the file
        // and then the old entry goes.
        SaveIni(n.Folder, to, n);
        try { Move(file, to, n.Kind); }
        catch { Unsave(n.Folder, to); throw; }
        Unsave(n.Folder, file);
        return to;
    }

    // The title is in the file, the file is named after it.
    private string RenameTape(string file, string to, string title)
    {
        string path = Full(file), next = Full(to);
        byte[] raw = ReadSmall(path, TapeLimit), changed = TapeList.WithTitle(raw, title);
        if (Is(file, to)) { Replace(path, changed, File.GetLastWriteTime(path)); if (file != to) File.Move(path, next); return to; }
        if ((File.GetAttributes(path) & FileAttributes.ReadOnly) != 0)
            throw new DrawerError("읽기 전용 파일이라 고칠 수 없습니다.", "The file is read-only.");
        Replace(next, changed);
        File.Delete(path);
        return to;
    }

    // ---- Text --------------------------------------------------------------

    internal static byte[] ReadSmall(string path, int limit)
    {
        using var input = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
        if (input.Length > limit) throw new DrawerError("파일이 너무 큽니다.", "The file is too large.");
        var data = new byte[input.Length];
        input.ReadExactly(data);
        return data;
    }

    /// <summary>Save words in the form the file had. The old bytes must still be there.</summary>
    /// <returns>The new bytes.</returns>
    public byte[] Write(string file, byte[] before, string text)
    {
        Present();
        string path = Full(file);
        if (!ReadSmall(path, 4 * TextLimit).AsSpan().SequenceEqual(before))
            throw new DrawerError("그사이에 파일이 바뀌었습니다. 다시 열어 주세요.", "The file has changed meanwhile. Open it again.");
        if (NoteText.Read(before) is not { Safe: true } form)
            throw new DrawerError("이 파일은 여기서 고칠 수 없습니다.", "This file can't be edited here.");
        text = text.Replace("\r\n", "\n").Replace('\r', '\n').Replace("\0", "");
        if (text.Length == 0) throw new DrawerError("빈 글은 저장하지 않습니다.", "Empty text is not saved.");
        if (Bytes(text) > TextLimit) throw new DrawerError("본체에서 열 수 있는 길이를 넘었습니다.", "It is longer than the console can open.");
        var after = form.With(text);
        if (!after.AsSpan().SequenceEqual(before)) Replace(path, after);
        return after;
    }

    // ---- Lists for restoring -----------------------------------------------

    // Sections of a backup's list for the named files, as they are written there.
    internal bool Merge(string month, byte[] backup, Func<string, bool> wanted, Func<string, bool> over)
    {
        byte[] now = LoadIni(month) ?? [];
        var known = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var l = new Lines(now);
        while (l.Next()) if (l.Section) known.Add(Encoding.UTF8.GetString(l.Key));
        var pieces = new List<(string Name, int From, int To)>();
        l = new Lines(backup);
        while (l.Next())
        {
            if (!l.Section) continue;
            if (pieces.Count > 0) pieces[^1] = pieces[^1] with { To = l.Start };
            pieces.Add((Encoding.UTF8.GetString(l.Key), l.Start, backup.Length));
        }
        var chosen = new Dictionary<string, (int From, int To)>(StringComparer.OrdinalIgnoreCase);
        foreach (var piece in pieces)
        {
            if (!ValidName(piece.Name) || !wanted(piece.Name) || (known.Contains(piece.Name) && !over(piece.Name))) continue;
            // The last one of a name, at its place.
            chosen.Remove(piece.Name);
            chosen.Add(piece.Name, (piece.From, piece.To));
            known.Add(piece.Name);
        }
        if (chosen.Count == 0) return false;
        // One pass over the list, however many there are.
        var output = new List<byte>(now.Length + backup.Length);
        int from = 0;
        bool cut = false;
        l = new Lines(now);
        while (l.Next())
        {
            if (!l.Section) continue;
            if (cut) from = l.Start;
            bool hit = chosen.ContainsKey(Encoding.UTF8.GetString(l.Key));
            if (hit && !cut) output.AddRange(now.AsSpan(from..l.Start));
            cut = hit;
        }
        if (!cut) output.AddRange(now.AsSpan(from..));
        while (output.Count > 0 && output[^1] is (byte)'\n' or (byte)'\r') output.RemoveAt(output.Count - 1);
        if (output.Count > 0) output.Add((byte)'\n');
        foreach (var piece in chosen.Values.OrderBy(p => p.From))
        {
            var section = backup.AsSpan(piece.From..piece.To).TrimEnd("\r\n \t"u8);
            if (section.StartsWith("\ufeff"u8)) section = section[3..];
            if (output.Count > 0) output.Add((byte)'\n');
            output.AddRange(section);
            output.Add((byte)'\n');
        }
        WriteIni(month, [.. output]);
        return true;
    }

    internal byte[]? Ini(string month) => LoadIni(month);
}

// The words of a file and how they were written there. Safe: writing them
// again gives the same bytes.
internal sealed record NoteText(string Text, NoteText.Forms Form, bool Crlf, bool Safe)
{
    internal enum Forms { Utf8, Mark, Little, Big, Korean }
    private static readonly UTF8Encoding Strict = new(false, true);
    private static readonly Encoding Korean = MakeKorean();
    private static Encoding MakeKorean()
    {
        Encoding.RegisterProvider(CodePagesEncodingProvider.Instance);
        return Encoding.GetEncoding(949, EncoderFallback.ExceptionFallback, DecoderFallback.ExceptionFallback);
    }

    // Null: not text.
    public static NoteText? Read(byte[] raw)
    {
        var form = raw.AsSpan().StartsWith("\ufeff"u8) ? Forms.Mark :
            raw.Length >= 2 && raw[0] == 0xff && raw[1] == 0xfe ? Forms.Little :
            raw.Length >= 2 && raw[0] == 0xfe && raw[1] == 0xff ? Forms.Big : Forms.Utf8;
        string text;
        try
        {
            if (form == Forms.Utf8)
                try { text = Strict.GetString(raw); }
                catch (DecoderFallbackException) { form = Forms.Korean; text = Korean.GetString(raw); }
            else if (form == Forms.Mark) text = Strict.GetString(raw, 3, raw.Length - 3);
            else text = new UnicodeEncoding(form == Forms.Big, false, true).GetString(raw, 2, raw.Length - 2);
        }
        catch (Exception e) when (e is DecoderFallbackException or ArgumentException) { return null; }
        if (text.Contains('\0')) return null;
        string plain = text.Replace("\r\n", "\n").Replace('\r', '\n');
        var made = new NoteText(plain, form, text.Contains("\r\n"), false);
        bool same = false;
        try { same = made.With(plain).AsSpan().SequenceEqual(raw); } catch (EncoderFallbackException) { }
        return made with { Safe = same };
    }

    public byte[] With(string text)
    {
        if (Crlf) text = text.Replace("\n", "\r\n");
        switch (Form)
        {
            case Forms.Utf8: return new UTF8Encoding(false).GetBytes(text);
            case Forms.Korean:
                // A letter the old encoding does not have: UTF-8 with its mark.
                try { return Korean.GetBytes(text); }
                catch (EncoderFallbackException) { return [.. "\ufeff"u8, .. new UTF8Encoding(false).GetBytes(text)]; }
            case Forms.Mark: return [.. "\ufeff"u8, .. new UTF8Encoding(false).GetBytes(text)];
            default:
                var wide = new UnicodeEncoding(Form == Forms.Big, true);
                return [.. wide.GetPreamble(), .. wide.GetBytes(text)];
        }
    }
}
