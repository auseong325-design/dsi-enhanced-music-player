using DSiMusic;

namespace DsiMusic.Desktop;

/// <summary>A song as its player names it. Picture: a file as the player gave it. File: only for this program's own songs.</summary>
internal sealed record PlayedSong(string App, string Player, string Title, string Artist, string Album, byte[]? Picture = null, string? File = null)
{
    internal bool Same(PlayedSong? o) => o != null && App == o.App && Title == o.Title && Artist == o.Artist && File == o.File;
}
/// <summary>What a player says now. Stamp and Age: when it said the position. Without an age the position is of this moment.</summary>
internal sealed record PlayedState(PlayedSong Song, SongStatus Status, SongCan Can, long Stamp, double Position, double Length, double Age = 0, double Rate = 1);

/// <summary>The players of this PC other than this program.</summary>
internal interface IPcPlayers : IDisposable
{
    PlayedState? Now { get; }
    void Do(SongCommand command);
}

// Follows the song of this PC and tells it to the DSi: which player counts, the
// place, the words, the cover and the history. No window and no Windows calls;
// everything runs on the thread that calls Step.
internal sealed class SongRelay(Action<Action> post, Func<PlayedSong, uint, Func<CancellationToken, SongLyrics?>> findWords, Func<string, CancellationToken, SongCover.Pixels?> fileCover)
{
    // Players hand over the picture a moment after the title.
    internal const int PictureWait = 1500;
    internal const string Own = "";

    private readonly SongClock clock = new();
    private SongLink? link;
    private PlayedSong? song;
    private PlayedState? state;
    private CancellationTokenSource? wordsRequest, coverRequest;
    private bool wordsKnown, coverKnown, ownWasPlaying, otherWasPlaying, ownLast;
    private ushort[]? cover;
    private byte[]? picture;
    private uint wordsFor;
    private long since, last;
    private double heard, furthest;
    private DateTime began;
    private (SongStatus Status, SongCan Can, double Ms, uint Length, double Rate, long At, bool Any) told;

    public PlayedSong? Song => song;
    public SongStatus Status => state?.Status ?? SongStatus.None;
    public SongCan Can => state?.Can ?? SongCan.None;
    public uint Length => clock.Length;
    public double Position(long now) => clock.At(now);
    /// <summary>Null while searching and when there are none; see WordsKnown.</summary>
    public SongLyrics? Words { get; private set; }
    public bool WordsKnown => wordsKnown;
    public ushort[]? Cover => cover;
    /// <summary>The song, its words or its picture are other ones.</summary>
    public event Action? Changed;
    /// <summary>A song that was heard long enough, when it is over.</summary>
    public event Action<SongHistory.Entry>? Heard;

    /// <summary>The road to the DSi, or none.</summary>
    public void Connect(SongLink? to)
    {
        link = to;
        told = default;
        if (link != null && song != null) Announce();
    }

    /// <summary>own: this program's playback, other: the rest of the PC.</summary>
    public void Step(long now, PlayedState? own, PlayedState? other)
    {
        if (other is { Song: { Title.Length: 0, Artist.Length: 0 } }) other = null;
        bool ownPlays = own?.Status == SongStatus.Playing, otherPlays = other?.Status == SongStatus.Playing;
        // The one that started last; without any that plays, the one before.
        if (ownPlays && !ownWasPlaying || ownPlays && !otherPlays) ownLast = true;
        else if (otherPlays && !otherWasPlaying || otherPlays && !ownPlays) ownLast = false;
        (ownWasPlaying, otherWasPlaying) = (ownPlays, otherPlays);
        var next = (ownLast ? own : other) ?? own ?? other;

        double passed = last == 0 ? 0 : Math.Clamp(now - last, 0, 5000);
        last = now;
        if (state?.Status == SongStatus.Playing) heard += passed;

        if (next == null)
        {
            if (song != null) { Finish(); song = null; state = null; clock.Forget(); Drop(); Changed?.Invoke(); }
            Tell(now);
            return;
        }
        bool fresh = !next.Song.Same(song), album = !fresh && next.Song.Album != song!.Album;
        if (fresh)
        {
            Finish();
            Drop();
            since = now;
            began = DateTime.Now;
        }
        song = next.Song;
        state = next;
        bool mine = song.App == Own;
        // This program knows its own place at every moment.
        if (mine && fresh) clock.Forget();
        clock.Read(fresh, next.Status == SongStatus.Playing, next.Rate, mine ? now : next.Stamp, next.Position, next.Length, mine ? 0 : next.Age, now);
        double place = clock.At(now);
        // The same song from the start once more counts once more.
        if (!fresh && place < 5000 && furthest > 30000) { Finish(); began = DateTime.Now; }
        furthest = Math.Max(furthest, place);

        if (fresh || album) Announce();
        // The length helps to find the right words, and some players tell it late.
        if (!wordsKnown && wordsRequest == null || clock.Length != 0 && wordsFor == 0 && Words == null && wordsRequest == null) FindWords();
        FindCover(now);
        Tell(now);
        if (fresh || album) Changed?.Invoke();
    }

    private void Announce()
    {
        link?.Song(song!.Title, song.Artist, song.Album, song.Player);
        told = default;
        if (wordsKnown) SendWords();
        if (coverKnown) link?.Cover(cover);
    }

    private void Tell(long now)
    {
        if (link == null) return;
        var status = Status;
        double ms = clock.At(now);
        // The link and the DSi go on by the clock themselves.
        double expected = told.Ms + (told.Status == SongStatus.Playing ? (now - told.At) * told.Rate : 0);
        if (told.Any && status == told.Status && Can == told.Can && clock.Length == told.Length && clock.Rate == told.Rate && Math.Abs(expected - ms) < 250) return;
        told = (status, Can, ms, clock.Length, clock.Rate, now, true);
        link.Status(status, Can, ms, clock.Length, clock.Rate, now);
    }

    private void Drop()
    {
        wordsRequest?.Cancel();
        coverRequest?.Cancel();
        wordsRequest = coverRequest = null;
        wordsKnown = coverKnown = false;
        Words = null;
        cover = null;
        picture = null;
        wordsFor = 0;
    }

    private void FindWords()
    {
        var of = song!;
        uint length = wordsFor = clock.Length;
        var request = wordsRequest = new CancellationTokenSource();
        // The first part here, where the library may be read, the search on a worker.
        var find = findWords(of, length);
        Work(request, () => find(request.Token), words =>
        {
            if (wordsRequest != request) return;
            wordsRequest = null;
            bool same = wordsKnown && words == null && Words == null;
            (Words, wordsKnown) = (words, true);
            if (!same) { SendWords(); Changed?.Invoke(); }
        });
    }
    /// <summary>There are other files with words now.</summary>
    public void SearchAgain()
    {
        if (song == null) return;
        wordsRequest?.Cancel();
        wordsRequest = null;
        FindWords();
    }
    private void SendWords() => link?.Lyrics(Words?.Lines.Select(l => new WireLine(l.At < 0 ? Wire.Untimed : (uint)(l.At * 1000), l.Text)).ToList());

    private void FindCover(long now)
    {
        if (coverRequest != null) return;
        if (song!.File is { } file)
        {
            if (coverKnown) return;
            var own = coverRequest = new CancellationTokenSource();
            Work(own, () => SongCover.Make(fileCover(file, own.Token)), made => Take(own, made));
            return;
        }
        if (song.Picture is not { } bytes)
        {
            if (!coverKnown && now - since >= PictureWait) { coverKnown = true; link?.Cover(null); }
            return;
        }
        if (ReferenceEquals(bytes, picture) || picture != null && bytes.AsSpan().SequenceEqual(picture)) { picture = bytes; return; }
        picture = bytes;
        var request = coverRequest = new CancellationTokenSource();
        Work(request, () => SongCover.Make(SongCover.Decode(bytes)), made => Take(request, made));
    }
    private void Take(CancellationTokenSource request, ushort[]? made)
    {
        if (coverRequest != request) return;
        coverRequest = null;
        bool same = coverKnown && (made == null ? cover == null : cover != null && made.AsSpan().SequenceEqual(cover));
        (cover, coverKnown) = (made, true);
        if (same) return;
        link?.Cover(made);
        Changed?.Invoke();
    }

    private void Work<T>(CancellationTokenSource request, Func<T?> find, Action<T?> done) where T : class => Task.Run(() =>
    {
        T? result = null;
        try { result = find(); }
        catch (OperationCanceledException) { return; }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidOperationException or ArgumentException or
            NotSupportedException or OutOfMemoryException or System.Runtime.InteropServices.ExternalException) { }
        if (!request.IsCancellationRequested) post(() => done(result));
    });

    /// <summary>The song is over, for the history. Also before the end of the program.</summary>
    public void Finish()
    {
        if (song != null && song.Title.Length > 0 && SongHistory.Counts(heard, clock.Length))
            Heard?.Invoke(new(began, (int)(heard / 1000), (int)(clock.Length / 1000), song.Title, song.Artist, song.Album));
        heard = furthest = 0;
    }
    public void Stop()
    {
        Finish();
        Drop();
        song = null;
        state = null;
        clock.Forget();
        told = default;
        last = 0;
        ownWasPlaying = otherWasPlaying = false;
    }
}
