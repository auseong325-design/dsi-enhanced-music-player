using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography;

namespace DsiMusic.Wifi;

internal static partial class TestLink
{
    private static void Check(bool condition, string message)
    {
        if (!condition) throw new InvalidOperationException(message);
    }

    private static void Card(string name)
    {
        Directory.CreateDirectory(Path.Combine(name,"roms"));
        Directory.CreateDirectory(Path.Combine(name,"_dsimusic"));
        File.WriteAllBytes(Path.Combine(name,"roms","dsi_music_wifi.nds"), "fixture"u8.ToArray());
    }

    private static async Task Until(DeviceLink link, Func<LinkView,bool> predicate, string goal)
    {
        var watch = Stopwatch.StartNew();
        while (!predicate(link.View))
        {
            if (watch.Elapsed > TimeSpan.FromSeconds(25))
                throw new TimeoutException($"{goal} · {link.View.State} / {link.View.LastResult}");
            await Task.Delay(25);
        }
    }

    private static async Task Relay(Stream from, Stream to)
    {
        try { await from.CopyToAsync(to); }
        catch (IOException) { }
        catch (ObjectDisposedException) { }
        finally { to.Close(); }
    }

    private static async Task Run(string executable,string card,DeviceLink link, Func<Task>? exercise, int expected)
    {
        var start = new ProcessStartInfo("wsl.exe"){
            CreateNoWindow=true,UseShellExecute=false,RedirectStandardInput=true,
            RedirectStandardOutput=true,RedirectStandardError=true
        };
        foreach (string arg in new[]{"-d","Ubuntu","--exec",executable,card+"/"}) start.ArgumentList.Add(arg);
        using var tcp = new TcpClient();
        await tcp.ConnectAsync(IPAddress.Loopback,Identity.Port);
        tcp.NoDelay=true;
        using var client = Process.Start(start)!;
        var stderr = client.StandardError.ReadToEndAsync();
        var device = Relay(client.StandardOutput.BaseStream,tcp.GetStream());
        var pc = Relay(tcp.GetStream(),client.StandardInput.BaseStream);
        try
        {
            if (exercise != null)
            {
                await Until(link,v => v.Connected && v.Track == "바다의 노래","TLS and UTF-8");
                await exercise();
                link.Stop();
            }
            await client.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(25));
        }
        finally
        {
            tcp.Close();
            if (!client.HasExited) client.Kill(entireProcessTree:true);
            await Task.WhenAll(device,pc).WaitAsync(TimeSpan.FromSeconds(8));
            string trace = await stderr;
            Console.WriteLine($"Client {client.ExitCode}: {trace.Trim()}");
        }
        Check(client.ExitCode==expected && !link.View.Connected,"Unexpected TLS termination");
    }

    private static async Task RoundTrip(DeviceLink link)
    {
        for (byte i=1;i<=10;++i)
        {
            link.Control((Transport)i);
            await Until(link,v => v.PositionMs==i*1000,$"command {i}");
        }
        Check(link.View.Artist=="DSi 테스트" && link.View.DurationMs==123456,"metadata");
        // Absolute position and volume (controls 11 and 12). The client reports
        // the seek, or 12000 + |dB| after a volume, as the position.
        link.Seek(42000);
        await Until(link,v => v.PositionMs==42000 && v.Direct==true,"absolute seek");
        link.SetVolume(-12);
        await Until(link,v => v.Volume==-12 && v.PositionMs==12012,"absolute volume");
        link.SetVolume(-99);
        await Until(link,v => v.Volume==LinkView.Mute && v.PositionMs==12041,"absolute mute");
        link.SetVolume(0);
        await Until(link,v => v.Volume==0 && v.PositionMs==12000,"absolute loudest");
        // The view shows a seek at once; two status polls later it must still hold.
        link.Seek(uint.MaxValue);
        await Task.Delay(1700);
        Check(link.View.PositionMs==123455,$"seek clamped to the song {link.View.PositionMs}");
        string[] names=["별빛 01.mp3","page.txt","image.jpg","zero.bin","book.epub","film.mp4"];
        int[] lengths=[1048713,1,15872,0,15873,2*15872];
        string[] folders=["music","documents","photo","inbox","books","video"];
        var files=new List<string>();
        for(int i=0;i<names.Length;i++)
        {
            string path=Path.Combine("send",names[i]);
            File.WriteAllBytes(path,RandomNumberGenerator.GetBytes(lengths[i]));
            files.Add(path);
        }
        link.Send(files.ToArray(),"auto");
        await Until(link,v => !v.Busy && v.Pending==0 && v.Entries.Count==6,"upload batch and root refresh");
        for(int i=0;i<names.Length;i++)
        {
            string remote=Path.Combine("card",folders[i],names[i]);
            Check(File.ReadAllBytes(files[i]).SequenceEqual(File.ReadAllBytes(remote)),"upload mismatch");
            link.Browse(folders[i]);
            await Until(link,v=>v.Folder==folders[i],"browse");
            var entry=link.View.Entries.Single(e=>e.Name==names[i]);
            Check(entry.Size==lengths[i] && !entry.Directory,"file metadata");
            link.Receive([entry]);
            string output=Path.Combine("inbox",names[i]);
            await Until(link,v=>!v.Busy && v.Pending==0 && File.Exists(output),"receive");
            Check(File.ReadAllBytes(files[i]).SequenceEqual(File.ReadAllBytes(output)),"download mismatch");
        }
        link.Send([files[0]],"music");
        await Until(link,v=>v.LastResult.Contains("DSi에 같은 이름"),"refuse card overwrite");
        link.Receive([link.View.Entries.Single(e=>e.Name==names[^1])]);
        await Until(link,v=>v.LastResult.Contains("저장 폴더에 같은 이름"),"refuse PC overwrite");
        // A per-file error must survive the following successes and the listing refresh.
        string fresh=Path.Combine("send","fresh.txt");
        File.WriteAllText(fresh,"새 파일");
        link.Browse("documents");
        await Until(link,v=>v.Folder=="documents","return to documents");
        link.Send([files[1],fresh],"documents");
        await Until(link,v=>v.LastResult.Contains("1건 완료 · 1건 실패") && v.Entries.Any(e=>e.Name=="fresh.txt"),
                    "mixed batch result and listing refresh");
        using (File.Open(fresh,FileMode.Open,FileAccess.ReadWrite,FileShare.None))
        {
            link.Send([fresh],"inbox");
            await Until(link,v=>v.LastResult.StartsWith("PC 파일 오류") && v.Connected,"local file locked");
        }
        Check(!File.Exists("card/inbox/fresh.txt"),"locked file transferred");
        Console.WriteLine("PASS mixed batch, refresh and PC file lock recovery");
        string interrupt=Path.Combine("send","interrupt.bin");
        File.WriteAllBytes(interrupt,new byte[4*1024*1024]);
        bool stopped=false;
        void CancelFirst(LinkView v)
        {
            if(!stopped && v.Busy && v.Total>0 && v.Completed==0) { stopped=true; link.Cancel(); }
        }
        link.Changed+=CancelFirst;
        link.Send([interrupt,fresh],"inbox");
        await Until(link,v=>stopped && !v.Busy && v.LastResult.Contains("취소"),"cancel");
        link.Changed-=CancelFirst;
        Check(!File.Exists("card/inbox/interrupt.bin") && !File.Exists("card/inbox/fresh.txt") &&
              !Directory.EnumerateFiles("card","*.part",SearchOption.AllDirectories).Any(),"cancel cleanup");
        await Drawer(link);
        link.Control(Transport.Next);
        await Until(link,v=>v.PositionMs==3000,"still connected after cancel");
        // A slider moved on one song must not seek the next one. The seek is
        // made while "Next" is on its way, before any status shows the new song.
        link.Control(Transport.Toggle);
        await Until(link,v=>v.PositionMs==1000 && v.Track=="바다의 노래","first song again");
        bool queued=false, late=false;
        void SeekLate(LinkView v)
        {
            // Pending drops to 0 when the session takes "Next" from the queue.
            if (v.Pending>0) queued=true;
            else if (queued && !late) { late=true; link.Seek(50000); }
        }
        link.Changed+=SeekLate;
        link.Control(Transport.Next);
        await Until(link,v=>late && v.Track=="다음 노래" && v.PositionMs==3000,"next song");
        link.Changed-=SeekLate;
        await Task.Delay(1700);
        Check(link.View.Track=="다음 노래" && link.View.PositionMs==3000,
              $"a seek for the previous song reached the next one: {link.View.Track} {link.View.PositionMs}");
        Console.WriteLine("PASS stale seek dropped after a song change");
        Console.WriteLine($"PASS 10 controls, {names.Length} bidirectional files, {lengths.Sum()} bytes each way, duplicates, cancel");
    }

    // The console's notes both ways: each file in its own month, nothing over
    // an existing one, nothing into the bin.
    private static async Task Drawer(DeviceLink link)
    {
        string backup=Path.GetFullPath("pc/Drawer 2026-12-23 2130"), loose=Path.GetFullPath("pc/loose");
        (string File,string Remote)[] sent=[
            (backup+"/2026-12/1223-2114.txt","2026-12/1223-2114.txt"), (backup+"/2026-11/1223-2114.txt","2026-11/1223-2114.txt"),
            (backup+"/2026-12/month.ini","2026-12/month.ini"), (backup+"/undated/바다 그림.png","undated/바다 그림.png"),
            (backup+"/Stickers/stamp-001.png","Stickers/stamp-001.png"), (backup+"/Mixtapes/민지에게.m3u8","Mixtapes/민지에게.m3u8"),
            (backup+"/GIF/20261223-211455.gif","GIF/20261223-211455.gif"), (backup+"/Todo.txt","Todo.txt")];
        foreach (var (file,_) in sent)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(file)!);
            File.WriteAllBytes(file,RandomNumberGenerator.GetBytes(40000));
        }
        // The files of a backup find their place alone.
        link.Send(sent.Select(f=>f.File).ToArray(),"auto");
        await Until(link,v=>!v.Busy && v.Pending==0 && v.LastResult.StartsWith("8건 완료"),"send notes");
        foreach (var (file,remote) in sent)
            Check(File.ReadAllBytes(file).SequenceEqual(File.ReadAllBytes("card/Drawer/"+remote)),"note differs "+remote);
        Check(Directory.GetFiles("card/Drawer","*",SearchOption.AllDirectories).Length==sent.Length,"notes in other places");
        // Other files go to the drawer when it is chosen.
        Directory.CreateDirectory(loose);
        foreach (string name in new[]{"메모.txt","tape.m3u8"}) File.WriteAllText(Path.Combine(loose,name),name);
        link.Send([Path.Combine(loose,"메모.txt"),Path.Combine(loose,"tape.m3u8")],TransferPaths.Drawer);
        await Until(link,v=>!v.Busy && v.Pending==0 && File.Exists("card/Drawer/undated/메모.txt") && File.Exists("card/Drawer/Mixtapes/tape.m3u8"),"loose notes");
        // Never over a note.
        File.WriteAllText(sent[0].File,"changed");
        link.Send([sent[0].File],TransferPaths.Drawer);
        await Until(link,v=>!v.Busy && v.LastResult.Contains("DSi에 같은 이름"),"refuse to replace a note");
        Check(File.ReadAllBytes("card/Drawer/2026-12/1223-2114.txt").Length==40000,"note replaced");
        // The bin can be read, but nothing goes in.
        Directory.CreateDirectory("card/Drawer/Trash");
        File.WriteAllText("card/Drawer/Trash/old.txt","버린 글");
        foreach (string folder in new[]{"2026-12","2026-11","Trash"})
        {
            link.Browse("Drawer/"+folder);
            await Until(link,v=>v.Folder=="Drawer/"+folder && !v.Listing,"browse "+folder);
            link.Receive(link.View.Entries.ToArray());
            await Until(link,v=>!v.Busy && v.Pending==0 && link.View.Entries.All(e=>File.Exists(Path.Combine("inbox","Drawer",folder,e.Name))),"receive "+folder);
        }
        foreach (string file in new[]{"2026-12/1223-2114.txt","2026-12/month.ini","2026-11/1223-2114.txt","Trash/old.txt"})
            Check(File.ReadAllBytes("card/Drawer/"+file).SequenceEqual(File.ReadAllBytes("inbox/Drawer/"+file)),"received note differs "+file);
        Check(!Directory.EnumerateFiles(".","*.part",SearchOption.AllDirectories).Any(),"parts left");
        Console.WriteLine($"PASS drawer: {sent.Length+2} files to their folders, months received apart, no note replaced, bin only read");
        link.Browse("");
        await Until(link,v=>v.Folder=="" && v.Entries.Any(e=>e.Name=="Drawer"),"drawer in the root");
    }

    private static void DrawerPaths()
    {
        foreach (string good in new[]{"music/a.mp3","inbox/x","Drawer/2026-12/1223-2114.txt","drawer/2026-12/month.ini","Drawer/undated/메모.txt",
                 "Drawer/STICKERS/a.png","Drawer/Mixtapes/민지에게.m3u8","Drawer/GIF/a.gif","Drawer/Todo.txt","Drawer/days.txt"})
            Check(TransferPaths.Writable(good),"refused "+good);
        foreach (string bad in new[]{"","music","music/a/b.mp3","Drawer","Drawer/a.txt","Drawer/2026-12","Drawer/Trash","Drawer/month.ini","Drawer/Trash/a.txt","Drawer/trash/a.txt",
                 "Drawer/Other/a.txt","Drawer/2026-1/a.txt","Drawer/2026-1a/a.txt","Drawer/2026_12/a.txt","Drawer/2026-12/sub/a.txt","Drawer/2026-12/../Trash/a.txt","Drawer/../music/a.mp3",
                 "Drawer/2026-12/","Drawer//a.txt","Drawer/2026-12/a.txt.dsnew","Drawer/2026-12/a.DSOLD","Drawer/2026-12/con.txt","Drawer/２０２６-12/a.txt","Drawer/2026-12/a\\b","photo/GIF/a.gif"})
            Check(!TransferPaths.Writable(bad),"accepted "+bad);
        string at=Path.GetFullPath("x");
        foreach (var (file,remote) in new[]{("Drawer/2026-12/a.txt","Drawer/2026-12/a.txt"),("copy/gif/a.gif","Drawer/GIF/a.gif"),("a.txt","Drawer/undated/a.txt"),("Trash/a.txt","Drawer/undated/a.txt"),
                 ("a.m3u8","Drawer/Mixtapes/a.m3u8"),("photos/a.png","Drawer/undated/a.png"),("Drawer/Todo.txt","Drawer/Todo.txt"),("2026-12/month.ini","Drawer/2026-12/month.ini")})
            Check(TransferPaths.Place(TransferPaths.Drawer,Path.Combine(at,file))==remote,"place of "+file);
        foreach (string file in new[]{"month.ini","Trash/month.ini",new string('가',30)+".txt","2026-12/a.dsnew"})
            try { TransferPaths.Place(TransferPaths.Drawer,Path.Combine(at,file)); throw new Exception("placed "+file); }
            catch (IOException) { }
        HashSet<string> none=[];
        foreach (var (file,root) in new[]{("Drawer/2026-12/a.txt","Drawer"),("Drawer 2026-12-23 2130/Stickers/a.png","Drawer"),("Drawer/Days.txt","Drawer"),("Drawer/a.txt","documents"),
                 ("Drawer/Trash/a.txt","documents"),("2026-12/a.png","photo"),("Drawers/2026-12/a.txt","documents"),("a.hwp","documents"),("a.HWT","documents"),("a.pptx","documents"),
                 ("a.pptm","documents"),("a.ppsx","documents"),("a.xlsx","documents"),("a.xlsm","documents")})
            Check(TransferPaths.Destination(Path.Combine(at,file),none)==root,"destination of "+file);
        Console.WriteLine("PASS places in the drawer and new document types");
    }

    // A 0.53.0-dev.2 player, built from that release's link sources. It answers
    // controls 11 and 12 with "invalid" on the same session; the PC then steps
    // with the relative commands. The poll text ("-20 dB") comes from the
    // player alone, unlike the position and volume a slider shows at once.
    private static async Task Legacy(DeviceLink link)
    {
        await Until(link,v => v.PositionMs==7000 && v.Volume==-3 && v.Direct==null,"legacy status");
        link.Seek(65000);
        await Until(link,v => v.Direct==false && v.PositionMs==67000,"relative seek forward");
        Check(link.View.Connected && link.View.LastResult=="","refused command must stay silent "+link.View.LastResult);
        link.Seek(20000);
        await Until(link,v => v.PositionMs==17000,"relative seek back");
        // The old player ends the song when a 10 s step passes the last frame.
        link.Seek(uint.MaxValue);
        await Until(link,v => v.PositionMs==117000,"seek to the end stops before the last step");
        link.Seek(uint.MaxValue);
        await Task.Delay(1700);
        Check(link.View.PositionMs==117000 && link.View.PlayState==1,
              $"seek to the end skipped the song {link.View.PositionMs} state {link.View.PlayState}");
        link.SetVolume(-20);
        await Until(link,v => v.Playback.Contains("-20 dB"),"relative volume down");
        link.SetVolume(-99);
        await Until(link,v => v.Playback.Contains("음소거") && v.Volume==LinkView.Mute,"mute by toggle");
        link.SetVolume(-10);
        await Until(link,v => v.Playback.Contains("-10 dB"),"unmute, then step up");
        // Only the newest slider value counts.
        link.SetVolume(-30);
        link.SetVolume(-36);
        link.SetVolume(0);
        await Until(link,v => v.Playback.Contains(" 0 dB") && v.Volume==0,"latest volume wins");
        Check(link.View.Direct==false && link.View.Connected && link.View.LastResult=="","legacy session "+link.View.LastResult);
        // The refusals left the session usable: transport, files and listing.
        link.Control(Transport.Back10);
        await Until(link,v => v.PositionMs==107000,"relative control after refusals");
        string file=Path.Combine("send","legacy.mp3");
        File.WriteAllBytes(file,RandomNumberGenerator.GetBytes(3*15872+5));
        link.Send([file],"music");
        await Until(link,v => !v.Busy && v.Pending==0 && v.Entries.Any(e => e.Name=="music"),"upload to a legacy player");
        Check(File.ReadAllBytes(file).SequenceEqual(File.ReadAllBytes("card/music/legacy.mp3")),"legacy upload mismatch");
        link.Browse("music");
        await Until(link,v => v.Folder=="music" && v.Entries.Count==1,"legacy listing");
        link.Receive([link.View.Entries[0]]);
        await Until(link,v => !v.Busy && v.Pending==0 && File.Exists("inbox/legacy.mp3"),"download from a legacy player");
        Check(File.ReadAllBytes(file).SequenceEqual(File.ReadAllBytes("inbox/legacy.mp3")),"legacy download mismatch");
        link.Seek(30000);
        await Until(link,v => v.PositionMs==27000,"relative seek after a transfer");
        Console.WriteLine("PASS 0.53.0-dev.2 player: absolute commands refused in-band, relative seek and volume, mute, end of song, files");
    }

    [STAThread]
    private static void Main(string[] args)
    {
        Console.OutputEncoding=System.Text.Encoding.UTF8;
        if (args.Length==2 && args[1]=="--form")
        {
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
            ApplicationConfiguration.Initialize();
            FormSmoke(args[0]);
            string report=File.ReadAllText(Path.Combine(args[0],"form-smoke.txt"));
            Check(report.TrimEnd().EndsWith("OK"),report);
            Console.WriteLine("PASS offscreen Windows form scenarios");
            return;
        }
        RunSuite(args).GetAwaiter().GetResult();
    }

    private static async Task RunSuite(string[] args)
    {
        if (args.Length==3 && args[2] is "--radio" or "--manual")
        {
            await VirtualDsi(args[0],args[1],args[2]=="--manual");
            return;
        }
        bool legacy=args.Length==3 && args[2]=="--legacy";
        Check((args.Length==2 || legacy) && Path.GetFileName(args[0]).StartsWith("test-"),"test directory");
        Directory.SetCurrentDirectory(args[0]);
        Check(!Directory.EnumerateFileSystemEntries(".").Any(),"only empty test roots");
        if (legacy)
        {
            Directory.CreateDirectory("send");
            Directory.CreateDirectory("inbox");
            Card("card");
            using var paired=Identity.Pair(Path.GetFullPath("key/pc.dat"),"card",true);
            using var old=new DeviceLink(Path.GetFullPath("key/pc.dat"),Path.GetFullPath("inbox"));
            old.ListenForTest();
            File.WriteAllBytes("beacon.bin",paired.Beacon(IPAddress.Parse("192.168.137.1")));
            await Run(args[1],"card",old,()=>Legacy(old),5);
            await old.Service!;
            return;
        }
        foreach(var bad in new[]{"_pico","music/../secret","music/a\\b","books/D:evil","music/AUX.dat","music/.hidden","photo/a. "})
            Check(!TransferPaths.Valid(bad),"path "+bad);
        var nic=new Adapter("LAN", IPAddress.Parse("192.168.137.1"),IPAddress.Parse("255.255.255.0"));
        Check(PrivateLan.Allows(nic,IPAddress.Parse("192.168.137.30")),"LAN");
        foreach(var other in new[]{"192.168.137.1","192.168.137.0","192.168.137.255","192.168.138.1","1.2.3.4","127.0.0.1"})
            Check(!PrivateLan.Allows(nic,IPAddress.Parse(other)),"not LAN");
        var stems=TransferPaths.PhotoStems(["사진.HEIC", "책.pdf"]).ToHashSet(StringComparer.OrdinalIgnoreCase);
        Check(TransferPaths.Destination("사진.dspg",stems)=="photo" && TransferPaths.Destination("책.dspg",stems)=="books" &&
              TransferPaths.Classify("글.HWPX")=="documents" && TransferPaths.Classify("녹화.M2TS")=="video" &&
              TransferPaths.Classify("가사.LRC")=="music","media and matching page sidecars");
        Console.WriteLine("PASS LAN scope, path policy and media classification");
        DrawerPaths();
        Directory.CreateDirectory("send");
        Directory.CreateDirectory("inbox");
        Card("card");
        Card("other");
        Card("wrong");
        string keys=Path.GetFullPath("key/pc.dat");
        string seed="card/_dsimusic/wifi/random.dat";
        try { using var missing=Identity.Pair(keys,"card",true,checkOnly:true); throw new Exception("empty card accepted"); }
        catch(IOException) { }
        Check(!File.Exists(keys) && !Directory.Exists("card/_dsimusic/wifi"),"verification wrote data");
        using var a=Identity.Pair(keys,"card",true);
        using var readOnlyCheck=Identity.Pair(keys,"card",true,checkOnly:true);
        var original=File.ReadAllBytes(seed);
        using(var check=Identity.Pair(keys,"card",true))
            Check(File.ReadAllBytes(seed).SequenceEqual(original),"pair twice");
        using var b=Identity.Pair(Path.GetFullPath("key/other.dat"),"other",true);
        using var c=Identity.Pair(keys,"wrong",true);
        try { using var bad=Identity.Pair(keys,"other",true); throw new Exception("pair overwritten"); }
        catch(IOException) { }
        using var link=new DeviceLink(keys,Path.GetFullPath("inbox"));
        link.ListenForTest();
        File.WriteAllBytes("beacon.bin",b.Beacon(nic.Address));
        await Run(args[1],"other",link,null,3);
        // Same PC certificate but a different client token must fail inside TLS.
        string wrong="wrong/_dsimusic/wifi/pairing.dat";
        byte[] data=File.ReadAllBytes(wrong);
        b.Token.CopyTo(data,4);
        SHA256.HashData(data.AsSpan(0,data.Length-32),data.AsSpan(data.Length-32));
        File.WriteAllBytes(wrong,data);
        await Run(args[1],"wrong",link,null,4);
        Console.WriteLine("PASS reject unpaired PC and unpaired card");
        File.WriteAllBytes("beacon.bin",a.Beacon(nic.Address));
        await Run(args[1],"card",link,()=>RoundTrip(link),5);
        Check(!File.ReadAllBytes(seed).SequenceEqual(original),"seed must advance");
        await link.Service!;
        Console.WriteLine("PASS card seed advanced, PC server stopped");
    }
}
