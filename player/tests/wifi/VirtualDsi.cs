using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Text;

namespace DsiMusic.Wifi;

internal static partial class TestLink
{
    private static void ScanAudio(int stopFrame)
    {
        // Each frame during discovery and address entry should contain the
        // synthetic song on both channels. Exclude the later explicit pause.
        var frames=File.ReadAllLines("frames.txt").Select(int.Parse).ToArray();
        using var samples = new BinaryReader(File.OpenRead("out.s16"));
        samples.BaseStream.Position=4L*frames[159];
        for (int i=160; i<stopFrame; ++i)
        {
            int l=0,r=0;
            for (int j=frames[i-1]; j<frames[i]; ++j)
            {
                l=Math.Max(l,Math.Abs((int)samples.ReadInt16()));
                r=Math.Max(r,Math.Abs((int)samples.ReadInt16()));
            }
            Check(l>100 && r>100,$"missing audio frame {i}");
        }
        Console.WriteLine($"PASS stereo signal while connecting ({stopFrame-160} frames)");
    }

    private static async Task VirtualDsi(string work,string executable,bool manual)
    {
        Check(Path.GetFileName(work).StartsWith("test-"),"test directory");
        Directory.SetCurrentDirectory(work);
        Check(Directory.EnumerateFileSystemEntries(".").Count()==4 && File.Exists("choice.mp3") &&
              File.Exists("dsi_music.nds") && File.Exists("A.mp3"),"expected new simulator folder");
        Card("sd");
        File.Move("sd/roms/dsi_music_wifi.nds","sd/roms/dsi_music.nds");
        var themes=Directory.GetDirectories("themes").Select(Path.GetFileName)
            .OfType<string>().Order(StringComparer.Ordinal).ToArray();
        Check(themes.Length==14 && themes.Contains("crystal"),"expected 14 original themes");
        Directory.Move("themes","sd/_dsimusic/themes");
        string keys=Path.GetFullPath("key/pc.dat");
        using var key=Identity.Pair(keys,"sd",true);
        if (manual) File.WriteAllText("manual","second AP, no beacon, A during first upload");
        else File.WriteAllBytes("sd/_dsimusic/wifi/beacon.bin",key.Beacon(IPAddress.Parse("192.168.137.1")));
        byte[] seed=File.ReadAllBytes("sd/_dsimusic/wifi/random.dat");
        File.Delete("sd/roms/dsi_music.nds");
        Directory.Delete("sd/roms");
        File.Move("A.mp3","sd/A.mp3");
        using (var sequence=new StreamWriter("sequence.txt",false,new UTF8Encoding(false)))
        {
            for (int i=0;i<4300;i++)
            {
                int keypress=i switch {
                    >=120 and <125 or >=275 and <280 => 1,
                    >=170 and <175 => 1024, >=220 and <225 => 2048, _=>0 };
                if (manual && i>=600)
                {
                    // Choose the weaker of the two eligible networks, Y for
                    // manual entry, reject our own .2, go back to .1 and join.
                    keypress=i switch {
                        >=620 and <625 => 16, >=662 and <667 => 1, >=725 and <730 => 2048,
                        >=770 and <775 => 64, >=810 and <815 => 1, >=850 and <855 => 128,
                        >=895 and <900 => 1, _=>0 };
                }
                sequence.WriteLine($"{keypress} 0 -1 -1 0");
            }
        }
        using var link=new DeviceLink(keys,Path.GetFullPath("downloads"));
        link.ListenForTest();
        using var tcp=new TcpClient { NoDelay=true };
        await tcp.ConnectAsync(IPAddress.Loopback,Identity.Port);
        var start=new ProcessStartInfo("wsl.exe"){
            CreateNoWindow=true,UseShellExecute=false,RedirectStandardInput=true,
            RedirectStandardOutput=true,RedirectStandardError=true
        };
        foreach(string arg in new[]{"-d","Ubuntu","--exec",executable,"slot"}) start.ArgumentList.Add(arg);
        using var device=Process.Start(start)!;
        var log=device.StandardError.ReadToEndAsync();
        var down=Relay(tcp.GetStream(),device.StandardInput.BaseStream);
        var up=Relay(device.StandardOutput.BaseStream,tcp.GetStream());
        string name="실험 01.txt";
        byte[] bytes=RandomNumberGenerator.GetBytes(131137);
        File.WriteAllBytes(name,bytes);
        try
        {
            await Until(link,v=>v.Connected && v.Track=="DSi Link","ARM9 handshake and current song");
            var now=link.View;
            Console.WriteLine($"Live ARM9 metadata: {now.Track} / {now.Artist} · {now.Playback} · {now.PositionMs} ms");
            Check(now.Artist=="ARM9" && now.Playback.StartsWith("재생"),"music playing");
            Check(now.ThemeId=="crystal","read actual active theme");
            link.Control(Transport.Toggle);
            await Until(link,v=>v.Playback.StartsWith("일시 정지"),"pause");
            if (manual)
            {
                File.WriteAllBytes("stop.bin",new byte[1024*1024]);
                File.WriteAllText("queued.bin","must not arrive");
                link.Send(["stop.bin","queued.bin"],"inbox");
                await Until(link,v=>!v.Busy && v.Pending==0 && v.LastResult.StartsWith("DSi에서 전송을 취소"),"A cancel on console");
                Check(link.View.Playback.StartsWith("일시 정지"),"cancel must preserve pause");
                Console.WriteLine("PASS AP chooser, manual LAN address and DSi-side batch cancellation");
            }
            var previous=link.View.PositionMs;
            link.Control(Transport.Ahead10);
            await Until(link,v=>v.PositionMs>previous+8000,"seek");
            link.Control(Transport.Toggle);
            await Until(link,v=>v.Playback.StartsWith("재생"),"resume");
            link.Send([name],"auto");
            await Until(link,v=>!v.Busy && v.Entries.Any(e=>e.Name=="documents"),"upload to FAT");
            link.Browse("documents");
            await Until(link,v=>v.Folder=="documents" && v.Entries.Any(e=>e.Name==name),"list FAT");
            var item=link.View.Entries.Single();
            Check(item.Size==bytes.Length,"FAT size");
            link.Receive([item]);
            string output=Path.Combine("downloads",name);
            await Until(link,v=>!v.Busy && v.LastResult.StartsWith("받기 완료"),"download from FAT");
            Check(File.ReadAllBytes(output).SequenceEqual(bytes),"ARM9 download changed bytes");
            link.Control(Transport.Shuffle);
            await Until(link,v=>v.Playback.Contains("셔플") && v.Playback.StartsWith("재생"),"player recovery");
            Console.WriteLine("PASS DSi TLS, transport, FAT round-trip, playback resumed");
            link.Send(["choice.mp3"],"auto");
            await Until(link,v=>!v.Busy && v.Pending==0 && v.LastResult.EndsWith("choice.mp3"),"send new song");
            link.Browse("music");
            await Until(link,v=>v.Folder=="music" && v.Entries.Count==1,"read music");
            var song=link.View.Entries.Single();
            link.Tracks([song],false);
            await Until(link,v=>v.LastResult.StartsWith("대기열에 추가"),"enqueue");
            link.Tracks([song],true);
            await Until(link,v=>v.Track=="PC Selection" && v.Artist=="Link","play from remote browser");
            Console.WriteLine("PASS ARM9 accepted and decoded a PC-selected MP3");
            foreach (var id in themes.Where(key=>key!="lagoon").Append("lagoon"))
            {
                link.ApplyTheme(id);
                await Until(link,v=>v.ThemeId==id && v.LastResult=="DSi 테마 적용  ·  "+id,"theme "+id);
            }
            link.ApplyTheme("absent");
            await Until(link,v=>v.LastResult.Contains("테마를 열지 못했습니다"),"absent theme rejected");
            Check(link.View.ThemeId=="lagoon","failed theme preserved");
            Console.WriteLine("PASS ARM9 switched all 14 skins and preserved the last one on rejection");
        }
        finally
        {
            link.Stop();
            await link.Service!;
            try { await device.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(25)); }
            catch (TimeoutException) { device.Kill(entireProcessTree:true); }
            tcp.Close();
            await Task.WhenAll(down,up).WaitAsync(TimeSpan.FromSeconds(8));
            var trace=await log;
            File.WriteAllText("emulator.log",trace);
            foreach (string line in trace.Split('\n'))
            {
                if (line.Contains("TLS bytes")) Console.WriteLine(line);
                // This core also emits len=0 after completing a sector and resetting its counter.
                if (line.Contains("incomplete SD write")) Check(line.TrimEnd().EndsWith("len=0"),line);
            }
        }
        Check(device.ExitCode==0,"emulator exited");
        ScanAudio(manual?930:540);
        Check(!seed.SequenceEqual(File.ReadAllBytes("sd/_dsimusic/wifi/random.dat")),"ARM9 seed evolution");
        Check(!File.Exists("sd/inbox/stop.bin") && !File.Exists("sd/inbox/queued.bin") &&
              !Directory.EnumerateFiles("sd","*.part",SearchOption.AllDirectories).Any(),"FAT cancel cleanup");
        var saved=Directory.EnumerateFiles("sd/documents").Single();
        Check(File.ReadAllBytes(saved).SequenceEqual(bytes),"FAT contents after unmount");
        Check(File.ReadAllBytes("sd/music/choice.mp3").SequenceEqual(File.ReadAllBytes("choice.mp3")),
              "FAT music after unmount");
        Check(File.ReadAllLines("sd/_dsimusic.cfg").Contains("theme_id=lagoon"),"saved device theme");
        Console.WriteLine("PASS selected skin persisted in the virtual card settings");
        Console.WriteLine($"PASS virtual Slot-1 persisted {bytes.Length} bytes and updated seed");
    }
}
