using DsiMusic.Wifi;
using MediaPlayer = System.Windows.Media.MediaPlayer;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private readonly List<string> music = [];
    private MediaPlayer? player;
    private string? currentSong;
    private Bitmap? albumArt;
    private FileTags.Picture? coverPart;
    private CancellationTokenSource? coverRequest;
    private string localTitle = "", localArtist = "", localAlbum = "";
    private SongLyrics? lyrics;                 // of currentSong, null while loading or without any
    private CancellationTokenSource? lyricRequest;
    private SongSpectrum? songMeter;
    private LiveSpectrum? usbMeter;
    // Samples behind what is audible now. A DSi on Wi-Fi sends none.
    private IMeter? ActiveMeter => source switch { Source.Local => songMeter, Source.Usb => usbMeter, _ => null };
    private double PlayTime => source == Source.Local ? player?.Position.TotalSeconds ?? 0 : 0;
    private bool playing, loading, muted, shuffle;
    private int repeat;
    private TimeSpan length => player != null && player.NaturalDuration.HasTimeSpan ?
        player.NaturalDuration.TimeSpan : TimeSpan.Zero;

    private void InitPlayback()
    {
        source = remote.Connected ? Source.Wifi : Source.Local;
    }

    private void ClearCover()
    {
        coverRequest?.Cancel();
        coverRequest = null;
        albumArt?.Dispose();
        albumArt = null;
        coverPart = null;
    }

    private async void LoadCover(string path, FileTags.Picture? picture)
    {
        ClearCover();
        coverPart = picture;
        bool sharp = !prefs.Blur;
        using var request = coverRequest = new CancellationTokenSource();
        try
        {
            var art = await Task.Run(() => AlbumCover.Load(path, picture, request.Token, sharp), request.Token);
            if (request != coverRequest || closing || IsDisposed || currentSong != path) { art?.Dispose(); return; }
            albumArt = art;
            if (Classic) Invalidate();
            else if (art != null) Invalidate(Rect(Canvas.In(deck, -1)));
        }
        catch (OperationCanceledException) when (request.IsCancellationRequested) { }
        finally { if (request == coverRequest) coverRequest = null; }
    }

    private async void LoadLyrics(string path)
    {
        lyricRequest?.Cancel();
        lyrics = null;
        lyricScroll=0; ready=false;
        using var request = lyricRequest = new CancellationTokenSource();
        try
        {
            var found = await Task.Run(() => SongLyrics.Load(path, request.Token), request.Token);
            if (request != lyricRequest || closing || IsDisposed || currentSong != path) return;
            lyrics = found;
            Invalidate();
        }
        catch (OperationCanceledException) when (request.IsCancellationRequested) { }
        finally { if (request == lyricRequest) lyricRequest = null; }
    }

    private void PlayLocal(string path)
    {
        if (USB) { Notify(T("USB 모니터를 먼저 정지하세요.", "Stop USB monitoring first.")); return; }
        if (!File.Exists(path) || !TransferPaths.Audio(path))
            throw new IOException(T("MP3 또는 FLAC 파일을 확인해 주세요.", "Check the MP3 or FLAC file."));
        source = Source.Local;
        startAt = 0;
        CloseVoice();
        player?.Close();
        var next = player = new MediaPlayer();
        currentSong = path;
        localTitle = Path.GetFileNameWithoutExtension(path);
        localArtist = Path.GetFileName(Path.GetDirectoryName(path)) ?? "";
        localAlbum = Path.GetExtension(path)[1..].ToUpperInvariant();
        loading = true;
        playing = false;
        LoadCover(path, FileTags.Read(path, ref localTitle, ref localArtist, ref localAlbum));
        LoadLyrics(path);
        songMeter?.Dispose();
        songMeter = new SongSpectrum(path);
        next.Volume = LocalGain;
        next.IsMuted = muted || testing;
        next.MediaOpened += (_, _) =>
        {
            if (closing || next != player) return;
            loading = false;
            if (!next.HasAudio) PlaybackFailed();
            else if (source == Source.Local && !USB)
            {
                if (startAt > 0) next.Position = TimeSpan.FromSeconds(startAt);
                startAt = 0;
                next.Play();
                playing = true;
                SongStarted();
            }
            fileList.Invalidate(); Invalidate();
        };
        next.MediaEnded += (_, _) =>
        {
            if (closing || next != player) return;
            playing = false;
            if (repeat == 2) { next.Position = TimeSpan.Zero; next.Play(); playing = true; }
            else Try(() => StepSong(1, true));
            Invalidate();
        };
        next.MediaFailed += (_, _) => { if (next == player && !closing) PlaybackFailed(); };
        next.Open(new Uri(path, UriKind.Absolute));
        fileList.Invalidate();
        Invalidate();
    }
    private void PlaybackFailed()
    {
        playing = loading = false;
        var old = player;
        player = null;
        currentSong = null;
        lyrics = null;
        songMeter?.Dispose();
        songMeter = null;
        ClearCover();
        old?.Close();
        Notify(T("PC에서 이 곡을 열 수 없습니다. 음악 파일과 Windows 코덱을 확인하세요.",
                 "Can't open this song. Check the file and Windows audio codecs."), 9000);
        fileList.Invalidate();
    }
    private void PauseLocal()
    {
        if (player != null && playing) player.Pause();
        playing = false;
    }
    private void StepSong(int by, bool ended = false)
    {
        var order = PlayOrder;
        if (order.Count == 0) { if (!ended) AddMusic(); return; }
        int i = -1;
        for (int j = 0; currentSong != null && j < order.Count; j++)
            if (string.Equals(order[j], currentSong, StringComparison.OrdinalIgnoreCase)) { i = j; break; }
        if (shuffle && order.Count > 1 && i >= 0) i = (i + Random.Shared.Next(1, order.Count)) % order.Count;
        else
        {
            i = i < 0 ? 0 : i + by;
            if (ended && repeat == 0 && (i >= order.Count || i < 0)) { player?.Stop(); playing = false; return; }
            i = (i + order.Count) % order.Count;
        }
        // Pass over songs whose file is gone, e.g. on a drive that isn't connected.
        for (int tries = 0; tries < 64 && order.Count > 1 && !File.Exists(order[i]); tries++)
        {
            int next = shuffle ? Random.Shared.Next(order.Count) : i + (by < 0 ? -1 : 1);
            if (ended && repeat == 0 && (next >= order.Count || next < 0)) { player?.Stop(); playing = false; return; }
            i = (next + order.Count) % order.Count;
        }
        PlayLocal(order[i]);
        if (page == Sheet.Music) { fileList.ClearSelected(); SelectPath(order[i]); }
    }

    private void AdjustVolume(int direction)
    {
        Try(() => TransportKey(direction < 0 ? Transport.Quieter : Transport.Louder));
    }
    private void ChangeSource(Source next)
    {
        if (next == Source.Wifi && !remote.Connected) { DevicePage(false); return; }
        if (next == Source.Usb && !USB) { DevicePage(true); return; }
        if (source != next && next != Source.Local)
        {
            podPage=PodPage.Playing;
            PauseLocal();
        }
        if (next == Source.Local && USB) StopUsb();
        source = next;
        if (next == Source.Usb) DevicePage(true);
        Invalidate();
    }
    private void TransportKey(Transport key)
    {
        if (source == Source.Wifi)
        {
            if (!remote.Connected) { DevicePage(false); return; }
            if (key == Transport.Toggle && remote.Track.Length == 0) { Go(Sheet.Receive); return; }
            link.Control(key);
            return;
        }
        if (source == Source.Usb)
        {
            if (key is Transport.Louder or Transport.Quieter)
                UsbLevel(prefs.UsbVolume + (key == Transport.Louder ? 5 : -5));
            else if (key is Transport.Mute or Transport.Toggle)
            {
                if (audio == null) DevicePage(true);
                else UsbMute();
            }
            return;
        }
        switch (key)
        {
            case Transport.Toggle:
                if (player == null)
                {
                    if (music.Count == 0) AddMusic();
                    var chosen = page == Sheet.Music ? Selected().FirstOrDefault().Path : null;
                    if (chosen != null) PlayLocal(chosen);
                    else if (VisibleMusic.Count > 0) PlayLocal(VisibleMusic[0]);
                    else if (music.Count > 0) PlayLocal(music[0]);
                }
                else if (playing) PauseLocal();
                else if (!loading) { player.Play(); playing = true; }
                break;
            case Transport.Previous: StepSong(-1); break;
            case Transport.Next: StepSong(1); break;
            case Transport.Shuffle: shuffle = !shuffle; break;
            case Transport.Repeat: repeat = (repeat + 1) % 3; break;
            case Transport.Back10: SeekBy(-10); break;
            case Transport.Ahead10: SeekBy(10); break;
            case Transport.Mute:
                muted = !muted;
                if (player != null) player.IsMuted = muted || testing;
                break;
            case Transport.Louder:
            case Transport.Quieter:
                prefs.Volume = Math.Clamp(prefs.Volume + (key == Transport.Louder ? 5 : -5), 0, 100);
                muted = false;
                if (player != null) { player.IsMuted = testing; player.Volume = LocalGain; }
                break;
        }
        Invalidate();
    }
    private void SeekBy(int seconds)
    {
        if (player != null && length.TotalSeconds > 0) SeekLocal((player.Position.TotalSeconds + seconds) / length.TotalSeconds);
    }
    private void SeekLocal(double ratio)
    {
        if (player != null && length.TotalSeconds > 0)
            player.Position = TimeSpan.FromSeconds(Math.Clamp(ratio, 0, .99999) * length.TotalSeconds);
    }
    private static string Duration(double value)
    {
        int total = (int)Math.Max(0, value);
        return total >= 3600 ? $"{total / 3600}:{total / 60 % 60:00}:{total % 60:00}" : $"{total / 60}:{total % 60:00}";
    }
}
