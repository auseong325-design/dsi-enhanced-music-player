using System.Diagnostics;
using System.Drawing.Imaging;
using System.Reflection;
using System.Runtime.InteropServices;
using DsiMusic.Desktop;
using DsiMusic.Wifi;

// Exercise the real form in a transparent, non-activating window. Never open
// the user's pairing store, change their audio devices or start a listener.
internal static class Program
{
    private static string output = "";
    private static string settings = "";
    private static StudioForm form = null!;
    private static readonly string[] skins = "crystal matte pulse tape lagoon matrix berry arcade metro stride ion pop studio prism".Split(' ');
    private const BindingFlags Private = BindingFlags.Instance | BindingFlags.NonPublic;
    private static T Read<T>(string name) => (T)typeof(StudioForm).GetField(name, Private)!.GetValue(form)!;
    private static Preferences Prefs => Read<Preferences>("prefs");
    private static string Id => Read<ThemeBank>("bank").Current.Id;
    private static List<Hotspot> Hits => Read<List<Hotspot>>("hits");
    private static ListBox Files => Read<ListBox>("fileList");
    private static bool Active(string key) => Hits.Any(h => h.Key == key);
    private static void Check(bool ok, string text)
    {
        if (!ok) throw new InvalidOperationException(text);
    }

    [DllImport("user32.dll")]
    private static extern uint GetGuiResources(nint process, uint flag);
    [DllImport("user32.dll")]
    private static extern nint SendMessage(nint window, int message, nint w, nint l);
    private static void Click(string key, bool twice = false, float fraction = .5f)
    {
        var hit = Hits.FirstOrDefault(h => h.Key == key);
        Check(hit.Key != null, "Missing action " + key + " / " + string.Join(", ", Hits.Select(h => h.Key)));
        float zoom = Read<float>("zoom");
        nint at = (int)((hit.Area.X + hit.Area.Width * fraction) * zoom) | ((int)((hit.Area.Y + hit.Area.Height * .5f) * zoom) << 16);
        SendMessage(form.Handle, twice ? 0x203 : 0x201, 1, at);
        SendMessage(form.Handle, 0x202, 0, at);
        Render();
    }
    private static void Key(Keys key)
    {
        object?[] args = { new Message(), key };
        Check((bool)typeof(StudioForm).GetMethod("ProcessCmdKey", Private)!.Invoke(form, args)!, "Unused key " + key);
        Render();
    }
    private static void Render(string? name = null)
    {
        Application.DoEvents();
        using var bmp = new Bitmap(form.Width, form.Height);
        form.DrawToBitmap(bmp, form.ClientRectangle);
        Check(Hits.Count >= 12 && Hits.Select(h => h.Key).Distinct().Count() == Hits.Count, "Missing/duplicate actions");
        float z = Read<float>("zoom");
        foreach (var h in Hits)
        {
            Check(h.Area.Width > 0 && h.Area.Height > 0 && h.Area.X >= 0 && h.Area.Y >= 0 &&
                  h.Area.Right * z <= bmp.Width + 1 && h.Area.Bottom * z <= bmp.Height + 1,
                  $"Outside window {name} {h.Key} {h.Area} @ {z}, {bmp.Size}");
            if (!Read<bool>("mini") && !h.Key.StartsWith("nav.") && (h.Key.StartsWith("settings.") || h.Key == "sound.panel"))
                Check(h.Area.Bottom <= Read<RectangleF>("work").Bottom - 6, "Too close to lower edge " + h.Key);
            if (Files.Visible)
            {
                var area = new RectangleF(h.Area.X * z, h.Area.Y * z, h.Area.Width * z, h.Area.Height * z);
                Check(!area.IntersectsWith(Files.Bounds), "List overlaps " + h.Key);
            }
        }
        if (name != null) bmp.Save(Path.Combine(output, name + ".png"), ImageFormat.Png);
    }

    private static StudioForm Open(TestLink link)
    {
        form = new StudioForm(link, settings, true) { ShowInTaskbar = false, Opacity = 0, StartPosition = FormStartPosition.Manual, Location = new(-3000, -3000) };
        form.Show();
        form.MinimumSize = Size.Empty;
        form.ClientSize = new Size(1060, 660);
        Render();
        return form;
    }

    private static void Gallery(TestLink link)
    {
        using var ui = Open(link);
        Check(Id == "crystal" && Prefs.LastPage == Sheet.Themes, "First launch");
        Check(!Active("read.skin") && !Active("write.skin"), "No peer");
        Click("skin.lagoon");
        Check(Id == "lagoon" && Prefs.Theme == "crystal", "Preview only");
        Key(Keys.Escape);
        Check(Id == "crystal", "Esc must restore");
        Key(Keys.Right);
        Key(Keys.Enter);
        Check(Preferences.Read(settings).Theme == "matte", "Enter should save");
        Click("skin.tape", true);
        Check(Preferences.Read(settings).Theme == "tape", "Double click");
        Click("skin.berry");
        Click("undo.skin");
        Check(Id == "tape", "Revert");
        foreach (var id in skins)
        {
            Click("skin." + id);
            Check(Id == id, "Preview " + id);
            Click("save.skin");
            Check(Preferences.Read(settings).Theme == id, "Apply " + id);
            // Capture the actual idle window after the notification and hover have cleared.
            typeof(StudioForm).GetField("messageUntil", Private)!.SetValue(ui, 0L);
            SendMessage(ui.Handle, 0x2a3, 0, 0);
            Render(id);
            Click("lang");
            SendMessage(ui.Handle, 0x2a3, 0, 0);
            Render(id + "-en");
            Click("lang");
        }
        // Releasing the previous skin must bound native handle use during repeated previews.
        uint handles = GetGuiResources(Process.GetCurrentProcess().Handle, 0);
        for (int j = 0; j < 2; j++) foreach (var id in skins) Click("skin." + id);
        GC.Collect();
        GC.WaitForPendingFinalizers();
        uint after = GetGuiResources(Process.GetCurrentProcess().Handle, 0);
        Check(after <= handles + 18, $"GDI handles grew from {handles} to {after}");
        Console.WriteLine($"PASS 28 additional changes, GDI handles {handles} -> {after}");
        Click("motion");
        Click("sound");
        Click("skin.berry");
        Click("nav.Music");
        Check(!Prefs.Motion && !Prefs.Sound && Id == "prism", "Switching page discards preview");
        Render("music-empty");
        Click("nav.Devices");
        Render("wifi");
        Click("device.usb");
        Render("usb");
        var state = typeof(StudioForm).GetField("attached", Private)!;
        var status = typeof(StudioForm).GetMethod("UsbStatus", Private)!;
        foreach (var presence in new[] { DSiMusic.UsbPresence.Boot, DSiMusic.UsbPresence.Speaker, DSiMusic.UsbPresence.Source })
        {
            state.SetValue(ui, presence);
            Render(presence == DSiMusic.UsbPresence.Boot ? "usb-boot" : "usb-" + presence);
            Check(!Active("usb.start"), "Monitor must wait for both audio endpoints");
            string expected = presence switch
            {
                DSiMusic.UsbPresence.Boot => "RP2040",
                DSiMusic.UsbPresence.Speaker => "스피커",
                _ => "준비 중"
            };
            Check(((string)status.Invoke(ui, null)!).Contains(expected), "USB state " + presence);
        }
        state.SetValue(ui, DSiMusic.UsbPresence.None);
        Console.WriteLine("PASS boot, speaker and source USB guidance with simulated USB presence");
        Click("mini");
        Render("mini");
        Key(Keys.Control | Keys.M);
        Click("nav.Themes");
        Click("lang");
        Render("english");
        Check(LinkMessages.English("받기 완료  ·  music/대기 중지.mp3") == "Received  ·  music/대기 중지.mp3",
              "Translate message, keep user filename");
        Check(LinkMessages.English("2건 완료 · 1건 실패 · 파일 크기가 바뀌었습니다. 목록을 새로 고쳐 주세요.")
              .Contains("1 failed · The file size changed."), "English failure summary");
        ui.Close();
        Console.WriteLine("PASS 14 skin previews, mouse/double-click, keyboard, cancel, apply, language, mini");
    }

    private static void Caption(TestLink link)
    {
        using var ui = Open(link);
        nint PointParam(Point p) => (p.X & 0xffff) | (p.Y << 16);
        nint Center(string key)
        {
            var box = Hits.Single(h => h.Key == key).Area;
            float z = Read<float>("zoom");
            return PointParam(new((int)((box.X + box.Width / 2) * z), (int)((box.Y + box.Height / 2) * z)));
        }
        void Pointer(string key, int message) =>
            SendMessage(ui.Handle, message, message == 0x201 ? 1 : 0, Center(key));
        void Geometry(bool mini)
        {
            string[] names = mini ? ["mini", "_", "x"] : ["go.themes", "go.Wi-Fi", "go.USB", "lang", "mini", "_", "[]", "x"];
            var controls = names.Select(key => Hits.Single(h => h.Key == key)).ToArray();
            float z = Read<float>("zoom");
            for (int i = 0; i < controls.Length; ++i)
            {
                var r = controls[i].Area;
                if (i > 0) Check(controls[i-1].Area.Right <= r.X + .01f, "Caption collision " + names[i]);
                Check(r.Height >= 24 && r.Width >= 26, "Tiny caption target " + names[i]);
                foreach (var corner in new[] { new PointF(r.Left + 1, r.Top + 1), new PointF(r.Right - 1, r.Bottom - 1) })
                {
                    var screen = ui.PointToScreen(new Point((int)(corner.X * z), (int)(corner.Y * z)));
                    Check(SendMessage(ui.Handle, 0x84, 0, PointParam(screen)) == 1, "Resize edge stole " + names[i]);
                }
            }
            Check(SendMessage(ui.Handle, 0x84, 0, PointParam(ui.PointToScreen(new Point(48, 14)))) == 2,
                "Drag area not a caption");
            Check(Active("[]") != mini && Active("lang") != mini, "Stale caption action");
        }
        foreach (var size in new[] { new Size(850,536), new Size(1325,825), new Size(1590,990), new Size(1060,660) })
        {
            ui.ClientSize = size;
            Render("title-" + size.Width);
            Geometry(false);
            Click("lang"); Geometry(false);
            Click("lang");
        }
        Pointer("x", 0x200);
        Render("title-hover");
        Pointer("x", 0x201);
        Render("title-pressed");
        Check(Read<string>("held") == "x", "Caption press");
        Pointer("_", 0x200);
        Pointer("_", 0x202);
        Check(!ui.IsDisposed && ui.WindowState == FormWindowState.Normal, "Dragged release activated a caption key");
        Click("[]");
        Check(ui.WindowState == FormWindowState.Maximized && Hits.Single(h => h.Key == "[]").Label == "Restore",
            "Maximized caption");
        Click("mini");
        Geometry(true);
        Render("title-expanded-label");
        ui.MinimumSize = Size.Empty;
        ui.ClientSize = new Size(246,380);
        Render("title-compact");
        Geometry(true);
        Click("mini");
        Check(ui.WindowState == FormWindowState.Maximized, "Lost maximized state after mini");
        Click("[]");
        Check(ui.WindowState == FormWindowState.Normal, "Restore");
        Pointer("_", 0x201); Pointer("_", 0x202);
        Check(ui.WindowState == FormWindowState.Minimized, "Minimize");
        ui.WindowState = FormWindowState.Normal;
        Render();
        Pointer("x", 0x201); Pointer("x", 0x202);
        Check(ui.IsDisposed, "Close");
        Console.WriteLine("PASS title geometry, 2 languages, 4 sizes, cancel, maximize, mini, restore, minimize, close");
    }

    private static void Transfer(TestLink link, string temp)
    {
        using var ui = Open(link);
        Check(Id == "prism" && Prefs.English && !Prefs.Sound && !Prefs.Motion, "Restart preferences");
        Click("lang");
        link.Connect(null);
        Render();
        Check(!Active("read.skin") && !Active("write.skin"), "Older ROM");
        link.Connect("studio");
        Render();
        Click("read.skin");
        Check(Id == "studio" && Prefs.Theme == "studio", "Mirror from DSi");
        Click("skin.lagoon");
        Click("write.skin");
        Check(link.Last == "lagoon" && Prefs.Theme == "studio", "Independent DSi apply");
        Click("save.skin");
        Render("linked");
        Click("nav.Receive");
        Check(Files.Items.Count == 3 && Files.Visible && link.Last == "browse/music", "Browse");
        Files.SelectedIndex = 1;
        Files.SetSelected(2, true);
        Render("receive");
        Click("remote.queue"); Check(link.Last == "queue/2", "Queue");
        Click("remote.play"); Check(link.Last == "play/1", "Play on device");
        Click("receive"); Check(link.Last == "receive/2", "Receive");
        Click("transport.1"); Check(link.Last == "Toggle", "Remote playback");
        Click("mode.3"); Check(link.Last == "Louder", "Remote volume");
        string[] paths = ["별빛.mp3", "읽을 거리.txt", "여름.png"];
        paths = paths.Select(file => Path.Combine(temp, file)).ToArray();
        foreach (string file in paths) File.WriteAllText(file, "fixture");
        ui.Import([.. paths, paths[0]], Sheet.Send);
        Render("send");
        Click("send.selected"); Check(link.Last == "auto/1", "Selected send");
        Click("send"); Check(link.Last == "auto/3", "Batch send");
        link.Report(link.View with { Busy = true, Completed = 82, Total = 128, Transfer = "별빛.mp3", BytesPerSecond = 78490 });
        Render("transfer");
        Click("cancel.all");
        Check(link.Last == "cancel", "Cancel");
        link.Report(link.View with { Busy = false });
        Prefs.Export = @"C:\Music\DSi Media";
        ui.Import(paths, Sheet.Convert);
        Render("convert");
        foreach (var size in new[] { new Size(850, 536), new Size(1540, 968) })
        {
            ui.Size = size;
            for (int i = 0; i < 6; i++)
            {
                Key(Keys.F1 + i);
                Render((size.Width < 900 ? "small" : "large") + i);
            }
        }
        link.Stop();
        Render();
        Check(Read<Source>("source") == Source.Local && !Active("write.skin"), "Disconnect");
        ui.Close();
        Console.WriteLine("PASS saved settings, legacy peer, two-way skin controls, transfer queue, remote, small/large layouts");
    }

    private static void WaitFor(Func<bool> ready, string reason)
    {
        var timer = Stopwatch.StartNew();
        while (!ready() && timer.Elapsed.TotalSeconds < 20)
        {
            Application.DoEvents();
            Thread.Sleep(10);
        }
        Check(ready(), reason + " / " + Read<string>("status"));
    }

    private static void AudioAndMedia(TestLink link, string temp, string fixtures)
    {
        using var ui = Open(link);
        var mp3 = Path.Combine(fixtures, "track.mp3");
        var flac = Path.Combine(fixtures, "track.flac");
        Click("skin.metro", true);
        ui.Import([mp3, flac], Sheet.Music);
        Render();
        Check(Files.Items.Count == 2, "Expected two test songs");
        for (int i = 0; i < 2; i++)
        {
            Files.ClearSelected();
            Files.SelectedIndex = i;
            Render();
            Click("music.play");
            WaitFor(() => !Read<bool>("loading"), "Timed out opening file");
            Check(Read<bool>("playing"), "Playback error " + Read<string>("status"));
            var player = Read<System.Windows.Media.MediaPlayer>("player");
            Check(player.IsMuted && player.HasAudio && player.NaturalDuration.HasTimeSpan, "Expected muted audio");
            Check(Read<string>("localTitle") == "한여름의 기억" && Read<string>("localArtist") == "BLUE HOUR" &&
                  Read<string>("localAlbum") == "Travel Diary 2008", "Tag decode");
            WaitFor(() => Read<object?>("coverRequest") == null, "Timed out decoding art");
            Check(Read<Bitmap?>("albumArt")?.Size == new Size(192, i == 0 ? 192 : 144),
                  $"Embedded {(i == 0 ? "JPEG" : "PNG")} thumbnail");
            WaitFor(() => player.Position.TotalMilliseconds >= 80, "Position did not advance");
            Click("seek", fraction: .49f);
            WaitFor(() => player.Position.TotalSeconds >= 14, "Seek did not advance");
            Click("transport.1");
            Check(!Read<bool>("playing"), "Pause did not work");
            Click("mode.0"); Click("mode.1");
            Render(i == 0 ? "mp3" : "flac");
        }
        Console.WriteLine("PASS MP3 and FLAC in Windows MediaPlayer (muted), tag decoding, JPEG/PNG art, position, seek and pause");
        string fake = Path.Combine(temp, "missing.mp3");
        var side = Path.Combine(temp, "folder.png");
        using (var tiny = new Bitmap(90, 135)) tiny.Save(side, ImageFormat.Png);
        using (var front = AlbumCover.Load(fake, null, default))
            Check(front?.Size == new Size(90, 135), "Folder art fallback");
        File.WriteAllBytes(side, [137, 80, 78, 71, 13, 10, 26, 10, 1, 2, 3, 4]);
        using (var broken = AlbumCover.Load(fake, null, default)) Check(broken == null, "Truncated PNG fallback");
        File.Delete(side);
        using (var huge = File.Create(side)) huge.SetLength(AlbumCover.Limit + 1);
        using (var oversized = AlbumCover.Load(fake, null, default)) Check(oversized == null, "Oversize art ignored");
        File.Delete(side);
        Console.WriteLine("PASS folder art, truncated and oversize fallback, files released");
        string photo = Path.Combine(temp, "카메라 ①.png");
        using (var bitmap = new Bitmap(96, 48)) bitmap.Save(photo, ImageFormat.Png);
        Prefs.Export = Path.Combine(temp, "변환");
        ui.Import([photo], Sheet.Convert);
        Render();
        Click("convert");
        WaitFor(() => Read<object?>("converting") == null, "Conversion did not finish");
        Render();
        Check(Active("convert.send") && File.Exists(Path.Combine(Prefs.Export, "카메라 ①.dspg")),
              "Expected DSPG / " + Read<string>("status"));
        Click("convert.send");
        Check(Prefs.LastPage == Sheet.Send && Files.Items.Count == 1, "Expected one converted item");
        link.Connect("lagoon");
        Render();
        Click("send");
        Check(link.Last == "auto/1" && link.LastPhotos?.Count == 1, "Photo classification");
        ui.Close();
        Console.WriteLine("PASS external converter to Wi-Fi send list including photo classification");
    }

    [STAThread]
    public static int Main(string[] args)
    {
        if (args.Length < 1) return 2;
        output = Directory.CreateDirectory(Path.GetFullPath(args[0])).FullName;
        string tmp = Directory.CreateTempSubdirectory("DSi-DesktopTests-").FullName;
        settings = Path.Combine(tmp, "prefs.json");
        Application.SetHighDpiMode(HighDpiMode.PerMonitorV2);
        Application.EnableVisualStyles();
        Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
        try
        {
            if (args.Length > 2)
            {
                Check(Identity.LinkPlayer(args[2], false), "Unified card detection");
                var testRom = Path.Combine(tmp, "legacy.nds");
                File.WriteAllBytes(testRom, new byte[16380]);
                File.AppendAllText(testRom, "DSi Music 0.52.0-dev spu ");
                Check(!Identity.LinkPlayer(testRom, false), "Legacy offline ROM must not be paired");
                File.AppendAllText(testRom, "DSi Music 0.52.0-dev wifi ");
                Check(Identity.LinkPlayer(testRom, false), "Legacy Wi-Fi ROM");
                var broken = Path.Combine(tmp, "data.bin");
                File.WriteAllText(broken, "bad");
                using var limited = new DeviceLink(broken, tmp);
                Check(!limited.View.Paired && limited.View.LastResult.Length > 0, "Broken registration");
                Console.WriteLine("PASS unified and legacy card recognition, bad registration isolation");
            }
            using var link = new TestLink(@"C:\Music\DSi Inbox");
            Gallery(link);
            Caption(link);
            Transfer(link, tmp);
            if (args.Length > 1) AudioAndMedia(link, tmp, Path.GetFullPath(args[1]));
            return 0;
        }
        catch (Exception error)
        {
            Console.Error.WriteLine(error);
            return 1;
        }
        finally { Directory.Delete(tmp, true); }
    }
}
