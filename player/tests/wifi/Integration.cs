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
        link.Control(Transport.Next);
        await Until(link,v=>v.PositionMs==3000,"still connected after cancel");
        Console.WriteLine($"PASS 10 controls, {names.Length} bidirectional files, {lengths.Sum()} bytes each way, duplicates, cancel");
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
        Check(args.Length==2 && Path.GetFileName(args[0]).StartsWith("test-"),"test directory");
        Directory.SetCurrentDirectory(args[0]);
        Check(!Directory.EnumerateFileSystemEntries(".").Any(),"only empty test roots");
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
