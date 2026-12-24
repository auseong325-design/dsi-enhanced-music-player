using System.Collections.Concurrent;
using System.Runtime.InteropServices;
using DSiMusic;

namespace DsiMusic.Desktop;

internal static class PcPlayers
{
    internal static bool Supported => OperatingSystem.IsWindowsVersionAtLeast(10, 0, 17763);
    /// <summary>Null: this Windows has no such thing. only: for tests, the one player that may be looked at.</summary>
    internal static IPcPlayers? Open(string? only = null) => Supported ? new WindowsPlayers(only) : null;
    /// <summary>The length of a sound file in milliseconds, 0 = not known. Waits; for a worker.</summary>
    internal static uint LengthOf(string path)
    {
        try { return Task.Run(() => WindowsPlayers.Duration(path)).WaitAsync(TimeSpan.FromSeconds(3)).GetAwaiter().GetResult(); }
        catch (Exception e) when (WindowsPlayers.Passing(e)) { return 0; }
    }
}

// The players of this PC, as Windows shows them on its lock screen and beside
// the volume. Since Windows 10 1809; older ones run without this function.
// One thread asks twice a second, as long as somebody wants to know.
internal sealed class WindowsPlayers : IPcPlayers
{
    private const int Every = 500, Soon = 80, Patience = 3000, PictureLater = 5000, PictureSoon = 8000, MaxPicture = SongCover.MaxBytes;

    // Windows.Media.Control: the places of the methods in their interfaces.
    private static readonly Guid managers = new("2050c4ee-11a0-57de-aed7-c97c70338245");
    private const int Request = 6;
    private const int Current = 6, Sessions = 7;                                        // the manager
    private const int App = 6, Media = 7, Line = 8, Playback = 9;                       // a session
    private const int Play = 10, Pause = 11, Next = 16, Previous = 17, Move = 24;
    private const int Title = 6, AlbumArtist = 8, Artist = 9, Album = 10, Thumbnail = 15;
    private const int Controls = 6, Status = 7, Rate = 10;
    private const int CanPlay = 6, CanPause = 7, CanNext = 12, CanPrevious = 13, CanToggle = 16, CanMove = 20;
    private const int Start = 6, End = 7, Position = 10, Told = 11;
    private const int Opened = 1, Changing = 2, Stopped = 3, Playing = 4, Paused = 5;   // of Status
    // An operation, a list, a value that may be missing.
    private const int Result = 8, ResultAfterProgress = 10, Item = 6, Count = 7, Inside = 6;
    // Windows.Storage.Streams, for the picture.
    private static readonly Guid stream = new("905a0fe1-bc53-11df-8c49-001e4fc686da"), input = new("905a0fe2-bc53-11df-8c49-001e4fc686da"),
        buffers = new("71af914d-c10f-484b-bc50-14bc623b3a27"), memory = new("905a0fef-bc53-11df-8c49-001e4fc686da"), closable = new("30d5a829-7fa4-4026-83bb-d75bae4ea99e");
    private const int Open = 6, Size = 6, Read = 6, Make = 6, Close = 6, Length = 7, Bytes = 3;

    private readonly ManualResetEvent stop = new(false);
    private readonly AutoResetEvent wake = new(false);
    private readonly ConcurrentQueue<SongCommand> wishes = new();
    private readonly string self = Path.GetFileName(Environment.ProcessPath ?? "DSi-Music.exe");
    private readonly Dictionary<string, string> names = [];
    private readonly string? only;
    private readonly Thread worker;
    private volatile PlayedState? now;
    // Only the worker has these.
    private Com manager;
    private PlayedSong? song;
    private long since, pictureAt;

    public PlayedState? Now => now;
    internal WindowsPlayers(string? only)
    {
        this.only = only;
        worker = new Thread(Follow) { IsBackground = true, Name = "Players" };
        worker.SetApartmentState(ApartmentState.MTA);
        worker.Start();
    }
    public void Do(SongCommand command) { wishes.Enqueue(command); wake.Set(); }
    public void Dispose() => stop.Set();
    /// <summary>For the tests: true when the worker has gone.</summary>
    internal bool Gone(int ms) => worker.Join(ms);

    internal static bool Passing(Exception e) => e is ExternalException or TimeoutException or IOException or UnauthorizedAccessException or TypeLoadException;

    private void Follow()
    {
        int failures = 0, quick = 0;
        WaitHandle[] either = [stop, wake];
        while (true)
        {
            int pause;
            try
            {
                if (manager.None) manager = Ask();
                while (wishes.TryDequeue(out var wish)) { Obey(wish); quick = 4; }
                Look();
                failures = 0;
                // The answer to a wish is seen at once.
                pause = quick > 0 ? Soon : Every;
                if (quick > 0) quick--;
            }
            catch (OperationCanceledException) { break; }
            catch (Exception e) when (Passing(e))
            {
                // The service of Windows went away, a player closed just now, or this Windows has no such part.
                manager.Dispose();
                manager = default;
                song = null;
                now = null;
                wishes.Clear();
                pause = Math.Min(1000 << Math.Min(failures++, 5), 30000);
            }
            if (WaitHandle.WaitAny(either, pause) == 0) break;
        }
        manager.Dispose();
        manager = default;
        now = null;
    }

    private Com Ask()
    {
        using var factory = Com.Factory("Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager", managers);
        using var asked = factory.Get(Request);
        asked.Finish(Patience, stop);
        return asked.Get(Result);
    }

    // This program's own songs come from itself.
    private bool Mine(string app) => only != null ? app != only : app.EndsWith(self, StringComparison.OrdinalIgnoreCase);
    private static bool Plays(Com session)
    {
        try
        {
            using var info = session.Get(Playback);
            return !info.None && info.Value<int>(Status) == Playing;
        }
        catch (COMException) { return false; }  // it closes just now
    }

    // The one that Windows would control. If that rests while another plays, the other.
    private Com Choose()
    {
        var current = manager.Get(Current);
        try
        {
            if (!current.None && Mine(current.Text(App))) { current.Dispose(); current = default; }
            if (!current.None && Plays(current)) return current;
            using var all = manager.Get(Sessions);
            uint count = all.None ? 0 : Math.Min(all.Value<uint>(Count), 32);
            for (uint i = 0; i < count; i++)
            {
                var other = all.Get(Item, i);
                bool good = false;
                try { good = !other.None && !Mine(other.Text(App)) && Plays(other); }
                finally { if (!good) other.Dispose(); }
                if (!good) continue;
                current.Dispose();
                return other;
            }
            return current;
        }
        catch { current.Dispose(); throw; }
    }

    private void Look()
    {
        using var session = Choose();
        if (session.None) { now = null; song = null; return; }
        string app = session.Text(App);
        using var asked = session.Get(Media);
        asked.Finish(Patience, stop);
        using var media = asked.Get(Result);
        if (media.None) { now = null; song = null; return; }
        string artist = media.Text(Artist);
        var next = new PlayedSong(app, NameOf(app), media.Text(Title), artist.Length > 0 ? artist : media.Text(AlbumArtist), media.Text(Album));
        long time = Environment.TickCount64;
        if (next.Same(song)) next = next with { Picture = song!.Picture };
        else since = pictureAt = time;
        song = next;
        // The title first, the picture when it is here. It may also come later than the title.
        Publish(session, song);
        if (time < pictureAt) return;
        pictureAt = time - since < PictureSoon ? 0 : time + PictureLater;
        using var picture = media.Get(Thumbnail);
        if (picture.None || Fetch(picture, song.Picture?.Length ?? 0) is not { } bytes) return;
        song = song with { Picture = bytes };
        Publish(session, song);
    }

    private void Publish(Com session, PlayedSong of)
    {
        using var info = session.Get(Playback);
        using var line = session.Get(Line);
        var status = (info.None ? 0 : info.Value<int>(Status)) switch
        {
            Playing => SongStatus.Playing,
            Paused => SongStatus.Paused,
            Stopped => SongStatus.Stopped,
            // Between two songs: as before.
            Changing or Opened => now is { } n && n.Song.App == of.App ? n.Status : SongStatus.Paused,
            _ => SongStatus.None
        };
        if (status == SongStatus.None) { now = null; return; }
        var can = SongCan.None;
        double rate = 1;
        using (var c = info.Get(Controls))
            if (!c.None)
            {
                if (c.Flag(CanMove)) can |= SongCan.Seek;
                if (c.Flag(CanNext)) can |= SongCan.Next;
                if (c.Flag(CanPrevious)) can |= SongCan.Previous;
                if (c.Flag(status == SongStatus.Playing ? CanPause : CanPlay) || c.Flag(CanToggle)) can |= SongCan.Pause;
            }
        using (var r = info.Get(Rate))
            if (!r.None) rate = r.Value<double>(Inside);
        // Times are 100 ns, the clock starts in 1601.
        long start = 0, end = 0, position = 0, told = 0;
        if (!line.None) (start, end, position, told) = (line.Value<long>(Start), line.Value<long>(End), line.Value<long>(Position), line.Value<long>(Told));
        double length = ((double)end - start) / 10000;
        if (length < 1000) can &= ~SongCan.Seek;
        now = new(of, status, can, told, ((double)position - start) / 10000, length, ((double)DateTime.UtcNow.ToFileTimeUtc() - told) / 10000, rate);
    }

    // have: the size of the one that is here. The same size again is the same picture.
    private unsafe byte[]? Fetch(Com picture, int have)
    {
        try
        {
            using var asked = picture.Get(Open);
            asked.Finish(Patience, stop);
            using var source = asked.Get(Result);
            if (source.None) return null;
            try
            {
                using var sized = source.As(stream);
                ulong size = sized.Value<ulong>(Size);
                if (size is 0 or > MaxPicture || (int)size == have) return null;
                var bytes = new byte[(int)size];
                using var from = source.As(input);
                using var factory = Com.Factory("Windows.Storage.Streams.Buffer", buffers);
                using var room = factory.Get(Make, (uint)size);
                for (int got = 0; got < bytes.Length;)
                {
                    using var reading = from.Get(Read, room, (uint)(bytes.Length - got), 0);
                    reading.Finish(Patience, stop);
                    using var read = reading.Get(ResultAfterProgress);
                    if (read.None) return null;
                    uint n = read.Value<uint>(Length);
                    if (n == 0 || n > bytes.Length - got) return null;
                    using var there = read.As(memory);
                    Marshal.Copy(there.Value<nint>(Bytes), bytes, got, (int)n);
                    got += (int)n;
                }
                return bytes;
            }
            finally
            {
                using var file = source.As(closable);
                file.Do(Close);
            }
        }
        catch (Exception e) when (Passing(e)) { return null; }
    }

    private void Obey(SongCommand wish)
    {
        try
        {
            using var session = Choose();
            // Another player has started meanwhile: the wish was not for that one.
            if (session.None || session.Text(App) != now?.Song.App) return;
            using var asked = wish.Kind switch
            {
                ReplyKind.Pause => session.Get(Pause),
                ReplyKind.Play => session.Get(Play),
                ReplyKind.Next => session.Get(Next),
                ReplyKind.Previous => session.Get(Previous),
                ReplyKind.Seek => Seek(session, wish.Value),
                _ => default
            };
            if (!asked.None) asked.Finish(Patience, stop);
        }
        catch (Exception e) when (Passing(e)) { }
    }
    private static Com Seek(Com session, uint ms)
    {
        using var line = session.Get(Line);
        return session.Get(Move, (line.None ? 0 : line.Value<long>(Start)) + ms * 10000L);
    }

    // "Spotify.exe" and "MSEdge" are names for Windows. The start menu has the one for people.
    private string NameOf(string app)
    {
        if (names.TryGetValue(app, out string? known)) return known;
        if (names.Count > 200) names.Clear();
        return names[app] = Find() ?? (app.EndsWith(".exe", StringComparison.OrdinalIgnoreCase) ? Path.GetFileNameWithoutExtension(app) : "");
        string? Find()
        {
            const int DisplayName = 5;  // of IShellItem
            try
            {
                if (SHCreateItemFromParsingName("shell:AppsFolder\\" + app, 0, new("43826d1e-e718-42ee-bc55-a1e261c37bfe"), out nint made) < 0) return null;
                using var item = new Com(made);
                nint text = item.Value(DisplayName, 0u);
                string? name = Marshal.PtrToStringUni(text);
                Marshal.FreeCoTaskMem(text);
                return name is { Length: > 0 and < 100 } ? name : null;
            }
            catch (Exception e) when (Passing(e)) { return null; }
        }
    }

    // As the file manager shows it.
    internal static unsafe uint Duration(string path)
    {
        const int GetValue = 5, Number = 21;    // of IPropertyStore; VT_UI8
        if (SHGetPropertyStoreFromParsingName(path, 0, 0, new("886d8eeb-8cf2-4446-8d02-cdba1dbdcf99"), out nint made) < 0) return 0;
        using var store = new Com(made);
        PropertyKey key = new(new("64440490-4c8b-11d1-8b70-080036b11a03"), 3);
        var value = stackalloc ulong[3];
        value[0] = value[1] = value[2] = 0;
        Com.Ok(store.Ask(GetValue, &key, value));
        double ms = (ushort)value[0] == Number ? value[1] / 10000d : 0;
        PropVariantClear(value);
        return ms is > 0 and < 86_400_000 ? (uint)ms : 0;
    }

    [StructLayout(LayoutKind.Sequential)]
    private readonly record struct PropertyKey(Guid Format, uint Id);
    [DllImport("shell32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    private static extern int SHCreateItemFromParsingName(string name, nint context, in Guid type, out nint item);
    [DllImport("shell32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    private static extern int SHGetPropertyStoreFromParsingName(string name, nint context, int flags, in Guid type, out nint store);
    [DllImport("ole32.dll", ExactSpelling = true)]
    private static extern unsafe int PropVariantClear(void* value);
}
