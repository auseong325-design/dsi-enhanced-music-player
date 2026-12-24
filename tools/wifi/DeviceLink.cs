using System.Net;
using System.Net.Security;
using System.Net.Sockets;
using System.Security.Authentication;
using System.Security.Cryptography;
using System.Diagnostics;

namespace DsiMusic.Wifi;

internal sealed class DeviceLink : IDeviceLink
{
    private readonly object gate = new();
    private readonly Queue<Job> queue = new();
    private readonly string keyPath;
    private sealed class Batch(int count)
    {
        internal readonly int Count=count;
        internal int Done, Failed;
        internal string FirstError="";
    }
    // A seek belongs to the song the PC showed when the slider moved.
    private sealed record Target(uint Ms, string Track, string Artist);
    private sealed record Job(Op Op, string Path, string File = "", long Size = 0,
                              Transport Control = default, Batch? Batch = null,
                              int Value = 0, Absolute? Kind = null, Target? Seek = null,
                              Func<Wire,Func<bool>,Action<long,long,long>,Task>? Work = null, Action? Drop = null);
    private CancellationTokenSource? source;
    private Task? service;
    private long generation, cancelled;
    private LinkView view;
    // Slider targets. Only the newest value is sent; one request is in flight.
    private Target? seekTo;
    private const uint MaxSeek = 24u * 3600 * 1000; // LINK_SEEK_MAX
    // Relative steps for an older player: 10 s each, at most two hours.
    private const int StepMs = 10000, MaxSteps = 720, EndMargin = 4000;
    private int? volumeTo;
    internal DeviceLink(string? store = null, string? inbox = null)
    {
        keyPath = store ?? Identity.DefaultStore;
        inbox ??= Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile),"Downloads","DSi Music");
        bool paired = false;
        string warning = "";
        try
        {
            using var identity = Identity.Load(keyPath);
            paired = identity != null;
        }
        catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException or CryptographicException)
        {
            // A damaged or inaccessible Wi-Fi store must not disable local music, USB or conversion.
            warning = "Wi-Fi 등록 정보를 열 수 없습니다. 원래 등록한 Windows 계정과 백업을 확인하세요.";
        }
        view = new(false,false,paired, "대기 중지", "", "", "", "", 0,0, "",
                   Array.Empty<RemoteEntry>(), "",0,0,0,0,inbox,false, warning);
    }

    public event Action<LinkView>? Changed;
    public LinkView View { get { lock (gate) return view; } }
    private volatile ILinkGuest? guest;
    public ILinkGuest? Guest { get => guest; set => guest = value; }
    public IReadOnlyList<Adapter> Adapters() => PrivateLan.List();

    // All publications are serialized. The form posts to the UI thread with BeginInvoke.
    private void Publish(LinkView next)
    {
        view = next with { Pending = queue.Count };
        Changed?.Invoke(view);
    }

    public void Pair(string root)
    {
        lock (gate)
        {
            if (source != null) throw new IOException("연결 대기를 멈춘 뒤 카드를 등록해 주세요.");
            using var identity = Identity.Pair(keyPath,root);
            Publish(view with { Paired=true, LastResult="SD 등록과 확인을 마쳤습니다." });
        }
    }

    public void SetInbox(string folder)
    {
        string path = Path.GetFullPath(folder);
        if (!Directory.Exists(path)) throw new DirectoryNotFoundException("저장 폴더가 없습니다.");
        lock (gate)
        {
            if (view.Busy || queue.Count > 0) throw new IOException("전송을 마친 뒤 폴더를 변경해 주세요.");
            Publish(view with { Inbox = path });
        }
    }

    public void Start(Adapter adapter)
    {
        if (!Adapters().Contains(adapter)) throw new IOException("같은 공유기의 사설 주소를 선택해 주세요.");
        Listen(adapter, false);
    }

    private void Listen(Adapter adapter, bool test)
    {
        lock (gate)
        {
            if (source != null) throw new IOException("이미 대기 중입니다.");
            var identity = Identity.Load(keyPath) ?? throw new IOException("먼저 SD 카드를 등록해 주세요.");
            var listener = new TcpListener(adapter.Address,Identity.Port);
            listener.Server.ExclusiveAddressUse = true;
            try { listener.Start(2); }
            catch { listener.Stop(); identity.Dispose(); throw; }
            var cancel = source = new CancellationTokenSource();
            long id = ++generation;
            Publish(view with { Listening=true, State="DSi 연결 대기", LastResult="" });
            service = Task.Run(async () => {
                using (identity)
                using (listener)
                {
                    using var close = cancel.Token.Register(listener.Stop);
                    try { await Run(listener,adapter,identity,id,cancel.Token,test); }
                    catch (Exception e) when (Expected(e))
                    {
                        lock (gate)
                        {
                            if (generation == id)
                            {
                                Stop();
                                Publish(view with {LastResult="대기 실패 · " + Display(e)});
                            }
                        }
                    }
                    finally { cancel.Dispose(); }
                }
            });
        }
    }

#if WIFI_TEST
    internal void ListenForTest() => Listen(new Adapter("test", IPAddress.Loopback, IPAddress.Parse("255.0.0.0")),true);
    internal Task? Service => service;
#endif

    private static bool Expected(Exception e) => e is IOException or SocketException or AuthenticationException
        or OperationCanceledException or ObjectDisposedException or CryptographicException or InvalidDataException
        or UnauthorizedAccessException or ArgumentException or InvalidOperationException;

    private static string Display(Exception e) => e switch {
        OperationCanceledException => "연결 시간이 초과되었습니다.",
        AuthenticationException => "인증 실패 · 카드 등록과 WPA2 연결을 확인해 주세요.",
        EndOfStreamException => "DSi 연결이 종료되었습니다.",
        _ => e.Message
    };

    private async Task Run(TcpListener listener, Adapter adapter, Identity identity, long id,
                           CancellationToken stop, bool test)
    {
        using var beacon = new UdpClient(new IPEndPoint(adapter.Address,0));
        beacon.EnableBroadcast = true;
        var destination = new IPEndPoint(PrivateLan.Broadcast(adapter),Identity.Port);
        byte[] packet = identity.Beacon(adapter.Address);
        while (!stop.IsCancellationRequested)
        {
            var accept = listener.AcceptTcpClientAsync(stop).AsTask();
            while (!accept.IsCompleted)
            {
                if (!test)
                {
                    if (!Adapters().Contains(adapter)) throw new IOException("선택한 네트워크 연결이 변경되었습니다.");
                    try { await beacon.SendAsync(packet,destination,stop); }
                    catch (SocketException)
                    {
                        lock (gate) if (generation == id)
                            Publish(view with { LastResult = "자동 검색을 사용할 수 없습니다. DSi에서 IP를 지정해 주세요." });
                    }
                }
                await Task.WhenAny(accept,Task.Delay(1200,stop));
                stop.ThrowIfCancellationRequested();
            }
            using var tcp = await accept;
            var peer = ((IPEndPoint)tcp.Client.RemoteEndPoint!).Address;
            if (test ? !peer.Equals(IPAddress.Loopback) : !PrivateLan.Allows(adapter,peer)) continue;
            tcp.NoDelay = true;
            string result = "DSi 연결을 종료했습니다.";
            try
            {
                using var tls = new SslStream(tcp.GetStream());
                var wire = new Wire(tls,stop);
                await wire.Authenticate(identity);
                // A v0.52 Wi-Fi peer can still handle files and playback.
                string? theme=null;
                try { theme=await wire.Theme(""); }
                catch (DeviceError) { }
                lock (gate)
                {
                    if (generation != id) return;
                    queue.Enqueue(new Job(Op.List,""));
                    Publish(view with { Connected=true, ThemeId=theme, State="연결됨", Peer=peer.ToString(), LastResult="" });
                }
                await Session(wire,id,stop);
            }
            catch (Exception e) when (Expected(e)) { result = Display(e); }
            finally
            {
                lock (gate)
                {
                    if (generation == id) Reset(true,result);
                }
                guest?.Left();
            }
        }
    }

    // Whoever waits for work that will not be done has to know.
    private void Clear()
    {
        var dropped = queue.Where(j => j.Drop != null).ToArray();
        queue.Clear();
        foreach (var job in dropped) job.Drop!();
    }

    private void Reset(bool listening, string msg)
    {
        Clear();
        seekTo = null;
        volumeTo = null;
        cancelled++;
        Publish(view with { Listening=listening, Connected=false, State=listening?"DSi 연결 대기":"대기 중지",
            Peer="", Track="", Artist="", Playback="", PositionMs=0,DurationMs=0, Folder="",
            Entries=Array.Empty<RemoteEntry>(), Transfer="", Completed=0, Total=0, BytesPerSecond=0,
            LastResult=msg, Busy=false, Listing=false, ThemeId=null, PlayState=0, Repeat=0, Shuffle=false, Volume=0,
            Direct=null });
    }

    public void Stop()
    {
        lock (gate)
        {
            var old = source;
            if (old == null) return;
            source = null;
            generation++;
            old.Cancel();
            Reset(false,"대기를 중지했습니다.");
        }
    }

    public void Dispose()
    {
        Stop();
        GC.SuppressFinalize(this);
    }

    private void Add(IEnumerable<Job> jobs)
    {
        var items = jobs.ToArray();
        lock (gate)
        {
            if (!view.Connected) throw new IOException("DSi와 먼저 연결해 주세요.");
            if (items.Length + queue.Count > 512) throw new IOException("한 번에 최대 512개까지 예약할 수 있습니다.");
            var batch=items.Length>1 && items[0].Op is Op.Put or Op.Get or Op.Enqueue ? new Batch(items.Length) : null;
            foreach (var job in items) queue.Enqueue(job with { Batch=batch });
            Publish(view);
        }
    }

    public void Browse(string folder)
    {
        if (!TransferPaths.Valid(folder)) throw new IOException("열 수 없는 폴더입니다.");
        Add([new(Op.List,folder)]);
    }

    public void Control(Transport command)
    {
        lock (gate)
        {
            if (view.Busy || queue.Count > 4) throw new IOException("전송이 끝나면 조작할 수 있습니다.");
            Add([new(Op.Control,"",Control:command)]);
        }
    }

    public void Seek(uint milliseconds)
    {
        lock (gate)
        {
            if (!view.Connected) throw new IOException("DSi와 먼저 연결해 주세요.");
            if (view.Busy) throw new IOException("전송이 끝나면 조작할 수 있습니다.");
            if (view.DurationMs == 0) throw new IOException("DSi에서 재생 중인 곡이 없습니다.");
            seekTo = new(Math.Min(milliseconds, Math.Min(view.DurationMs - 1, MaxSeek)), view.Track, view.Artist);
            // Show the requested position until the next status poll.
            Publish(view with { PositionMs = seekTo.Ms });
        }
    }

    public void SetVolume(int decibels)
    {
        lock (gate)
        {
            if (!view.Connected) throw new IOException("DSi와 먼저 연결해 주세요.");
            if (view.Busy) throw new IOException("전송이 끝나면 조작할 수 있습니다.");
            volumeTo = Math.Clamp(decibels, LinkView.Mute, LinkView.Loudest);
            Publish(view with { Volume = volumeTo.Value });
        }
    }

    // Older players reject control 11/12. Step with the relative commands and
    // stop early when the slider has moved on or another request is waiting.
    private async Task Slide(Wire wire, Job job, long id)
    {
        var kind = job.Kind!.Value;
        int target = job.Value;
        Playback? now = null;
        if (job.Seek is { } wanted)
        {
            // The player may have moved to the next song since the slider was
            // drawn. A position on the old song must never reach the new one.
            now = await wire.Info();
            if (now.Duration == 0 || now.Title != wanted.Track || now.Artist != wanted.Artist) return;
            target = (int)Math.Min(wanted.Ms, now.Duration - 1);
        }
        bool? direct;
        lock (gate) direct = view.Direct;
        if (direct != false)
        {
            try
            {
                await wire.Control(kind, target);
                lock (gate) if (generation == id && view.Direct != true) Publish(view with { Direct = true });
                return;
            }
            catch (DeviceError e) when (e.Invalid && direct == null)
            {
                lock (gate) if (generation == id) Publish(view with { Direct = false });
            }
        }
        bool Newer()
        {
            lock (gate) return generation != id || queue.Count > 0 || (kind == Absolute.Seek ? seekTo != null : volumeTo != null);
        }
        now ??= await wire.Info();
        if (kind == Absolute.Volume)
        {
            int current = now.Volume;
            if ((target <= LinkView.Mute) != (current <= LinkView.Mute))
            {
                await wire.Control(Transport.Mute);
                if (target <= LinkView.Mute) return;
                current = (await wire.Info()).Volume;
            }
            for (int i = 0; i < 41 && current != target && !Newer(); i++)
            {
                await wire.Control(target > current ? Transport.Louder : Transport.Quieter);
                current += target > current ? 1 : -1;
            }
            return;
        }
        long steps = (long)Math.Round((target - (long)now.Position) / (double)StepMs);
        // These players end the song when a step passes its last frame, and
        // the song keeps playing while the steps are sent: stay short of it.
        if (steps > 0) steps = Math.Min(steps, Math.Max(0, ((long)now.Duration - now.Position - EndMargin) / StepMs));
        steps = Math.Clamp(steps, -MaxSteps, MaxSteps);
        for (long i = 0; i < Math.Abs(steps) && !Newer(); i++)
            await wire.Control(steps > 0 ? Transport.Ahead10 : Transport.Back10);
    }

    public void ApplyTheme(string id)
    {
        lock (gate)
        {
            if (!view.Connected || view.ThemeId==null) throw new IOException("통합판을 실행한 DSi와 연결해 주세요.");
            if (!Wire.ThemeName(id)) throw new IOException("테마 이름을 확인해 주세요.");
            if (view.Busy || queue.Count>0) throw new IOException("전송이 끝난 뒤 적용해 주세요.");
            Add([new(Op.Theme,id)]);
        }
    }

    public void Send(string[] localFiles,string target, IReadOnlyCollection<string>? photoResults=null)
    {
        if (target != "auto" && !TransferPaths.Roots.Contains(target)) throw new IOException("폴더를 확인해 주세요.");
        var photos = TransferPaths.PhotoStems(localFiles).ToHashSet(StringComparer.OrdinalIgnoreCase);
        if (photoResults!=null)
            foreach (var item in photoResults) photos.Add(Path.ChangeExtension(Path.GetFullPath(item),null)!);
        Add(localFiles.Select(f => {
            string file = Path.GetFullPath(f);
            if (!File.Exists(file)) throw new IOException("PC 파일을 열 수 없습니다.");
            string root = target=="auto" ? TransferPaths.Destination(file,photos) : target;
            return new Job(Op.Put,TransferPaths.Place(root,file),file);
        }));
    }

    public void Tracks(RemoteEntry[] entries, bool play)
    {
        lock (gate)
        {
            if (play && entries.Length!=1) throw new IOException("재생할 곡 하나를 선택해 주세요.");
            Add(entries.Select(e => {
                if (e.Directory || !view.Entries.Contains(e) || !TransferPaths.Playable(e.Name))
                    throw new IOException("현재 폴더의 MP3 또는 FLAC 파일을 선택해 주세요.");
                return new Job(play?Op.Play:Op.Enqueue,TransferPaths.Join(view.Folder,e.Name));
            }));
        }
    }

    public void Receive(RemoteEntry[] entries)
    {
        lock (gate)
        {
            Add(entries.Select(e => {
                if (e.Directory || !view.Entries.Contains(e) || view.Folder.Length == 0)
                    throw new IOException("현재 폴더에서 받을 파일을 선택해 주세요.");
                string path = TransferPaths.Join(view.Folder,e.Name);
                // Notes of different months share names. The inbox then holds a
                // drawer that can be opened like a backup.
                bool drawer = path.StartsWith(TransferPaths.Drawer+"/",StringComparison.OrdinalIgnoreCase);
                return new Job(Op.Get,path,Path.Combine(view.Inbox,drawer ? path.Replace('/',Path.DirectorySeparatorChar) : e.Name),e.Size);
            }));
        }
    }

    public Task<T> Ask<T>(string label, Func<Wire, Func<bool>, Action<long,long,long>, Task<T>> work)
    {
        // The caller goes on elsewhere, never on the thread of the link.
        var done = new TaskCompletionSource<T>(TaskCreationOptions.RunContinuationsAsynchronously);
        Add([new(Op.Hello, label, Drop: () => done.TrySetException(new DeviceError("DSi 연결을 종료했습니다.",true)), Work: async (wire,cancelled,progress) => {
            try { done.TrySetResult(await work(wire,cancelled,progress)); }
            catch (DeviceError e) { done.TrySetException(e); }
            catch (Exception e) { done.TrySetException(new DeviceError(Expected(e) ? Display(e) : e.Message,true)); throw; }
        })]);
        return done.Task;
    }

    public void Cancel()
    {
        lock (gate)
        {
            Clear();
            cancelled++;
            Publish(view with { LastResult=view.Busy?"전송 중단 중":"대기열을 비웠습니다." });
        }
    }

    private async Task Session(Wire wire,long id,CancellationToken stop)
    {
        var clock = Stopwatch.StartNew();
        long statusAt = 0;
        bool refresh = false;
        while (!stop.IsCancellationRequested)
        {
            // Between two requests, also between two files, never inside one.
            if (guest is { Due: true } song) await song.Turn(wire.Song);
            long ticket;
            Job? job;
            lock (gate)
            {
                if (generation != id) return;
                ticket = cancelled;
                job = null;
                if (!view.Busy && volumeTo is int db)
                {
                    volumeTo = null;
                    job = new Job(Op.Control, "", Value: db, Kind: Absolute.Volume);
                }
                else if (!view.Busy && seekTo is { } seek)
                {
                    seekTo = null;
                    job = new Job(Op.Control, "", Value: (int)seek.Ms, Kind: Absolute.Seek, Seek: seek);
                }
                else queue.TryDequeue(out job);
                if (job != null)
                {
                    bool data = job.Op is Op.Get or Op.Put || job.Work != null && job.Path.Length > 0;
                    Publish(view with { Busy=data, Listing=job.Op==Op.List, Transfer=data ?
                        (job.Work!=null?"":job.Op==Op.Get?"받기  ":"보내기  ")+job.Path : "", Completed=0,Total=0,BytesPerSecond=0 });
                }
            }
            if (job == null)
            {
                if (clock.ElapsedMilliseconds < statusAt)
                {
                    if (guest is not { Due: true }) await Task.Delay(60,stop);
                    continue;
                }
                var now = await wire.Info();
                string state = now.State switch { 1=>"재생",2=>"일시 정지",_=>"정지" };
                string repeat = now.Repeat switch { 1=>" · 전체 반복", 2=>" · 한 곡 반복", _=>"" };
                string volume = now.Volume <= -41 ? "음소거" : $"{now.Volume} dB";
                lock (gate) if (generation == id)
                {
                    // A slider value that arrived during this poll is newer than its answer,
                    // but only while the same song plays.
                    if (seekTo != null && (now.Duration == 0 || now.Title != seekTo.Track || now.Artist != seekTo.Artist))
                        seekTo = null;
                    Publish(view with { Track=now.Title, Artist=now.Artist,
                        Playback=$"{state} · {volume}{repeat}{(now.Shuffle?" · 셔플":"")}",
                        PositionMs=seekTo?.Ms ?? now.Position, DurationMs=now.Duration, PlayState=now.State,
                        Repeat=now.Repeat, Shuffle=now.Shuffle, Volume=volumeTo ?? now.Volume });
                }
                statusAt = clock.ElapsedMilliseconds+750;
                continue;
            }
            long last = -1000;
            void Progress(long done, long total,long speed)
            {
                long time = clock.ElapsedMilliseconds;
                if (done != 0 && done != total && time-last < 120) return;
                last = time;
                lock (gate) if (generation == id)
                    Publish(view with { Completed=done,Total=total, BytesPerSecond=speed });
            }
            bool Cancelled() { lock (gate) return ticket != cancelled || generation != id; }
            string message = "";
            DeviceError? error=null;
            try
            {
                if (job.Work != null) await job.Work(wire,Cancelled,Progress);
                else switch (job.Op)
                {
                    case Op.List:
                        var entries = await wire.List(job.Path);
                        lock (gate) if (generation == id)
                            Publish(view with {Folder=job.Path,Entries=entries});
                        break;
                    case Op.Control:
                        if (job.Kind != null) await Slide(wire, job, id);
                        else await wire.Control(job.Control);
                        break;
                    case Op.Theme:
                        var applied = await wire.Theme(job.Path);
                        lock (gate) if (generation == id) Publish(view with { ThemeId=applied });
                        message="DSi 테마 적용  ·  "+applied;
                        break;
                    case Op.Play:
                    case Op.Enqueue:
                        await wire.Track(job.Op,job.Path);
                        message=(job.Op==Op.Play?"DSi에서 재생  ·  ":"대기열에 추가  ·  ")+job.Path;
                        break;
                    case Op.Put:
                        await wire.Send(job.File,job.Path,Cancelled,Progress);
                        message = "보내기 완료  ·  "+job.Path;
                        refresh=true;
                        break;
                    case Op.Get:
                        Wire.Local(() => Directory.CreateDirectory(Path.GetDirectoryName(job.File)!));
                        await wire.Receive(job.Path,job.File,job.Size,Cancelled,Progress);
                        message = "받기 완료  ·  "+job.Path;
                        break;
                }
            }
            catch (DeviceError e)
            {
                error=e;
                // Whoever asked for the work says what went wrong.
                if (job.Work == null) message = e.Message + (job.Path.Length>0?"  ·  "+job.Path:"");
            }
            lock (gate) if (generation == id)
            {
                if (error?.CancelQueue==true)
                {
                    Clear();
                    cancelled++;
                }
                if (job.Batch is { } batch && ticket==cancelled)
                {
                    batch.Done++;
                    if (error!=null && ++batch.Failed==1) batch.FirstError=message;
                    if (batch.Done==batch.Count)
                    {
                        message=$"{batch.Done-batch.Failed}건 완료";
                        if (batch.Failed>0) message+=$" · {batch.Failed}건 실패 · {batch.FirstError}";
                    }
                }
                if (refresh && queue.Count==0)
                {
                    refresh=false;
                    queue.Enqueue(new(Op.List,view.Folder));
                }
                Publish(view with { Busy=false,Listing=false,Transfer="",LastResult=message==""?view.LastResult:message });
            }
            if (job.Work == null) statusAt=0;
        }
    }
}
