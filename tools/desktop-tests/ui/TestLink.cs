using DsiMusic.Wifi;

internal sealed class TestLink(string inbox) : IDeviceLink
{
    public event Action<LinkView>? Changed;
    public LinkView View { get; private set; } = new(false, false, false, "", "", "", "", "", 0, 0, "", [], "", 0, 0, 0, 0, inbox, false, "");
    public string Last = "";
    public void Report(LinkView view)
    {
        View = view;
        Changed?.Invoke(view);
    }
    public void Connect(string? id) => Report(View with
    {
        Listening = true,
        Connected = true,
        Paired = true,
        Peer = "192.168.0.4",
        Track = "여름 한낮의 라디오",
        Artist = "Paper Lantern",
        Playback = "MP3",
        PositionMs = 83000,
        DurationMs = 248000,
        PlayState = 1,
        ThemeId = id,
        Volume = -6,
        Folder = "music",
        Entries = [new("2008 여름", true, 0), new("01 여름 한낮의 라디오.mp3", false, 6448800), new("02 On the road.flac", false, 22761002)]
    });
    public IReadOnlyList<Adapter> Adapters() => [];
    public void Start(Adapter adapter) => throw new NotSupportedException();
    public void Pair(string root) => throw new NotSupportedException();
    public void Stop() => Report(View with { Listening = false, Connected = false, PlayState = 0, ThemeId = null, Entries = [] });
    public void Browse(string folder) => Last = "browse/" + folder;
    public void Receive(RemoteEntry[] entries) => Last = "receive/" + entries.Length;
    public void Control(Transport command) => Last = command.ToString();
    public readonly List<uint> Seeks = [];
    public readonly List<int> Volumes = [];
    public void Seek(uint milliseconds)
    {
        Seeks.Add(milliseconds);
        Last = "seek/" + milliseconds;
        Report(View with { PositionMs = milliseconds });
    }
    public void SetVolume(int decibels)
    {
        Volumes.Add(decibels);
        Last = "volume/" + decibels;
        Report(View with { Volume = decibels });
    }
    public void ApplyTheme(string id)
    {
        Last = id;
        Report(View with { ThemeId = id });
    }
    public void Tracks(RemoteEntry[] entries, bool play) => Last = (play ? "play/" : "queue/") + entries.Length;
    public IReadOnlyCollection<string>? LastPhotos;
    public void Send(string[] localFiles, string target, IReadOnlyCollection<string>? photoResults = null) { Last = target + "/" + localFiles.Length; LastPhotos = photoResults; }
    public void Cancel() => Last = "cancel";
    public void SetInbox(string folder) => throw new NotSupportedException();
    // The song of this PC over Wi-Fi: turns as the real link gives them, to a pretended DSi.
    public ILinkGuest? Guest { get => guest; set => guest = value; }
    private volatile ILinkGuest? guest;
    public readonly PretendedDsi Dsi = new() { Air = true };
    public volatile byte Refuses;
    public void Turns(int ms)
    {
        for (long end = Environment.TickCount64 + ms; Environment.TickCount64 < end; Thread.Sleep(5))
            if (guest is { Due: true } g) Task.Run(() => g.Turn(Exchange)).Wait();
    }
    private Task<byte[]> Exchange(ReadOnlyMemory<byte> reports)
    {
        if (Refuses != 0) throw new DeviceError("refused", status: Refuses);
        for (int at = 0; at < reports.Length; at += 63) Dsi.Take(reports.Span.Slice(at, 63), DSiMusic.SongLink.Now);
        byte[] said = [.. Dsi.Out.SelectMany(r => r)];
        Dsi.Out.Clear();
        return Task.FromResult(said);
    }
    public void Leave() { Stop(); guest?.Left(); }
    public void Dispose() { }
}
