namespace DsiMusic.Desktop;

// Where a song of another player is now. Players tell their place only now and
// then, some of them never after the start, and many keep the place of the last
// song for a moment. Between two reports the clock of this PC goes on.
internal sealed class SongClock
{
    // A place that was told this shortly before the title belongs to the new song.
    private const long Together = 3000;
    private const double Day = 24 * 3600_000d;

    private long at, news = long.MinValue / 2;
    private double place, rate = 1;
    private bool playing, any;
    private (long Stamp, double Position, uint Length) told;

    /// <summary>0: not known.</summary>
    public uint Length { get; private set; }
    public double Rate => rate;

    public double At(long now)
    {
        double ms = place + (playing ? (now - at) * rate : 0);
        return Math.Clamp(ms, 0, Length > 0 ? Length : Day);
    }

    /// <summary>What a player says. age: how long ago it said the position.</summary>
    public void Read(bool newSong, bool nowPlaying, double speed, long stamp, double position, double length, double age, long now)
    {
        double here = At(now);
        uint total = length is >= 1000 and <= Day ? (uint)length : 0;
        if (!double.IsFinite(position) || position < 0 || position > Day) position = 0;
        speed = speed is >= .1 and <= 8 ? speed : 1;
        var said = (stamp, position, total);
        bool isNews = !any || said != told;
        if (isNews)
        {
            told = said;
            news = now;
            Length = total;
            double passed = nowPlaying && age is > 0 and < Day ? age * speed : 0;
            // Past the end: the player has not told anything since the last song.
            here = total > 0 && position + passed > total + 5000 ? position : position + passed;
        }
        else if (newSong && now - news > Together)
        {
            here = 0;
            Length = 0;
        }
        any = true;
        (place, at, playing, rate) = (here, now, nowPlaying, speed);
    }
    public void Forget() { any = playing = false; place = 0; Length = 0; news = long.MinValue / 2; }
}
