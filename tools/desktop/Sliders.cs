using DsiMusic.Wifi;

namespace DsiMusic.Desktop;

// Seek and volume sliders for the PC, Wi-Fi and USB sources. A drag shows the
// pointer position at once. Windows MediaPlayer and the USB gain follow every
// move; the DSi receives at most one value per RemoteInterval and the final
// value on release. The link keeps only the newest value besides.
internal sealed partial class StudioForm
{
    internal const int RemoteInterval = 110, LocalInterval = 35, HoldAfterRelease = 1400;
    private double? dragSeek, dragVolume, sentSeek, sentVolume;
    private double? heldSeek, heldVolume;
    private long holdUntil, lastSeekSend = -RemoteInterval, lastVolumeSend = -RemoteInterval;
    private bool volumeChanged, scrubbing;
    // Where the drag began. A drag or a held value stays with that source, that
    // DSi and (for a seek) that song: it never reaches another one.
    private Source seekSource, volumeSource;
    private string seekSong = "", volumePeer = "";
    private static string Peer(LinkView v) => v.Connected ? v.Peer : "";
    private static string Song(LinkView v) => v.Connected ? v.Peer + "\n" + v.Track + "\n" + v.Artist : "";
    private string SongNow(LinkView v) => source switch
    {
        Source.Wifi => Song(v),
        Source.Local => currentSong ?? "",
        _ => ""
    };
    private bool Stale(LinkView v) =>
        (dragSeek != null && (seekSource != source || seekSong != SongNow(v))) ||
        (dragVolume != null && (volumeSource != source || (source == Source.Wifi && volumePeer != Peer(v))));

    /// <summary>The visible position while dragging, then the player position (0..1).</summary>
    public double DisplayProgress
    {
        get
        {
            if (dragSeek is double d) return d;
            if (heldSeek is double h && source == Source.Wifi && clock.ElapsedMilliseconds < holdUntil) return h;
            return source switch
            {
                Source.Wifi => remote.DurationMs > 0 ? Math.Clamp(remote.PositionMs / (double)remote.DurationMs, 0, 1) : 0,
                Source.Local => player != null && length.TotalSeconds > 0 ?
                    Math.Clamp(player.Position.TotalSeconds / length.TotalSeconds, 0, 1) : 0,
                _ => 0
            };
        }
    }

    /// <summary>The visible level of the current source (0..1). A DSi at -41 dB is muted and reads 0.</summary>
    public double DisplayVolume
    {
        get
        {
            if (dragVolume is double d) return d;
            if (heldVolume is double h && source == Source.Wifi && clock.ElapsedMilliseconds < holdUntil) return h;
            return source switch
            {
                Source.Wifi => RemoteRatio(remote.Volume),
                Source.Usb => prefs.UsbVolume / 100d,
                _ => prefs.Volume / 100d
            };
        }
    }

    /// <summary>True while the current source is muted (local, USB or a DSi at -41 dB).</summary>
    public bool DisplayMuted => source switch
    {
        Source.Wifi => remote.Volume <= LinkView.Mute && dragVolume is not > 0,
        Source.Usb => usbMuted,
        _ => muted
    };

    public bool CanSeek => source switch
    {
        Source.Local => player != null && !loading && length.TotalSeconds > 0,
        Source.Wifi => remote.Connected && !remote.Busy && remote.DurationMs > 0 && remote.Track.Length > 0,
        _ => false
    };

    public bool CanVolume => source switch
    {
        Source.Wifi => remote.Connected && !remote.Busy,
        Source.Usb => audio != null,
        _ => true
    };

    internal static double RemoteRatio(int db) =>
        db <= LinkView.Mute ? 0 : Math.Clamp((db - LinkView.Mute) / (double)-LinkView.Mute, 0, 1);
    internal static int RemoteDecibels(double ratio) =>
        (int)Math.Round(LinkView.Mute + Math.Clamp(ratio, 0, 1) * -LinkView.Mute);

    /// <summary>Seek to a fraction of the current track. Safe to call for every mouse move.</summary>
    public void SliderSeek(double ratio)
    {
        if (Stale(remote)) { CancelSlide(); return; }
        if (double.IsNaN(ratio) || !CanSeek) return;
        ratio = Math.Clamp(ratio, 0, 1);
        if (dragSeek == null) { seekSource = source; seekSong = SongNow(remote); }
        dragSeek = ratio;
        SendSeek(false);
        InvalidateDeck();
    }

    /// <summary>Set the level of the current source. Moving above zero also unmutes.</summary>
    public void SliderVolume(double ratio)
    {
        if (Stale(remote)) { CancelSlide(); return; }
        if (double.IsNaN(ratio) || !CanVolume) return;
        ratio = Math.Clamp(ratio, 0, 1);
        if (dragVolume == null) { volumeSource = source; volumePeer = Peer(remote); }
        dragVolume = ratio;
        SendVolume(false);
        InvalidateDeck();
    }

    private void SendSeek(bool final)
    {
        if (dragSeek is not double ratio || (!final && sentSeek == ratio)) return;
        long now = clock.ElapsedMilliseconds;
        if (source == Source.Local)
        {
            // Scrub paused: the end of the song must not start the next one mid-drag.
            if (!final && !scrubbing && playing && player != null) { player.Pause(); scrubbing = true; }
            if (!final && now - lastSeekSend < LocalInterval) return;
            SeekLocal(ratio);
        }
        else if (source == Source.Wifi)
        {
            if (!final && now - lastSeekSend < RemoteInterval) return;
            if (sentSeek == ratio) return;
            link.Seek((uint)Math.Round(ratio * Math.Max(0, (double)remote.DurationMs - 1)));
        }
        else return;
        sentSeek = ratio;
        lastSeekSend = now;
    }

    private void SendVolume(bool final)
    {
        if (dragVolume is not double ratio || (!final && sentVolume == ratio)) return;
        long now = clock.ElapsedMilliseconds;
        switch (source)
        {
            case Source.Wifi:
                if (!final && now - lastVolumeSend < RemoteInterval) return;
                if (sentVolume == ratio) return;
                link.SetVolume(RemoteDecibels(ratio));
                break;
            case Source.Usb:
                // AudioLink applies the gain to the next block: real time.
                UsbLevel((int)Math.Round(100 * ratio));
                volumeChanged = true;
                break;
            default:
                prefs.Volume = (int)Math.Round(100 * ratio);
                if (ratio > 0) muted = false;
                if (player != null) { player.IsMuted = muted || testing; player.Volume = LocalGain; }
                volumeChanged = true;
                break;
        }
        sentVolume = ratio;
        lastVolumeSend = now;
    }

    /// <summary>Called on release or lost capture. Sends the last value and keeps it on screen briefly.</summary>
    private void FinishSlide()
    {
        if (dragSeek == null && dragVolume == null) return;
        if (Stale(remote)) { CancelSlide(); return; }
        Try(() => SendSeek(true));
        Try(() => SendVolume(true));
        if (scrubbing)
        {
            scrubbing = false;
            if (player != null && playing && source == Source.Local) player.Play();
        }
        if (source == Source.Wifi)
        {
            heldSeek = dragSeek;
            heldVolume = dragVolume;
            holdUntil = clock.ElapsedMilliseconds + HoldAfterRelease;
        }
        dragSeek = dragVolume = sentSeek = sentVolume = null;
        if (volumeChanged) { volumeChanged = false; Remember(); }
        InvalidateDeck();
    }

    // Throttled values that were skipped during a fast drag.
    private void FlushSlide()
    {
        if (Stale(remote)) { CancelSlide(); return; }
        if (dragSeek != null) Try(() => SendSeek(false));
        if (dragVolume != null) Try(() => SendVolume(false));
    }

    private bool Sliding => dragSeek != null || dragVolume != null;

    // End the drag without sending anything more and let go of the pointer:
    // the source, the connection or the song under it has changed.
    private void CancelSlide()
    {
        bool resume = scrubbing && player != null && playing && source == Source.Local;
        dragSeek = dragVolume = sentSeek = sentVolume = heldSeek = heldVolume = null;
        scrubbing = false;
        if (resume) player!.Play();
        if (volumeChanged) { volumeChanged = false; Remember(); }
        if (podDrag || (held != null && At(held) is { Slide: not null })) { podDrag=false; held = null; Capture = false; }
        InvalidateDeck();
    }

    // The deck repaints alone (OnPaint has a fast path). A slider outside it,
    // e.g. in the library layout, repaints the union with its own area.
    private void InvalidateDeck()
    {
        if (deck.Width <= 0) { Invalidate(); return; }
        var area = deck;
        if (held != null && At(held) is { } slider) area = RectangleF.Union(area, slider.Area);
        Invalidate(Rect(Canvas.In(area, -2)));
    }

    // Called with every new status, before it replaces `remote`. Another DSi,
    // a lost connection or (for the position) another song ends the drag and
    // the hold. A status poll that confirms the requested position ends the
    // hold early.
    private void SettleHold(LinkView next)
    {
        if (Stale(next)) CancelSlide();
        if (Peer(next) != Peer(remote)) heldSeek = heldVolume = null;
        else if (Song(next) != Song(remote)) heldSeek = null;
        if (heldSeek is double h && next.DurationMs > 0 &&
            Math.Abs(next.PositionMs / (double)next.DurationMs - h) * next.DurationMs < 1500) heldSeek = null;
        if (heldVolume is double v && RemoteDecibels(v) == next.Volume) heldVolume = null;
    }
}
