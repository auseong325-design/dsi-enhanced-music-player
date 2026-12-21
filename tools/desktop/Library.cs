using System.Text;
using DsiMusic.Wifi;

namespace DsiMusic.Desktop;

// The local music library: search, folder import, M3U8 playlists and sending a
// selection to the DSi. Only lists change here. Music files are never moved,
// renamed, deleted or uploaded without an explicit Send.
internal sealed partial class StudioForm
{
    internal const int MusicLimit = 5000, FolderScanLimit = 200_000;
    // A playlist the user opens, and the saved library: 5000 songs with long
    // Korean paths and titles need more than a hand-written list.
    internal const long PlaylistLimit = 4 << 20, LibraryLimit = 32 << 20;
    private string musicFilter = "";
    private string[]? visibleMusic;
    internal readonly record struct TrackTags(string Title, string Artist, string Album);
    // Tags for search, sorting and the library columns. Filled by a worker in
    // batches, read and written on the UI thread only.
    private readonly Dictionary<string, TrackTags> tags = new(StringComparer.OrdinalIgnoreCase);
    // File sizes for the list, read by the folder scan and the tag worker so a
    // large list doesn't stat every file on the UI thread. -1: can't be read now.
    private readonly Dictionary<string, long> sizes = new(StringComparer.OrdinalIgnoreCase);
    private CancellationTokenSource? indexing;
    // A batch goes to the window after TagBatch songs or TagBatchMilliseconds,
    // one at a time and at least TagPauseMilliseconds after the previous one
    // was shown, so the window keeps time for input and painting on a busy PC.
    internal const int TagBatch = 100, TagBatchMilliseconds = 300, TagPauseMilliseconds = 100;
    private string? LibraryPath => settingsPath == null ? null :
        Path.Combine(Path.GetDirectoryName(settingsPath)!, "library.m3u8");

    /// <summary>The active search text of the music list; empty shows every song.</summary>
    public string MusicFilter => musicFilter;

    /// <summary>0 = library order, 1 = title, 2 = artist, 3 = album. Saved.</summary>
    public int MusicSort => prefs.Sort;
    /// <summary>Reverse the chosen order. Saved.</summary>
    public bool MusicDescending => prefs.Descending;
    /// <summary>True while tags are still being read on the worker.</summary>
    public bool TagsPending => indexing != null;

    /// <summary>Choose the sort column. The same column again flips the direction; 0 restores library order.</summary>
    public void SortMusic(int key)
    {
        if (key is < 0 or > 3) throw new ArgumentOutOfRangeException(nameof(key));
        if (key == prefs.Sort && key != 0) prefs.Descending = !prefs.Descending;
        else { prefs.Sort = key; prefs.Descending = false; }
        Remember();
        visibleMusic = null;
        ShowFiles();
    }

    /// <summary>Title, artist and album of a song. Before its tags are read: the file name and blanks.</summary>
    public (string Title, string Artist, string Album) TrackInfo(string path)
    {
        if (tags.TryGetValue(path, out var t))
            return (t.Title.Length > 0 ? t.Title : Path.GetFileNameWithoutExtension(path), t.Artist, t.Album);
        return (Path.GetFileNameWithoutExtension(path), "", "");
    }

    /// <summary>Songs shown on the music page: filtered, then sorted.</summary>
    internal IReadOnlyList<string> VisibleMusic => visibleMusic ??= Arrange(Filter(music, musicFilter));

    // Next and previous follow the visible order while the current song is in it.
    private IReadOnlyList<string> PlayOrder =>
        (musicFilter.Length > 0 || prefs.Sort != 0) && currentSong != null &&
        VisibleMusic.Contains(currentSong, StringComparer.OrdinalIgnoreCase) ? VisibleMusic : music;

    private string[] Filter(IEnumerable<string> songs, string query)
    {
        var terms = query.Split(' ', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries);
        if (terms.Length == 0) return songs.ToArray();
        return songs.Where(song =>
        {
            var (title, artist, album) = TrackInfo(song);
            string text = Path.GetFileName(song) + "\n" + Path.GetFileName(Path.GetDirectoryName(song)) + "\n" +
                          title + "\n" + artist + "\n" + album;
            return terms.All(t => text.Contains(t, StringComparison.CurrentCultureIgnoreCase));
        }).ToArray();
    }

    // Stable: equal keys keep the library order (OrderBy is stable). Empty values go last.
    private string[] Arrange(string[] songs)
    {
        if (prefs.Sort == 0) { if (prefs.Descending) Array.Reverse(songs); return songs; }
        var compare = StringComparer.Create(System.Globalization.CultureInfo.CurrentCulture, true);
        string Key(string song)
        {
            var (title, artist, album) = TrackInfo(song);
            return prefs.Sort switch { 1 => title, 2 => artist, _ => album };
        }
        var keyed = songs.Select(s => (Song: s, Key: Key(s))).ToArray();
        var ordered = prefs.Descending ?
            keyed.OrderBy(x => x.Key.Length == 0).ThenByDescending(x => x.Key, compare) :
            keyed.OrderBy(x => x.Key.Length == 0).ThenBy(x => x.Key, compare);
        return ordered.Select(x => x.Song).ToArray();
    }

    /// <summary>Apply a search to the music page. Also used by the search dialog while typing.</summary>
    internal void SetMusicFilter(string query)
    {
        query = (query ?? "").Trim();
        if (query.Length > 200) query = query[..200];
        if (query == musicFilter) return;
        musicFilter = query;
        visibleMusic = null;
        if (page != Sheet.Music && !mini) Go(Sheet.Music);
        else ShowFiles();
    }

    /// <summary>Show all songs again.</summary>
    public void ClearSearch() => SetMusicFilter("");

    /// <summary>Open the search box. Typing filters at once; Esc restores the previous search.</summary>
    public void SearchMusic()
    {
        if (mini) Mini();
        if (page != Sheet.Music) Go(Sheet.Music);
        string before = musicFilter;
        using var dialog = new SearchBox(T("음악 검색", "Search music"),
            T("제목, 아티스트, 앨범, 파일 또는 폴더 이름", "Title, artist, album, file or folder"),
            T("검색", "Search"), T("취소", "Cancel"), before, fonts.Get(ScalePixel(12)));
        dialog.Changed += SetMusicFilter;
        if (dialog.ShowDialog(this) != DialogResult.OK) SetMusicFilter(before);
        if (musicFilter.Length > 0)
            Notify(T($"검색 '{musicFilter}'  ·  {VisibleMusic.Count} / {music.Count}곡",
                     $"Search '{musicFilter}'  ·  {VisibleMusic.Count} of {music.Count}"), 4000);
    }

    // Read the tags on a worker. Each batch repaints the rows; the order and a
    // search are refreshed once at the end, so the list doesn't jump meanwhile.
    // Only one batch waits for the window at a time: on a busy PC queued batches
    // and their repaints would otherwise keep the window from input for seconds.
    private void IndexTags()
    {
        var pending = music.Where(p => !tags.ContainsKey(p)).ToArray();
        if (pending.Length == 0) return;
        indexing?.Cancel();
        var cancel = indexing = new CancellationTokenSource();
        Task.Run(() =>
        {
            var batch = new List<(string, TrackTags, long)>();
            // When the window finished the previous batch, and whether one is still waiting.
            long finished = System.Diagnostics.Stopwatch.GetTimestamp();
            int waiting = 0;
            bool Post(bool last)
            {
                var ready = batch.ToArray();
                batch.Clear();
                Volatile.Write(ref waiting, 1);
                bool posted = OnUi(() =>
                {
                    try
                    {
                        foreach (var (path, found, size) in ready) { tags[path] = found; sizes[path] = size; }
                        FillSizes();
                        if (cancel.IsCancellationRequested) return;
                        if (last)
                        {
                            if (indexing == cancel) indexing = null;
                            if (musicFilter.Length > 0 || prefs.Sort != 0) { visibleMusic = null; if (!Rearrange()) ShowFiles(); }
                            // The footer stops saying that tags are being read.
                            Invalidate();
                        }
                        // The rows show the new tags; the rest of the window is unchanged.
                        fileList.Invalidate();
                    }
                    finally
                    {
                        Volatile.Write(ref finished, System.Diagnostics.Stopwatch.GetTimestamp());
                        Volatile.Write(ref waiting, 0);
                    }
                });
                // No window yet (the saved library is read before it opens) or
                // none any more: keep the songs for the next try.
                if (!posted)
                {
                    batch.InsertRange(0, ready);
                    Volatile.Write(ref waiting, 0);
                }
                return posted;
            }
            foreach (var path in pending)
            {
                if (cancel.IsCancellationRequested) break;
                string title = "", artist = "", album = "";
                long size = -1;
                // One odd file or path must not end the index: it would stay "pending" for good.
                try
                {
                    FileTags.Read(path, ref title, ref artist, ref album);
                    size = new FileInfo(path).Length;
                }
                catch (Exception e) when (e is not OutOfMemoryException) { }
                batch.Add((path, new TrackTags(title.Trim().Trim((char)0), artist.Trim().Trim((char)0), album.Trim().Trim((char)0)), size));
                if (Volatile.Read(ref waiting) != 0) continue;
                double idle = System.Diagnostics.Stopwatch.GetElapsedTime(Volatile.Read(ref finished)).TotalMilliseconds;
                if (idle >= TagBatchMilliseconds || (batch.Count >= TagBatch && idle >= TagPauseMilliseconds)) Post(false);
            }
            // A short library can be read before the window opens: wait a
            // little for it instead of leaving the index pending.
            if (!cancel.IsCancellationRequested)
            {
                for (int tries = 0; !Post(true) && tries < 200 && !cancel.IsCancellationRequested && !closing && !IsDisposed; tries++)
                    Thread.Sleep(50);
            }
            else if (batch.Count > 0) Post(false);
        }, cancel.Token);
    }

    // The same songs in a new order (tags have arrived) with few list changes.
    // A list box inserts every row natively, which takes 15 µs per row and far
    // longer on a busy PC; a full refill of 5000 rows then blocks the window.
    // Rows that keep their relative order stay, the others are moved. False:
    // not the same songs, or most rows move, so refill the list instead.
    private bool Rearrange()
    {
        if (page != Sheet.Music || !FilesShown || shown != (Sheet.Music, "")) return false;
        var order = VisibleMusic;
        var items = fileList.Items;
        int n = items.Count;
        if (order.Count != n) return false;
        var at = new Dictionary<string, int>(n, StringComparer.OrdinalIgnoreCase);
        for (int i = 0; i < n; i++)
            if (!at.TryAdd(order[i], i)) return false;
        var target = new int[n];
        for (int i = 0; i < n; i++)
            if (items[i] is not Row row || !at.TryGetValue(row.Path, out target[i])) return false;
        // The longest run of rows already in the new relative order stays.
        var tails = new int[n];
        var previous = new int[n];
        int length = 0;
        for (int i = 0; i < n; i++)
        {
            int low = 0, high = length;
            while (low < high)
            {
                int mid = (low + high) / 2;
                if (target[tails[mid]] < target[i]) low = mid + 1; else high = mid;
            }
            previous[i] = low > 0 ? tails[low - 1] : -1;
            tails[low] = i;
            if (low == length) length++;
        }
        if (length == n) return true;
        if (n - length > n / 2) return false;
        var stay = new bool[n];
        for (int i = length > 0 ? tails[length - 1] : -1; i >= 0; i = previous[i]) stay[i] = true;
        int top = fileList.TopIndex;
        fileList.BeginUpdate();
        try
        {
            var moving = new List<(int Target, object Row, bool Selected)>(n - length);
            for (int i = n - 1; i >= 0; i--)
                if (!stay[i])
                {
                    moving.Add((target[i], items[i], fileList.GetSelected(i)));
                    items.RemoveAt(i);
                }
            // In rising order every earlier row is in place, so each lands at its index.
            moving.Sort((a, b) => a.Target.CompareTo(b.Target));
            foreach (var (index, row, selected) in moving)
            {
                items.Insert(index, row);
                if (selected) fileList.SetSelected(index, true);
            }
            if (top > 0 && top < n) fileList.TopIndex = top;
        }
        finally { fileList.EndUpdate(); }
        return true;
    }

    /// <summary>Choose a folder and add every MP3 and FLAC below it.</summary>
    public async void ImportFolder()
    {
        using var dialog = new FolderBrowserDialog
        {
            UseDescriptionForTitle = true,
            Description = T("가져올 음악 폴더 (하위 폴더 포함)", "Music folder to add (with subfolders)"),
            InitialDirectory = Directory.Exists(prefs.LastFolder) ? prefs.LastFolder :
                Environment.GetFolderPath(Environment.SpecialFolder.MyMusic)
        };
        if (dialog.ShowDialog(this) != DialogResult.OK) return;
        prefs.LastFolder = dialog.SelectedPath;
        Remember();
        await ImportFolder(dialog.SelectedPath);
    }

    internal Task ImportFolder(string folder) => ImportScanned([folder], Sheet.Music);

    // Folders (and files beside them) are listed on a worker; the list changes
    // on the UI thread only, without touching the files again.
    private int scanning;
    internal Task ImportScanned(string[] items, Sheet? wanted)
    {
        Notify(T("폴더를 읽는 중…", "Reading folder…"), 30000);
        scanning++;
        UseWaitCursor = true;
        var done = new TaskCompletionSource();
        Task.Run(() =>
        {
            var found = new List<string>();
            string? error = null;
            var scanned = new Dictionary<string, long>(StringComparer.OrdinalIgnoreCase);
            try
            {
                foreach (var item in items)
                    if (Directory.Exists(item)) found.AddRange(AudioBelow(item, scanned));
                    else if (File.Exists(item)) found.Add(Path.GetFullPath(item));
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException or System.Security.SecurityException)
            { error = e.Message; }
            if (!OnUi(() =>
            {
                try
                {
                    if (--scanning == 0) UseWaitCursor = false;
                    foreach (var (path, size) in scanned) sizes[path] = size;
                    if (error != null) Notify(error, 9000);
                    else if (found.Count == 0) Notify(T("이 폴더에 MP3·FLAC 파일이 없습니다.", "No MP3 or FLAC files in this folder."));
                    else Try(() => AddFiles(found.ToArray(), wanted));
                }
                finally { done.TrySetResult(); }
            })) done.TrySetResult();
        });
        return done.Task;
    }

    // Post to the window thread; false once the window is gone.
    private bool OnUi(Action action)
    {
        if (closing || IsDisposed || !IsHandleCreated) return false;
        try { BeginInvoke(() => { if (!closing && !IsDisposed) action(); }); return true; }
        catch (InvalidOperationException) { return false; }
    }

    // Natural order within each folder; skips hidden, system and linked folders.
    internal static string[] AudioBelow(string folder, IDictionary<string, long>? sizes = null)
    {
        var options = new EnumerationOptions
        {
            RecurseSubdirectories = true,
            IgnoreInaccessible = true,
            AttributesToSkip = FileAttributes.Hidden | FileAttributes.System | FileAttributes.ReparsePoint,
            MaxRecursionDepth = 32
        };
        var songs = new List<string>();
        int seen = 0;
        // FileInfo from the enumeration already carries the size; no second stat.
        foreach (var file in new DirectoryInfo(Path.GetFullPath(folder)).EnumerateFiles("*", options))
        {
            if (++seen > FolderScanLimit || songs.Count >= MusicLimit) break;
            if (!TransferPaths.Audio(file.FullName)) continue;
            songs.Add(file.FullName);
            if (sizes != null) sizes[file.FullName] = file.Length;
        }
        return songs.Order(NaturalPaths.Instance).ToArray();
    }

    /// <summary>Save the visible songs (or the selection, if more than one) as an M3U8 playlist.</summary>
    public void SavePlaylist()
    {
        var songs = SelectedMusic(2);
        if (songs.Length == 0) { Notify(T("저장할 곡이 없습니다.", "No songs to save.")); return; }
        using var dialog = new SaveFileDialog
        {
            Filter = T("UTF-8 재생목록|*.m3u8|재생목록|*.m3u", "UTF-8 playlist|*.m3u8|Playlist|*.m3u"),
            DefaultExt = "m3u8",
            AddExtension = true,
            OverwritePrompt = true,
            FileName = (musicFilter.Length > 0 ? SafeName(musicFilter) : "DSi Music") + ".m3u8",
            InitialDirectory = Directory.Exists(prefs.LastFolder) ? prefs.LastFolder : ""
        };
        if (dialog.ShowDialog(this) != DialogResult.OK) return;
        WritePlaylist(dialog.FileName, songs);
        Notify(T($"재생목록 저장  ·  {songs.Length}곡  ·  ", $"Playlist saved  ·  {songs.Length} songs  ·  ") +
               Path.GetFileName(dialog.FileName));
    }

    /// <summary>Add the songs of an M3U8 or M3U playlist to the library and select them.</summary>
    public void LoadPlaylist()
    {
        using var dialog = new OpenFileDialog
        {
            Filter = T("재생목록|*.m3u8;*.m3u", "Playlists|*.m3u8;*.m3u"),
            CheckFileExists = true,
            InitialDirectory = Directory.Exists(prefs.LastFolder) ? prefs.LastFolder : ""
        };
        if (dialog.ShowDialog(this) != DialogResult.OK) return;
        _ = OpenPlaylist(dialog.FileName);
    }

    // The playlist is read on a worker: every entry is checked on its drive.
    internal async Task OpenPlaylist(string file)
    {
        string[] songs;
        int missing;
        scanning++;
        UseWaitCursor = true;
        try { (songs, missing) = await Task.Run(() => ReadPlaylist(file)); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            if (!closing && !IsDisposed) Notify(e.Message, 9000);
            return;
        }
        finally { if (--scanning == 0 && !IsDisposed) UseWaitCursor = false; }
        if (closing || IsDisposed) return;
        if (songs.Length == 0)
        {
            Notify(T($"재생목록에서 열 수 있는 곡이 없습니다. 없는 파일 {missing}개", $"No playable songs in the playlist. {missing} missing"), 9000);
            return;
        }
        Try(() =>
        {
            AddFiles(songs, Sheet.Music);
            // Select the playlist itself, also when the songs were already in the library.
            if (musicFilter.Length > 0) SetMusicFilter("");
            var wanted = songs.ToHashSet(StringComparer.OrdinalIgnoreCase);
            fileList.BeginUpdate();
            try
            {
                fileList.ClearSelected();
                for (int i = 0; i < fileList.Items.Count; i++)
                    if (fileList.Items[i] is Row row && wanted.Contains(row.Path)) fileList.SetSelected(i, true);
            }
            finally { fileList.EndUpdate(); }
            Notify(T($"재생목록 {songs.Length}곡", $"Playlist  ·  {songs.Length} songs") +
                   (missing > 0 ? T($"  ·  없는 파일 {missing}개", $"  ·  {missing} missing") : ""), 6000);
        });
    }

    // `existing` keeps only songs whose file is there now. The saved library
    // is read without it: no file access per song, and songs on a drive that
    // isn't connected at the moment stay in the library.
    internal static (string[] Songs, int Missing) ReadPlaylist(string file, long limit = PlaylistLimit, bool existing = true)
    {
        var info = new FileInfo(file);
        if (!info.Exists || info.Length > limit) throw new IOException("재생목록 파일을 확인해 주세요.");
        byte[] raw = File.ReadAllBytes(file);
        string text;
        try { text = new UTF8Encoding(false, true).GetString(raw); }
        catch (DecoderFallbackException)
        {
            // An old .m3u from Windows: the ANSI code page (CP949 in Korean Windows).
            Encoding.RegisterProvider(CodePagesEncodingProvider.Instance);
            text = Encoding.GetEncoding(System.Globalization.CultureInfo.CurrentCulture.TextInfo.ANSICodePage).GetString(raw);
        }
        string folder = Path.GetDirectoryName(Path.GetFullPath(file))!;
        var songs = new List<string>();
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        int missing = 0;
        foreach (var raw0 in text.Split('\n'))
        {
            string line = raw0.Trim().TrimStart('\uFEFF');
            if (line.Length == 0 || line[0] == '#') continue;
            string? path = null;
            try
            {
                if (Uri.TryCreate(line, UriKind.Absolute, out var uri) && uri.IsFile) path = uri.LocalPath;
                else if (!line.Contains("://")) path = Path.GetFullPath(Path.Combine(folder, line.Replace('/', Path.DirectorySeparatorChar)));
            }
            catch (Exception e) when (e is ArgumentException or NotSupportedException or PathTooLongException) { }
            if (path == null || !TransferPaths.Audio(path) || (existing && !File.Exists(path))) { missing++; continue; }
            if (seen.Add(path)) songs.Add(path);
            if (songs.Count >= MusicLimit) break;
        }
        return (songs.ToArray(), missing);
    }

    // #EXTM3U with relative paths when the song is on the playlist's drive.
    internal static void WritePlaylist(string file, IEnumerable<string> songs)
    {
        string full = Path.GetFullPath(file);
        string folder = Path.GetDirectoryName(full)!;
        var text = new StringBuilder("#EXTM3U\r\n");
        foreach (var song in songs)
        {
            string title = Path.GetFileNameWithoutExtension(song);
            bool sameRoot = string.Equals(Path.GetPathRoot(song), Path.GetPathRoot(full), StringComparison.OrdinalIgnoreCase);
            string entry = sameRoot ? Path.GetRelativePath(folder, song) : song;
            // "#1 Hits.mp3" beside the playlist would read back as a comment, and
            // a leading space would be trimmed.
            if (entry.Length > 0 && (entry[0] == '#' || char.IsWhiteSpace(entry[0]))) entry = @".\" + entry;
            text.Append("#EXTINF:-1,").Append(title.Replace('\r', ' ').Replace('\n', ' ')).Append("\r\n")
                .Append(entry).Append("\r\n");
        }
        WriteAtomic(full, new UTF8Encoding(false).GetBytes(text.ToString()));
    }

    private static void WriteAtomic(string path, byte[] bytes)
    {
        string pending = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            using (var output = new FileStream(pending, FileMode.CreateNew, FileAccess.Write))
            {
                output.Write(bytes);
                output.Flush(true);
            }
            File.Move(pending, path, true);
        }
        finally { try { File.Delete(pending); } catch (IOException) { } catch (UnauthorizedAccessException) { } }
    }

    private static string SafeName(string name)
    {
        var invalid = Path.GetInvalidFileNameChars();
        string clean = new(name.Select(c => invalid.Contains(c) ? '_' : c).ToArray());
        return clean.Length > 60 ? clean[..60] : clean;
    }

    // The selection on the music page; without one (or fewer than `minimum`), every visible song.
    private string[] SelectedMusic(int minimum = 1)
    {
        var chosen = page == Sheet.Music ? Selected().Select(r => r.Path).ToArray() : [];
        return chosen.Length >= minimum ? chosen : VisibleMusic.ToArray();
    }

    /// <summary>
    /// Send the selected songs (music page) or files (send page) to the DSi over Wi-Fi.
    /// Without a connection they wait on the Send page; nothing is uploaded until a Send.
    /// </summary>
    public void SendSelection()
    {
        string[] paths = page switch
        {
            Sheet.Send => Selected().Select(r => r.Path).ToArray(),
            Sheet.Convert => Selected().Select(r => r.Path).Where(p => converted.Contains(p)).ToArray(),
            _ => page == Sheet.Music ? Selected().Select(r => r.Path).ToArray() : []
        };
        if (paths.Length == 0) { Notify(T("보낼 곡을 먼저 선택하세요.", "Select songs to send first.")); return; }
        if (remote.Connected && Idle)
        {
            link.Send(paths, page == Sheet.Music ? "music" : destination, paths.Where(photoResults.Contains).ToArray());
            Notify(T($"DSi로 보내기  ·  {paths.Length}개", $"Sending to DSi  ·  {paths.Length}"));
            return;
        }
        if (page != Sheet.Send) QueueForSend(paths);
        Notify(remote.Connected ? T("전송이 끝나면 보내기를 누르세요.", "Press Send when the transfer ends.") :
            T($"보내기 목록에 {paths.Length}개  ·  Wi-Fi로 연결한 뒤 보내기를 누르세요.",
              $"{paths.Length} waiting under Send  ·  Connect over Wi-Fi, then press Send."), 7000);
    }

    // The library survives restarts as a plain playlist next to the settings.
    // It is saved soon after a change as well as on exit, so a crash or a
    // power cut doesn't lose a new library.
    internal const int LibrarySaveDelay = 2000;
    private System.Windows.Forms.Timer? librarySaver;
    private bool libraryDirty, libraryUnread;
    private void LoadLibrary()
    {
        string? file = LibraryPath;
        if (file == null) return;
        try
        {
            if (!File.Exists(file)) return;
            var (songs, _) = ReadPlaylist(file, LibraryLimit, existing: false);
            music.AddRange(songs.Take(MusicLimit));
            visibleMusic = null;
            IndexTags();
        }
        // Keep a file that can't be read now: the next save moves it aside.
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { libraryUnread = true; }
    }

    private void LibraryChanged()
    {
        visibleMusic = null;
        libraryDirty = true;
        libraryFailures = 0;
        IndexTags();
        if (LibraryPath == null || closing) return;
        if (librarySaver == null)
        {
            librarySaver = new System.Windows.Forms.Timer { Interval = LibrarySaveDelay };
            librarySaver.Tick += (_, _) => { librarySaver?.Stop(); if (!closing && !IsDisposed) SaveLibrary(); };
        }
        librarySaver.Stop();
        librarySaver.Start();
    }

    // The file is written on a worker, one write at a time: flushing it to the
    // disk can take seconds while other programs use the disk. A failed write
    // is tried again after the delay a few times, and always on exit, where
    // the window waits for a write that is still running.
    private const int LibraryAttempts = 3;
    private Task<(bool Saved, bool Unread)>? librarySaving;
    private int libraryFailures;
    private void SaveLibrary()
    {
        if (closing) { librarySaver?.Dispose(); librarySaver = null; }
        if (librarySaving is { } saving)
        {
            if (!saving.IsCompleted && !closing) { librarySaver?.Start(); return; }
            ((IAsyncResult)saving).AsyncWaitHandle.WaitOne();
            LibrarySaved(saving);
        }
        if (!libraryDirty || LibraryPath is not { } file) return;
        var songs = music.ToArray();
        bool unread = libraryUnread;
        libraryDirty = libraryUnread = false;
        if (closing) { LibraryWritten(WriteLibrary(file, songs, unread)); return; }
        var task = Task.Run(() => WriteLibrary(file, songs, unread));
        librarySaving = task;
        task.ContinueWith(_ => OnUi(() => LibrarySaved(task)), TaskScheduler.Default);
    }

    private static (bool Saved, bool Unread) WriteLibrary(string file, string[] songs, bool unread)
    {
        try
        {
            Directory.CreateDirectory(Path.GetDirectoryName(file)!);
            if (unread && File.Exists(file)) File.Move(file, file + ".unread", true);
            unread = false;
            WritePlaylist(file, songs);
            return (true, false);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return (false, unread); }
    }

    // Once per write, on the window thread.
    private void LibrarySaved(Task<(bool Saved, bool Unread)> task)
    {
        if (librarySaving != task) return;
        librarySaving = null;
        LibraryWritten(task.Result);
    }

    private void LibraryWritten((bool Saved, bool Unread) result)
    {
        if (result.Saved) { libraryFailures = 0; return; }
        libraryDirty = true;
        libraryUnread |= result.Unread;
        if (!closing && ++libraryFailures < LibraryAttempts) { librarySaver?.Stop(); librarySaver?.Start(); }
    }

    private sealed class NaturalPaths : IComparer<string>
    {
        public static readonly NaturalPaths Instance = new();
        [System.Runtime.InteropServices.DllImport("shlwapi.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
        private static extern int StrCmpLogicalW(string a, string b);
        public int Compare(string? a, string? b) => StrCmpLogicalW(a ?? "", b ?? "");
    }

    // A plain modal box. The PC skin draws the main window; this stays a Windows dialog.
    private sealed class SearchBox : Form
    {
        public event Action<string>? Changed;
        private readonly TextBox input;
        public SearchBox(string title, string hint, string ok, string cancel, string text, Font font)
        {
            Text = title;
            FormBorderStyle = FormBorderStyle.FixedDialog;
            StartPosition = FormStartPosition.CenterParent;
            MinimizeBox = MaximizeBox = false;
            ShowInTaskbar = false;
            AutoScaleMode = AutoScaleMode.Dpi;
            Font = font;
            var layout = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 3, RowCount = 2, Padding = new Padding(10), AutoSize = true };
            input = new TextBox { Text = text, Dock = DockStyle.Fill, PlaceholderText = hint, AccessibleName = title, MaxLength = 200 };
            var accept = new Button { Text = ok, DialogResult = DialogResult.OK, AutoSize = true };
            var close = new Button { Text = cancel, DialogResult = DialogResult.Cancel, AutoSize = true };
            layout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            layout.Controls.Add(input, 0, 0);
            layout.SetColumnSpan(input, 3);
            layout.Controls.Add(accept, 1, 1);
            layout.Controls.Add(close, 2, 1);
            Controls.Add(layout);
            AcceptButton = accept;
            CancelButton = close;
            AutoSize = true;
            AutoSizeMode = AutoSizeMode.GrowAndShrink;
            MinimumSize = new Size(LogicalToDeviceUnits(420), 0);
            input.TextChanged += (_, _) => Changed?.Invoke(input.Text);
            Shown += (_, _) => { input.Focus(); input.SelectAll(); };
        }
    }
}
