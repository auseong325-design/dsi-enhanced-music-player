using System.Diagnostics;
using System.Drawing.Imaging;
using System.Reflection;
using System.Runtime.InteropServices;
using DsiMusic.Desktop;
using DsiMusic.Wifi;

// Exercise the real form in a transparent, non-activating window. Never open
// the user's pairing store, change their audio devices or start a listener.
internal static partial class Program
{
    private static string output = "";
    private static string settings = "";
    private static StudioForm form = null!;
    private static string[] skins = [];
    private const BindingFlags Private = BindingFlags.Instance | BindingFlags.NonPublic;
    private static T Read<T>(string name) => (T)typeof(StudioForm).GetField(name, Private)!.GetValue(form)!;
    private static object? Call(string name, params object?[] args) =>
        typeof(StudioForm).GetMethods(Private | BindingFlags.Public).Single(m => m.Name == name && m.GetParameters().Length == args.Length)
            .Invoke(form, args);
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
        // A slider shares no area with another control: a press near its end
        // would otherwise reach the wrong one. Checked on every rendered view.
        foreach (var slider in Hits.Where(h => h.Slide != null))
            foreach (var other in Hits.Where(h => h.Key != slider.Key))
            {
                var common = RectangleF.Intersect(slider.Area, other.Area);
                Check(common.Width < .1f || common.Height < .1f,
                      $"Slider {slider.Key} {slider.Area} overlaps {other.Key} {other.Area} in {name}");
            }
        if (name != null) bmp.Save(Path.Combine(output, name + ".png"), ImageFormat.Png);
        if(name is "matrix-76" or "folder-76")
        {
            void Crop(string part,RectangleF region)
            {
                var src=Rectangle.Round(new RectangleF(region.X*z,region.Y*z,region.Width*z,region.Height*z));
                using var crop=new Bitmap(3*src.Width,3*src.Height);
                using var g=Graphics.FromImage(crop);
                g.PixelOffsetMode=System.Drawing.Drawing2D.PixelOffsetMode.Half;
                g.InterpolationMode=System.Drawing.Drawing2D.InterpolationMode.NearestNeighbor;
                g.DrawImage(bmp,new Rectangle(Point.Empty,crop.Size),src,GraphicsUnit.Pixel);
                crop.Save(Path.Combine(output,name+"-"+part+".png"),ImageFormat.Png);
            }
            var deck=Read<RectangleF>("deck");
            Crop("keys",new(deck.X+4,deck.Y+3,137,82));
            Crop("tiles",RectangleF.Union(Hits.Single(h=>h.Key=="nav.Music").Area,Hits.Single(h=>h.Key=="nav.Themes").Area));
        }
    }
    private static string RowText(object row, string field) => (string)row.GetType().GetProperty(field)!.GetValue(row)!;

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
        Check(Id == "lagoon" && Prefs.Theme == "lagoon" && Preferences.Read(settings).Theme == "lagoon", "One click applies and saves");
        Key(Keys.Escape);
        Check(Id == "lagoon", "Esc keeps the applied skin");
        Key(Keys.Right);
        Check(Preferences.Read(settings).Theme == skins[(Array.IndexOf(skins, "lagoon") + 1) % skins.Length], "Arrow applies");
        Key(Keys.Enter);
        Click("skin.tape", true);
        Check(Preferences.Read(settings).Theme == "tape", "Double click");
        foreach (var id in skins)
        {
            Click("skin." + id);
            Check(Id == id && Preferences.Read(settings).Theme == id, "Apply " + id);
            // Capture the actual idle window after the notification and hover have cleared.
            typeof(StudioForm).GetField("messageUntil", Private)!.SetValue(ui, 0L);
            SendMessage(ui.Handle, 0x2a3, 0, 0);
            Render(id);
            Click("lang");
            SendMessage(ui.Handle, 0x2a3, 0, 0);
            Render(id + "-en");
            Click("lang");
        }
        var themes = Read<ThemeBank>("bank");
        Check(Prefs.Blur && themes.Skins.All(s => s.Cover.Size == new Size(96,96)), "DS art by default");
        Click("blur");
        using (var reopened = new StudioForm(link, settings, true))
        {
            var field=typeof(StudioForm).GetField("bank",Private)!;
            Check(!((ThemeBank)field.GetValue(reopened)!).Blur, "Restart with blur disabled");
        }
        Check(!Preferences.Read(settings).Blur && themes.Skins.All(s => s.Cover.Size == new Size(384,384)), "Sharp shelf saved");
        foreach (string id in skins)
        {
            Click("skin." + id);
            Check(!themes.Current.Blur && themes.Current.Surface("top_now").Width == (id=="arcade" ? 256 : 512),
                  "Sharp backdrop " + id);
            Check(themes.Current.TransportFace(1,false).Width == (id=="arcade" ? 62 : 248), "Sharp play key " + id);
            if (id is "lagoon" or "luna" or "classicamp" or "ipod")
            {
                typeof(StudioForm).GetField("messageUntil", Private)!.SetValue(ui, 0L);
                SendMessage(ui.Handle, 0x2a3, 0, 0);
                Render(id + "-sharp");
            }
        }
        Click("blur");
        Check(Preferences.Read(settings).Blur && themes.Skins.All(s => s.Cover.Width == 96), "Restore DS shelf");
        Console.WriteLine($"PASS Blur ON/OFF, {skins.Length} skins, settings, backdrops, covers and keys");
        // Releasing the previous skin must bound native handle use during repeated previews.
        uint handles = GetGuiResources(Process.GetCurrentProcess().Handle, 0);
        for (int j = 0; j < 2; j++) foreach (var id in skins) Click("skin." + id);
        GC.Collect();
        GC.WaitForPendingFinalizers();
        uint after = GetGuiResources(Process.GetCurrentProcess().Handle, 0);
        Check(after <= handles + 18, $"GDI handles grew from {handles} to {after}");
        Console.WriteLine($"PASS {2 * skins.Length} additional changes, GDI handles {handles} -> {after}");
        Click("motion");
        Click("sound");
        Click("skin.berry");
        Click("nav.Music");
        Check(!Prefs.Motion && !Prefs.Sound && Id == "berry" && Preferences.Read(settings).Theme == "berry", "Skin stays applied on another page");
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
        Console.WriteLine($"PASS {skins.Length} one-step skins, mouse/double-click, keyboard, language, mini");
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
            // The skin name shows only on wide windows. Left to right, no overlap.
            string[] names = mini ? ["mini", "_", "x"] :
                new[] { "go.themes", "layout", "scale", "go.Wi-Fi", "go.USB", "lang", "mini", "_", "[]", "x" }
                    .Where(k => k != "go.themes" || Active(k)).ToArray();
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

    private static void Transfer(TestLink link, string temp, string? fixtures)
    {
        using var ui = Open(link);
        Check(Id == "berry" && Prefs.English && !Prefs.Sound && !Prefs.Motion && Prefs.Version == Preferences.Current, "Restart preferences");
        Click("lang");
        link.Connect(null);
        Render();
        Check(!Active("read.skin") && !Active("write.skin"), "Older ROM");
        link.Connect("studio");
        Render();
        Click("read.skin");
        Check(Id == "studio" && Prefs.Theme == "studio", "Mirror from DSi");
        link.Last = "";
        Click("skin.lagoon");
        Check(link.Last == "" && Prefs.Theme == "lagoon", "PC skin never goes to the DSi by itself");
        Click("write.skin");
        Check(link.Last == "lagoon", "Explicit DSi apply");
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
        string? demo = fixtures == null ? null : Path.Combine(fixtures, "illustrations");
        bool illustrated = Directory.Exists(demo);
        string[] paths = ["여름의 시작.mp3", "여행 일기.html", "저녁 항구.png"];
        paths = paths.Select(file => Path.Combine(illustrated ? demo! : temp, file)).ToArray();
        if (!illustrated) foreach (string file in paths) File.WriteAllText(file, "fixture");
        ui.Import([.. paths, paths[0]], Sheet.Send);
        Render("send");
        Click("send.selected"); Check(link.Last == "auto/1", "Selected send");
        Click("send"); Check(link.Last == "auto/3", "Batch send");
        link.Report(link.View with { Busy = true, Completed = 82, Total = 128, Transfer = Path.GetFileName(paths[0]), BytesPerSecond = 78490 });
        Render("transfer");
        Click("cancel.all");
        Check(link.Last == "cancel", "Cancel");
        link.Report(link.View with { Busy = false });
        Prefs.Export = @"C:\Music\DSi Media";
        if (illustrated) paths[0] = Path.Combine(demo!, "여름 방학.mp4");
        ui.Import(paths, Sheet.Convert);
        Render("convert");
        foreach (var size in new[] { new Size(850, 536), new Size(1540, 968) })
        {
            ui.Size = size;
            for (int i = 0; i < 7; i++)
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

    // 0.53 settings carry over; new values start at their defaults; bad values reset alone.
    private static void Migration(string temp)
    {
        string old = Path.Combine(temp, "old.json");
        File.WriteAllText(old, """{"Theme":"tape","Sound":false,"Motion":true,"Volume":40,"English":true,"LastPage":1,"Width":1200,"Height":700,"Unknown":5}""");
        var p = Preferences.Read(old);
        Check(p.Version == Preferences.Current && p.Theme == "tape" && !p.Sound && p.Volume == 40 && p.English &&
              p.Blur && p.Icon && p.LastPage == Sheet.Send && p.Width == 1200 && p.Scale == 0 && !p.Library && p.LastFolder == "", "0.53 settings");
        File.WriteAllText(old, """{"Version":2,"Theme":"","Scale":133,"Library":true,"Width":-5,"Height":99999,"LastFolder":null}""");
        p = Preferences.Read(old);
        Check(p.Theme == "crystal" && p.Scale == 0 && p.Library && p.Width == 0 && p.Height == 0 && p.LastFolder == "", "Out of range values");
        File.WriteAllText(old, """{"Version":2,"Scale":125}""");
        Check(Preferences.Read(old).Scale == 125, "Valid scale");
        Check(p.UsbAuto && p.UsbOutput == "", "Older settings listen on arrival, on the Windows output");
        File.WriteAllText(old, """{"Version":2,"UsbAuto":false,"UsbOutput":null}""");
        p = Preferences.Read(old);
        Check(!p.UsbAuto && p.UsbOutput == "", "Listening on arrival turned off");
        File.WriteAllText(old, "{ broken");
        Check(Preferences.Read(old).Theme == "crystal", "Broken file");
        Console.WriteLine("PASS settings migration from 0.53, invalid values and broken files");
    }

    // A DSi that appears is played once, also after a stop, and again when it returns.
    private static void UsbRules()
    {
        var dsi = new StudioForm.Arrival();
        Check(!dsi.Check(null) && dsi.Check("a") && !dsi.Check("a") && !dsi.Check("a"), "One start per arrival");
        Check(!dsi.Check(null) && dsi.Check("a") && dsi.Check("b") && !dsi.Check("b"), "Another arrival");
        // Longer level bars get more blocks, never wider ones.
        for (int w = 60; w <= 1400; w += 7)
        {
            float pitch = (w + 1.25f) / StudioForm.PeakBlocks(w);
            Check(pitch is > 5.1f and < 6f, $"Level block pitch {pitch} at {w}");
        }
        Console.WriteLine("PASS USB arrival and level bar rules");
    }

    // Scale steps, Ctrl shortcuts, window growth, layout toggle and the remote sliders.
    private static void Controls(TestLink link)
    {
        using var ui = Open(link);
        float dpi = ui.DeviceDpi / 96f;
        Check(ui.ScalePercent == 0 && !ui.LibraryLayout, "Defaults");
        ui.SetScale(75);
        Render("scale-75");
        Check(Math.Abs(Read<float>("zoom") - .75f * dpi) < .01f && !ui.ScaleLimited && Preferences.Read(settings).Scale == 75, "75%");
        Key(Keys.Control | Keys.Oemplus);
        Check(ui.ScalePercent == 90, "Ctrl + steps up");
        Key(Keys.Control | Keys.OemMinus); Key(Keys.Control | Keys.OemMinus);
        Check(ui.ScalePercent == 75, "Ctrl - steps down and stops");
        ui.ClientSize = new Size(1060, 660);
        ui.SetScale(150);
        Render("scale-150");
        var area = Screen.FromControl(ui).WorkingArea;
        // Borderless window: the outer size is the client size.
        bool roomy = area.Width >= (int)(884 * 1.5f * dpi) + 2 && area.Height >= (int)(562 * 1.5f * dpi) + 2;
        Check(roomy ? ui.EffectiveScalePercent == 150 && !ui.ScaleLimited : ui.ScaleLimited, $"150% grows or reports the limit {ui.ClientSize}");
        ui.MinimumSize = Size.Empty;
        ui.ClientSize = new Size(900, 560);
        Render("scale-limited");
        Check(ui.ScaleLimited && ui.EffectiveScalePercent < 150, "Small window limits the scale");
        Key(Keys.Control | Keys.D0);
        Check(ui.ScalePercent == 0 && !ui.ScaleLimited && Preferences.Read(settings).Scale == 0, "Ctrl 0 = Auto");
        Check(Throws<ArgumentOutOfRangeException>(() => ui.SetScale(80)), "Unknown scale");
        // Ctrl+0 reinstates the monitor minimum. Avoid a stale client rectangle
        // when forcing this offscreen window below that minimum on high DPI.
        ui.MinimumSize = Size.Empty;
        ui.ClientSize = new Size(1060, 660);
        Key(Keys.Control | Keys.L);
        Check(ui.LibraryLayout && Preferences.Read(settings).Library, "Library layout saved");
        Render("layout-library");
        Click("mini");
        Check(!ui.LibraryLayout, "Mini has no library layout");
        ui.SetScale(125);
        Check(ui.Size.Width >= (int)(320 * 1.25f * dpi) - 2 || ui.ScaleLimited || ui.Size.Width == Screen.FromControl(ui).WorkingArea.Width,
              "Mini follows the scale " + ui.Size);
        ui.SetScale(0);
        ui.ToggleLayout();
        Check(!Read<bool>("mini") && !ui.LibraryLayout && !Preferences.Read(settings).Library, "Toggle from mini");
        ui.ClientSize = new Size(1060, 660);
        Render();
        Console.WriteLine("PASS scale Auto/75-150 %, Ctrl +/-/0, window growth, limit, layout toggle and mini");

        // Remote sliders: the pointer value shows at once; the DSi sees one value
        // per interval and the final value on release, never one per mouse move.
        link.Connect("crystal");
        Render();
        Check(Read<Source>("source") == Source.Wifi && ui.CanSeek && ui.CanVolume, "Remote source");
        Check(Math.Abs(ui.DisplayProgress - 83000 / 248000d) < 1e-6 && Math.Abs(ui.DisplayVolume - 35 / 41d) < 1e-6, "Remote display");
        link.Seeks.Clear();
        var timer = Stopwatch.StartNew();
        for (int i = 0; i <= 60; i++) ui.SliderSeek(i / 60d);
        bool quick = timer.ElapsedMilliseconds < StudioForm.RemoteInterval;
        Check(ui.DisplayProgress == 1 && (!quick || link.Seeks.Count == 1), $"Throttled seeks {link.Seeks.Count}");
        Thread.Sleep(StudioForm.RemoteInterval + 20);
        ui.SliderSeek(.5);
        Check(link.Seeks[^1] == (uint)Math.Round(.5 * 247999), "Seek after the interval");
        ui.SliderSeek(.25);
        int before = link.Seeks.Count;
        Call("FinishSlide");
        Check(link.Seeks.Count == before + 1 && link.Seeks[^1] == (uint)Math.Round(.25 * 247999), "Final value on release");
        Check(Math.Abs(ui.DisplayProgress - .25) < .001, "Hold the released value");
        link.Volumes.Clear();
        link.Report(link.View with { Volume = LinkView.Mute });
        Check(ui.DisplayMuted && ui.DisplayVolume == 0, "DSi mute");
        ui.SliderVolume(.5);
        Call("FinishSlide");
        Check(link.Volumes.Count >= 1 && link.Volumes[^1] == StudioForm.RemoteDecibels(.5) && link.Volumes[^1] > LinkView.Mute && !ui.DisplayMuted,
              "Volume slider unmutes the DSi");
        Check(StudioForm.RemoteDecibels(0) == LinkView.Mute && StudioForm.RemoteDecibels(1) == 0 &&
              StudioForm.RemoteRatio(-41) == 0 && StudioForm.RemoteRatio(0) == 1, "dB mapping");
        link.Report(link.View with { Busy = true });
        Check(!ui.CanSeek && !ui.CanVolume, "No slider during a transfer");
        int count = link.Seeks.Count;
        ui.SliderSeek(.9);
        Check(link.Seeks.Count == count, "Ignored during a transfer");
        link.Report(link.View with { Busy = false });
        link.Stop();
        Render();
        Check(Read<Source>("source") == Source.Local && !ui.CanSeek, "Local without a song");
        bool mutedBefore = true;
        typeof(StudioForm).GetField("muted", Private)!.SetValue(ui, mutedBefore);
        ui.SliderVolume(.4);
        Call("FinishSlide");
        Check(Prefs.Volume == 40 && !Read<bool>("muted") && Preferences.Read(settings).Volume == 40, "Local volume unmutes and saves");
        ui.Close();
        Console.WriteLine("PASS remote seek/volume throttle, final value, hold, mute release, transfer lock, local volume");
    }

    private static bool Throws<E>(Action action) where E : Exception
    {
        try { action(); return false; }
        catch (E) { return true; }
        catch (TargetInvocationException e) when (e.InnerException is E) { return true; }
    }

    // Library search, folder import, playlists, sending a selection and restart.
    private static void Library(TestLink link, string temp)
    {
        string root = Path.Combine(temp, "라이브러리");
        string album = Path.Combine(root, "여름 앨범");
        string hidden = Path.Combine(root, "숨김");
        Directory.CreateDirectory(album);
        Directory.CreateDirectory(hidden);
        new DirectoryInfo(hidden).Attributes |= FileAttributes.Hidden;
        string[] names = ["10 Ocean.mp3", "2 바다.flac", "1 Intro.MP3", "notes.txt"];
        foreach (var n in names) File.WriteAllText(Path.Combine(album, n), "fixture");
        File.WriteAllText(Path.Combine(hidden, "secret.mp3"), "fixture");
        File.WriteAllText(Path.Combine(root, "single.flac"), "fixture");
        var found = StudioForm.AudioBelow(root);
        Check(found.Length == 4 && found.All(f => !f.Contains("숨김")), "Folder scan " + string.Join(", ", found));
        Check(Path.GetFileName(found[1]) == "1 Intro.MP3" && Path.GetFileName(found[2]) == "2 바다.flac" &&
              Path.GetFileName(found[3]) == "10 Ocean.mp3", "Natural order " + string.Join(", ", found.Select(Path.GetFileName)));

        using (var ui = Open(link))
        {
            var scan = ui.ImportFolder(root);
            WaitFor(() => scan.IsCompleted, "Folder import");
            Render("library");
            Check(Prefs.LastPage == Sheet.Music && Files.Items.Count == 4, $"Imported folder {Prefs.LastPage} {Files.Items.Count} {Read<string>("status")}");
            ui.Import([album], Sheet.Music);
            Check(ui.UseWaitCursor, "A dropped folder is read on a worker");
            WaitFor(() => !ui.UseWaitCursor, "Dropped folder");
            Check(Files.Items.Count == 4, "Dropped folder adds no duplicates");
            Call("SetMusicFilter", "바다");
            Check(ui.MusicFilter == "바다" && Files.Items.Count == 1, "Search by name");
            Call("SetMusicFilter", "여름 OCEAN");
            Check(Files.Items.Count == 1, "All terms, any case, folder name");
            Key(Keys.Escape);
            Check(ui.MusicFilter == "" && Files.Items.Count == 4, "Esc clears the search");
            Call("SetMusicFilter", "flac");
            Check(Files.Items.Count == 2, "Format");
            ui.ClearSearch();

            string list = Path.Combine(temp, "목록", "여름.m3u8");
            Directory.CreateDirectory(Path.GetDirectoryName(list)!);
            StudioForm.WritePlaylist(list, found.Take(3));
            string text = File.ReadAllText(list);
            Check(text.StartsWith("#EXTM3U") && text.Contains(@"..\라이브러리\여름 앨범\1 Intro.MP3") && !text.Contains(root), "Relative M3U8");
            File.AppendAllText(list, "missing.mp3\r\nhttp://example.invalid/stream.mp3\r\n" + new Uri(found[3]).AbsoluteUri + "\r\n");
            var (songs, missing) = StudioForm.ReadPlaylist(list);
            Check(songs.Length == 4 && missing == 2 && songs[3] == found[3], "Read M3U8 " + songs.Length + "/" + missing);
            string legacy = Path.Combine(temp, "목록", "old.m3u");
            System.Text.Encoding.RegisterProvider(System.Text.CodePagesEncodingProvider.Instance);
            File.WriteAllBytes(legacy, System.Text.Encoding.GetEncoding(949).GetBytes(@"..\라이브러리\여름 앨범\2 바다.flac" + "\r\n"));
            if (System.Globalization.CultureInfo.CurrentCulture.TextInfo.ANSICodePage == 949)
                Check(StudioForm.ReadPlaylist(legacy).Songs.Length == 1, "CP949 M3U");
            // A song beside the playlist whose name starts with # or a space.
            string sharp = Path.Combine(temp, "목록", "#1 hits.mp3"), spaced = Path.Combine(temp, "목록", " lead.flac");
            File.WriteAllText(sharp, "fixture");
            File.WriteAllText(spaced, "fixture");
            string beside = Path.Combine(temp, "목록", "옆.m3u8");
            StudioForm.WritePlaylist(beside, [sharp, spaced]);
            var back = StudioForm.ReadPlaylist(beside);
            Check(back.Missing == 0 && back.Songs.SequenceEqual([sharp, spaced]),
                  "Names that start with # or a space: " + string.Join(" | ", back.Songs));
            Files.ClearSelected();
            var opened = (Task)Call("OpenPlaylist", list)!;
            WaitFor(() => opened.IsCompleted, "Open playlist");
            Check(Files.SelectedItems.Count == 4 && Files.Items.Count == 4, "Playlist selects its songs");

            // Without a connection the selection waits on the Send page.
            Files.ClearSelected();
            Files.SetSelected(0, true); Files.SetSelected(1, true);
            link.Last = "";
            ui.SendSelection();
            Check(link.Last == "" && Prefs.LastPage == Sheet.Send && Files.Items.Count == 2, "Queued without a connection");
            link.Connect(null);
            Click("nav.Music");
            Files.ClearSelected();
            Files.SetSelected(2, true);
            ui.SendSelection();
            Check(link.Last == "music/1", "Send selection over Wi-Fi " + link.Last);
            link.Stop();
            Files.SetSelected(3, true);
            Call("RemoveSelected");
            Check(File.Exists(found[0]) && File.Exists(found[3]) && Files.Items.Count == 2, "Delete removes list entries, never files");
            ui.Close();
        }
        string library = Path.Combine(Path.GetDirectoryName(settings)!, "library.m3u8");
        Check(File.Exists(library), "Library saved");
        Restart(link, library, found);
        using (var ui = Open(link))
        {
            Click("nav.Music");
            Check(Files.Items.Count == 2, "Library restored after restart");
            Tags(ui, temp);
            ui.Close();
        }
        LargeRestart(link, Path.Combine(temp, "5000"));
        File.Delete(library);
        Console.WriteLine("PASS folder import, natural order, hidden skip, search, M3U8/M3U, send selection, restart");
    }

    // The saved library across restarts: a song on a drive that isn't connected,
    // a file larger than a hand-written playlist, a file that can't be read, and
    // saving soon after a change instead of only on exit.
    private static void Restart(TestLink link, string library, string[] found)
    {
        string away = found[1] + ".away";
        File.Move(found[1], away);
        File.WriteAllText(library, "#" + new string('x', 5 << 20) + "\r\n" + File.ReadAllText(library));
        using (var ui = Open(link))
        {
            Click("nav.Music");
            Check(Files.Items.Count == 2, $"A song that is away now stays in the library ({Files.Items.Count} of 2)");
            ui.Import([found[3]], Sheet.Music);
            Check(Files.Items.Count == 3, "Added beside the song that is away");
            WaitFor(() => File.ReadAllText(library).Contains("10 Ocean"), "Library saved soon after a change");
            Check(File.ReadAllText(library).Contains("1 Intro"), "The song that is away was dropped from the saved library");
            WaitFor(() => !ui.TagsPending, "Tags after restart");
            var sizes = Files.Items.Cast<object>().Select(r => RowText(r, "Size")).ToArray();
            Check(sizes.Count(t => t == "—") == 1 && sizes.All(t => t.Length > 0), "Sizes from the worker: " + string.Join(" | ", sizes));
            ui.Close();
        }
        File.Move(away, found[1]);
        using (var ui = Open(link))
        {
            Click("nav.Music");
            Check(Files.Items.Count == 3, "Library after the drive returned");
            Files.ClearSelected();
            Files.SelectedIndex = 2;
            Call("RemoveSelected");
            ui.Close();
        }
        // A library that can't be read at start is kept beside the new one.
        string before = File.ReadAllText(library);
        var locked = File.Open(library, FileMode.Open, FileAccess.Read, FileShare.None);
        using (var ui = Open(link))
        {
            locked.Dispose();
            Click("nav.Music");
            Check(Files.Items.Count == 0, "Unreadable library");
            ui.Import([found[3]], Sheet.Music);
            WaitFor(() => File.Exists(library + ".unread"), "Unread library kept");
            Check(File.ReadAllText(library + ".unread") == before, "Unread library content");
            ui.Close();
        }
        File.Move(library + ".unread", library, true);
        Console.WriteLine("PASS library restart: absent song kept, large file, unreadable file kept, saved after a change, sizes");
    }

    // Start with 5000 saved songs sorted by title: the list is there at once,
    // the window stays responsive while tags arrive, and the selection follows
    // its song through the final re-sort.
    private static void LargeRestart(TestLink link, string big)
    {
        var watch = Stopwatch.StartNew();
        using var ui = Open(link);
        long opened = watch.ElapsedMilliseconds;
        Check(Prefs.LastPage == Sheet.Music && Files.Items.Count == StudioForm.MusicLimit && ui.MusicSort == 1,
              $"5000 songs restored {Files.Items.Count} sort {ui.MusicSort}");
        Files.ClearSelected();
        Files.SelectedIndex = 1234;
        string chosen = RowText(Files.SelectedItem!, "Path");
        long longest = 0, last = watch.ElapsedMilliseconds;
        while (ui.TagsPending && watch.Elapsed.TotalSeconds < 120)
        {
            Application.DoEvents();
            long now = watch.ElapsedMilliseconds;
            longest = Math.Max(longest, now - last);
            last = now;
            Thread.Sleep(5);
        }
        Application.DoEvents();
        Check(!ui.TagsPending && longest < 400, $"Window blocked for {longest} ms while reading tags after a restart");
        Check(Files.SelectedItems.Count == 1 && RowText(Files.SelectedItem!, "Path") == chosen, "Selection follows its song through the re-sort");
        Check(ui.TrackInfo(Path.Combine(big, "0050.mp3")).Title == "곡 50" &&
              RowText(Files.Items[0], "Path") == Path.Combine(big, "0001.mp3"), "Sorted by title after the tags: " + RowText(Files.Items[0], "Path"));
        Check(Files.Items.Cast<object>().All(r => RowText(r, "Size").Length > 0), "Sizes filled in by the worker");
        // Typing in the search box refills the list for every key.
        watch.Restart();
        foreach (string text in new[] { "곡", "곡 4", "곡 45", "" }) Call("SetMusicFilter", text);
        long typed = watch.ElapsedMilliseconds;
        Check(Files.Items.Count == StudioForm.MusicLimit && typed < 1500, $"Four searches over 5000 songs took {typed} ms");
        Console.WriteLine($"PASS restart with 5000 songs: window in {opened} ms, longest gap {longest} ms, selection kept, four searches {typed} ms");
        ui.SortMusic(0);
        Call("SelectAllRows");
        Call("RemoveSelected");
        Key(Keys.F6);
        ui.Close();
    }

    private static nint Param(Point p) => (p.X & 0xffff) | ((p.Y & 0xffff) << 16);
    // A point on a hotspot; fractions below 0 or above 1 lie beyond its ends.
    private static Point On(string key, float fraction)
    {
        var h = Hits.FirstOrDefault(x => x.Key == key);
        Check(h.Key != null, "Missing slider " + key + " / " + string.Join(", ", Hits.Select(x => x.Key)));
        float z = Read<float>("zoom");
        return new((int)Math.Round((h.Area.X + h.Area.Width * fraction) * z), (int)((h.Area.Y + h.Area.Height * .5f) * z));
    }
    // Press, move and release with real window messages and pixel coordinates.
    // After every step the slider must show the pointer, clamped to its ends.
    private static void Drag(string key, Func<double> shown, params float[] path)
    {
        var form0 = form;
        for (int i = 0; i < path.Length; i++)
        {
            var p = On(key, path[i]);
            int message = i == 0 ? 0x201 : i == path.Length - 1 ? 0x202 : 0x200;
            SendMessage(form0.Handle, message, message == 0x202 ? 0 : 1, Param(p));
            Application.DoEvents();
            double want = Math.Clamp(path[i], 0, 1);
            if (message != 0x202)
            {
                Check(Read<string>("held") == key, $"{key} lost the pointer at {path[i]}");
                Check(Math.Abs(shown() - want) < .02, $"{key} shows {shown():0.000}, pointer {want:0.000}");
            }
        }
        Check(Read<string?>("held") == null && Read<double?>("dragSeek") == null && Read<double?>("dragVolume") == null,
              "Release ends the drag " + key);
        Render();
    }

    // Both layouts with the real Windows player: layout switch by click, scale by
    // keyboard and menu, then seek, seek.top and volume by pointer drags.
    private static void Pointer(TestLink link, string fixtures)
    {
        using var ui = Open(link);
        var mp3 = Path.Combine(fixtures, "track.mp3");
        ui.Import([mp3], Sheet.Music);
        Render(); // the saved page may be another one; hit areas follow the paint
        Files.ClearSelected();
        Files.SelectedIndex = 0;
        Click("music.play");
        WaitFor(() => !Read<bool>("loading") && Read<bool>("playing"), "Open for drag tests");
        var player = Read<System.Windows.Media.MediaPlayer>("player");
        double total = player.NaturalDuration.TimeSpan.TotalSeconds;
        foreach (bool library in new[] { false, true })
        {
            if (ui.LibraryLayout != library) Click("layout");
            Check(ui.LibraryLayout == library && Preferences.Read(settings).Library == library, "Layout by click");
            Render(library ? "drag-library" : "drag-ds");
            Drag("seek", () => ui.DisplayProgress, .2f, .7f, -3f, 1.6f, .55f, .55f);
            Check(Read<bool>("playing") && !Read<bool>("scrubbing"), "Playback resumes after the drag");
            WaitFor(() => Math.Abs(player.Position.TotalSeconds - .55 * total) < 2.5, "Seek by drag " + player.Position);
            if (!library)
            {
                Drag("seek.top", () => ui.DisplayProgress, .3f, .1f, .35f, .35f);
                WaitFor(() => Math.Abs(player.Position.TotalSeconds - .35 * total) < 2.5, "Top seek " + player.Position);
            }
            typeof(StudioForm).GetField("muted", Private)!.SetValue(ui, true);
            Drag("volume", () => ui.DisplayVolume, .5f, -1f, 2f, .8f, .8f);
            Check(Math.Abs(Prefs.Volume - 80) <= 1 && !Read<bool>("muted") && Math.Abs(player.Volume - Prefs.Volume / 100.0) < 1e-6 &&
                  Preferences.Read(settings).Volume == Prefs.Volume, $"Volume by drag {Prefs.Volume}");
            // Scale: keyboard and the title menu. The drag must still hit the same fractions.
            Key(Keys.Control | Keys.Oemplus);
            int stepped = ui.ScalePercent;
            Check(stepped > 0, "Ctrl + from Auto");
            Click("scale");
            var menu = Read<ContextMenuStrip>("menu");
            Check(menu.Items.Count == 1 + StudioForm.ScaleSteps.Length && menu.Items[0].Text is "자동" or "Auto", "Scale menu");
            menu.Items[1 + Array.IndexOf(StudioForm.ScaleSteps, 90)].PerformClick();
            menu.Close();
            Render(library ? "drag-library-90" : "drag-ds-90");
            Check(ui.ScalePercent == 90 && Preferences.Read(settings).Scale == 90, "Scale from the menu");
            // The icon beside the wordmark can be put away. The sleep timer follows it in the menu.
            void Choose(int item, string korean, string english)
            {
                Click("player.menu");
                var list = Read<ContextMenuStrip>("menu");
                Check(list.Items[item].Text!.Contains(korean) || list.Items[item].Text!.Contains(english), "Player menu: " + list.Items[item].Text);
                list.Items[item].PerformClick();
                list.Close();
            }
            Check(Prefs.Icon, "The icon is there at first");
            Choose(3, "로고 아이콘", "Logo icon");
            Check(!Prefs.Icon && !Preferences.Read(settings).Icon, "The icon is put away and stays so");
            Render(library ? "no-icon-library" : "no-icon-ds");
            Click("mini");
            Render("no-icon-mini");
            Click("mini");
            var worn = Read<ThemeBank>("bank").Current;
            Call("SelectSkin", Read<ThemeBank>("bank").Skins.Single(s => s.Id == "itunes"), false);
            Render(library ? "no-icon-classic" : "no-icon-itunes");
            Call("SelectSkin", worn, false);
            Choose(3, "로고 아이콘", "Logo icon");
            Check(Prefs.Icon && Preferences.Read(settings).Icon, "The icon is back");
            Choose(5, "15", "15");
            Check(Read<long>("sleepEnd") - Read<Stopwatch>("clock").ElapsedMilliseconds is > 14 * 60000 and <= 15 * 60000, "Sleep in 15 minutes");
            Choose(4, "끔", "Off");
            Check(Read<long>("sleepEnd") == 0, "Sleep off");
            Drag("seek", () => ui.DisplayProgress, .4f, .45f);
            Key(Keys.Control | Keys.D0);
            Check(ui.ScalePercent == 0, "Back to Auto");
        }
        // A seek drag on one song never seeks the song that replaces it.
        var flac = Path.Combine(fixtures, "track.flac");
        SendMessage(ui.Handle, 0x201, 1, Param(On("seek", .2f)));
        Application.DoEvents();
        Check(Read<string>("held") == "seek" && Read<bool>("scrubbing"), "Local seek drag");
        Call("PlayLocal", flac);
        WaitFor(() => !Read<bool>("loading") && Read<bool>("playing"), "Second song");
        SendMessage(ui.Handle, 0x200, 1, Param(On("seek", .9f)));
        Application.DoEvents();
        SendMessage(ui.Handle, 0x202, 0, Param(On("seek", .9f)));
        Application.DoEvents();
        var second = Read<System.Windows.Media.MediaPlayer>("player");
        Check(Read<string?>("held") == null && !Read<bool>("scrubbing") && second.Position.TotalSeconds < 10,
              $"A seek drag moved to the next song {second.Position}");
        Click("transport.1");
        Click("layout");
        Check(!ui.LibraryLayout, "DS layout again");
        Key(Keys.F6);
        ui.Close();
        File.Delete(Path.Combine(Path.GetDirectoryName(settings)!, "library.m3u8"));
        Console.WriteLine("PASS layout clicks, scale keys and menu, seek/seek.top/volume pointer drags in both layouts");
    }

    // Wi-Fi sliders by pointer: one value per interval while moving, the last on release.
    private static void RemoteDrag(TestLink link)
    {
        using var ui = Open(link);
        link.Connect("crystal");
        Render();
        foreach (bool library in new[] { false, true })
        {
            if (ui.LibraryLayout != library) Click("layout");
            link.Seeks.Clear();
            link.Volumes.Clear();
            var timer = Stopwatch.StartNew();
            Drag("seek", () => ui.DisplayProgress, .1f, .2f, .3f, .4f, .5f, .6f, .7f, .8f, .9f, .25f, .25f);
            long elapsed = timer.ElapsedMilliseconds;
            Check(link.Seeks.Count >= 2 && link.Seeks.Count <= 3 + elapsed / StudioForm.RemoteInterval, $"Seeks {link.Seeks.Count} in {elapsed} ms");
            Check(Math.Abs(link.Seeks[^1] - .25 * 247999) < 248000 * .02, "Final seek " + link.Seeks[^1]);
            Check(Math.Abs(ui.DisplayProgress - .25) < .02, "Released value stays visible");
            if (!library)
            {
                Drag("seek.top", () => ui.DisplayProgress, .6f, .65f);
                Check(Math.Abs(link.Seeks[^1] - .65 * 247999) < 248000 * .02, "Top seek on DSi " + string.Join(",", link.Seeks));
            }
            link.Report(link.View with { Volume = LinkView.Mute });
            Render();
            Drag("volume", () => ui.DisplayVolume, .3f, .9f, .6f, .6f);
            Check(link.Volumes.Count >= 1 && Math.Abs(link.Volumes[^1] - StudioForm.RemoteDecibels(.6)) <= 1 && !ui.DisplayMuted,
                  "Volume drag unmutes the DSi " + string.Join(",", link.Volumes));
            Render(library ? "remote-library" : "remote-ds");
        }
        Click("layout");
        link.Stop();
        ui.Close();
        Console.WriteLine("PASS Wi-Fi seek/seek.top/volume pointer drags, throttle, final value, unmute in both layouts");
    }

    // A drag stays with the source, the DSi and the song it began on. Real
    // pointer messages: the button is still down when the other side changes.
    private static void StaleDrag(TestLink link)
    {
        using var ui = Open(link);
        void Pointer(int message, string key, float fraction)
        {
            SendMessage(ui.Handle, message, message == 0x202 ? 0 : 1, Param(On(key, fraction)));
            Application.DoEvents();
        }
        string? Held() => (string?)typeof(StudioForm).GetField("held", Private)!.GetValue(ui);
        link.Connect("crystal");
        Render();
        // 1. DSi volume drag, then the connection is lost: the PC volume must not move.
        int local = Prefs.Volume;
        link.Volumes.Clear();
        Pointer(0x201, "volume", .9f);
        Check(Held() == "volume" && link.Volumes.Count == 1, "DSi volume drag");
        link.Stop();
        Application.DoEvents();
        Check(Read<Source>("source") == Source.Local && Held() == null && Read<double?>("dragVolume") == null,
              "A lost connection ends the drag");
        Pointer(0x200, "volume", .1f);
        Pointer(0x202, "volume", .1f);
        Check(Prefs.Volume == local && Preferences.Read(settings).Volume == local,
              $"A DSi volume drag changed the PC volume {local} -> {Prefs.Volume}");
        // 2. PC volume drag, then a DSi connects: its volume must not move.
        Render();
        Pointer(0x201, "volume", .5f);
        Check(Math.Abs(Prefs.Volume - 50) <= 1 && Held() == "volume", "PC volume drag");
        link.Volumes.Clear();
        link.Connect("crystal");
        Application.DoEvents();
        Check(Read<Source>("source") == Source.Wifi && Held() == null, "A new connection ends the PC drag");
        Pointer(0x200, "volume", .2f);
        Pointer(0x202, "volume", .2f);
        Check(link.Volumes.Count == 0, "A PC volume drag reached the DSi: " + string.Join(",", link.Volumes));
        // 3. DSi seek drag, then the DSi starts the next song.
        Render();
        link.Seeks.Clear();
        Pointer(0x201, "seek", .3f);
        int sent = link.Seeks.Count;
        Check(sent == 1 && Held() == "seek", "DSi seek drag");
        link.Report(link.View with { Track = "다음 곡", PositionMs = 2000, DurationMs = 100000 });
        Application.DoEvents();
        Check(Held() == null && Math.Abs(ui.DisplayProgress - .02) < .001, $"A new song ends the seek drag {ui.DisplayProgress:0.000}");
        Thread.Sleep(StudioForm.RemoteInterval + 20);
        Pointer(0x200, "seek", .8f);
        Pointer(0x202, "seek", .8f);
        Check(link.Seeks.Count == sent, "A seek for the previous song reached the next one: " + string.Join(",", link.Seeks));
        // 4. A released position is not shown over another song.
        Render();
        Pointer(0x201, "seek", .5f);
        Pointer(0x202, "seek", .5f);
        Check(Math.Abs(link.Seeks[^1] - .5 * 99999) < 2000, "Seek on the new song " + link.Seeks[^1]);
        link.Report(link.View with { PositionMs = 1000 });
        Check(Math.Abs(ui.DisplayProgress - .5) < .02, "Released value held until the DSi confirms it");
        link.Report(link.View with { Track = "셋째 곡", PositionMs = 0 });
        Check(ui.DisplayProgress == 0, $"A held position was shown over another song {ui.DisplayProgress:0.000}");
        // 5. A volume drag is for the DSi, not for one song.
        Render();
        link.Volumes.Clear();
        Pointer(0x201, "volume", .3f);
        link.Report(link.View with { Track = "넷째 곡" });
        Thread.Sleep(StudioForm.RemoteInterval + 20);
        Pointer(0x200, "volume", .7f);
        Check(Held() == "volume", "A volume drag continues over a song change");
        Pointer(0x202, "volume", .7f);
        Check(Math.Abs(link.Volumes[^1] - StudioForm.RemoteDecibels(.7)) <= 1, "Volume after the song change " + string.Join(",", link.Volumes));
        // 6. Another DSi: the held volume of the first one is gone.
        link.Report(link.View with { Peer = "192.168.0.9", Volume = -30 });
        Check(Math.Abs(ui.DisplayVolume - StudioForm.RemoteRatio(-30)) < 1e-6, "A held volume was shown for another DSi");
        link.Stop();
        ui.Close();
        Console.WriteLine("PASS drags end with their connection, source or song; nothing reaches the other side");
    }

    // An MP3 with an ID3v2.3 tag (UTF-8 text frames) and no audio.
    private static void Tagged(string path, string title, string artist, string album)
    {
        var body = new List<byte>();
        foreach (var (id, text) in new[] { ("TIT2", title), ("TPE1", artist), ("TALB", album) })
        {
            byte[] data = [3, .. System.Text.Encoding.UTF8.GetBytes(text)];
            body.AddRange(System.Text.Encoding.ASCII.GetBytes(id));
            body.AddRange([(byte)(data.Length >> 24), (byte)(data.Length >> 16), (byte)(data.Length >> 8), (byte)data.Length, 0, 0]);
            body.AddRange(data);
        }
        body.AddRange(new byte[32]);
        int n = body.Count;
        byte[] header = [(byte)'I', (byte)'D', (byte)'3', 3, 0, 0, (byte)(n >> 21 & 127), (byte)(n >> 14 & 127), (byte)(n >> 7 & 127), (byte)(n & 127)];
        File.WriteAllBytes(path, [.. header, .. body, .. new byte[64]]);
    }

    // Tags for the library columns and sorting; 5000 songs without blocking the window.
    private static void Tags(StudioForm ui, string temp)
    {
        Call("SelectAllRows");
        Call("RemoveSelected");
        string folder = Path.Combine(temp, "태그");
        Directory.CreateDirectory(folder);
        Tagged(Path.Combine(folder, "a.mp3"), "Zebra", "가수B", "Album 2");
        Tagged(Path.Combine(folder, "b.mp3"), "apple", "가수A", "Album 1");
        File.WriteAllText(Path.Combine(folder, "c.mp3"), "no tag");
        var scan = ui.ImportFolder(folder);
        WaitFor(() => scan.IsCompleted && !ui.TagsPending, "Tag index");
        Check(ui.TrackInfo(Path.Combine(folder, "a.mp3")) == ("Zebra", "가수B", "Album 2") &&
              ui.TrackInfo(Path.Combine(folder, "c.mp3")) == ("c", "", ""), "TrackInfo " + ui.TrackInfo(Path.Combine(folder, "a.mp3")));
        string Order() => string.Join(" ", Files.Items.Cast<object>().Select(r => Path.GetFileNameWithoutExtension((string)r.GetType().GetProperty("Path")!.GetValue(r)!)));
        Check(Order() == "a b c", "Library order " + Order());
        ui.SortMusic(1);
        Check(ui.MusicSort == 1 && !ui.MusicDescending && Order() == "b c a", "Title " + Order());
        ui.SortMusic(1);
        Check(ui.MusicDescending && Order() == "a c b" && Preferences.Read(settings).Descending, "Title descending " + Order());
        ui.SortMusic(2);
        Check(!ui.MusicDescending && Order() == "b a c", "Artist, untagged last " + Order());
        ui.SortMusic(3);
        Check(Order() == "b a c" && Preferences.Read(settings).Sort == 3, "Album " + Order());
        Call("SetMusicFilter", "가수A");
        Check(Order() == "b", "Search by tag");
        ui.ClearSearch();
        ui.SortMusic(0);
        Check(Order() == "a b c" && Preferences.Read(settings).Sort == 0, "Back to library order");
        Check(Throws<ArgumentOutOfRangeException>(() => ui.SortMusic(4)), "Unknown sort");
        Call("SelectAllRows");
        Call("RemoveSelected");

        string big = Path.Combine(temp, "5000");
        Directory.CreateDirectory(big);
        for (int i = 0; i < StudioForm.MusicLimit; i++)
            if (i % 50 == 0) Tagged(Path.Combine(big, $"{i:0000}.mp3"), "곡 " + i, "가수 " + i % 7, "앨범");
            else File.WriteAllBytes(Path.Combine(big, $"{i:0000}.mp3"), [0x49, 0x44, 0x33, 3, 0, 0, 0, 0, 0, 0, 0, 0]);
        ui.SortMusic(1);
        var timer = Stopwatch.StartNew();
        scan = ui.ImportFolder(big);
        // The one step that fills the list is timed apart from the gaps while
        // the worker reads tags, where every batch must stay short.
        long longest = 0, last = 0, filling = -1;
        while ((!scan.IsCompleted || ui.TagsPending) && timer.Elapsed.TotalSeconds < 120)
        {
            bool before = scan.IsCompleted;
            Application.DoEvents();
            long now = timer.ElapsedMilliseconds;
            if (!before && scan.IsCompleted) filling = now - last;
            else if (before) longest = Math.Max(longest, now - last);
            last = now;
            Thread.Sleep(5);
        }
        Check(!ui.TagsPending && Files.Items.Count == StudioForm.MusicLimit, $"5000 songs {Files.Items.Count}");
        Check(filling < 1000, $"Filling the list took {filling} ms");
        Check(longest < 400, $"Window blocked for {longest} ms while reading tags");
        Check(ui.TrackInfo(Path.Combine(big, "0050.mp3")).Title == "곡 50", "Tag in a large library");
        Console.WriteLine($"PASS tags, sort by title/artist/album both ways, 5000 songs in {timer.ElapsedMilliseconds} ms, list filled in {filling} ms, longest gap while reading {longest} ms");
        // The 5000 songs and the title order stay for LargeRestart.
    }

    // Captures for the gallery: practical layout, USB boot there, and a search.
    // With the fixtures of scripts/test_desktop.py the list holds real MP3
    // files and one of them plays (muted) with its cover and a position.
    private static void Captures(TestLink link, string temp, string? fixtures)
    {
        using var ui = Open(link);
        string folder = Path.Combine(temp, "캡처 음악");
        Directory.CreateDirectory(folder);
        // Invented titles, artists and albums: no real recordings or names.
        // scripts/test_desktop.py makes the same six as audio files.
        (string File, string Title, string Artist, string Album)[] songs =
        [
            ("01 summer.mp3", "여름의 시작", "파란 오후", "작은 라디오 2008"),
            ("02 blue.mp3", "Blue Hour", "Paper Lantern", "Night Bus"),
            ("03 sea.mp3", "바다 위의 라디오", "파란 오후", "작은 라디오 2008"),
            ("04 drive.mp3", "Night Drive", "Paper Lantern", "Night Bus"),
            ("05 rain.mp3", "빗소리 정류장", "모래시계", "창가의 오후"),
            ("06 stars.mp3", "Starlit Arcade", "Pixel Garden", "8-Bit Holiday")
        ];
        string? real = fixtures == null ? null : Path.Combine(fixtures, "gallery");
        bool audio = real != null && songs.All(t => File.Exists(Path.Combine(real, t.File)));
        if (audio) folder = real!;
        else foreach (var t in songs) Tagged(Path.Combine(folder, t.File), t.Title, t.Artist, t.Album);
        void Contact(string kind)
        {
            if (Environment.GetEnvironmentVariable("DSI_CONTACT") is not ("1" or "2")) return;
            var original = Id;
            var size = ui.ClientSize;
            var scale = ui.ScalePercent;
            if (!ui.LibraryLayout) Click("layout");
            Call("Go", Sheet.Music);
            ui.SetScale(0);
            int n=Environment.GetEnvironmentVariable("DSI_CONTACT")=="2"?2:1;
            ui.MinimumSize=Size.Empty;
            ui.ClientSize=new Size(1060*n,660*n);
            foreach (string id in skins)
            {
                Call("SelectSkin",Read<ThemeBank>("bank").Skins.Single(s=>s.Id==id),false);
                Call("ShowFiles");
                Idle();
                Check(ui.Size==new Size(1060*n,660*n) && Read<float>("zoom")==n,"Contact scale "+ui.Size);
                Render($"{id}-{kind}-{n}");
                English($"{id}-{kind}-en-{n}");
            }
            if(kind=="empty" && n==2)
            {
                var bank=Read<ThemeBank>("bank");
                var fonts=Read<Typefaces>("fonts");
                using var sheet=new Bitmap(8*184,skins.Length*156);
                using var grid=Graphics.FromImage(sheet);
                grid.Clear(Color.FromArgb(36,36,36));
                int row=0;
                foreach(var skin in bank.Skins)
                {
                    Call("SelectSkin",skin,false);
                    new Canvas(grid,skin,fonts,1,null,null,null).Text(skin.Id,new(12,row+40,164,76),Color.White,22);
                    foreach(var panel in Enum.GetValues<Sheet>())
                    {
                        Call("Go",panel);
                        using var b=new Bitmap(410,860);
                        using var g=Graphics.FromImage(b);
                        var c=new Canvas(g,skin,fonts,2,null,null,null);
                        Call("DrawSidebar",c);
                        var tile=c.Hits.Single(h=>h.Key=="nav."+panel).Area;
                        int x=(int)Math.Round(tile.X*2),y=(int)Math.Round(tile.Y*2);
                        grid.DrawImage(b,new Rectangle(184*(1+(int)panel),row,180,152),
                                       new Rectangle(x,y,180,152),GraphicsUnit.Pixel);
                    }
                    row+=156;
                }
                sheet.Save(Path.Combine(output,"selection-102.png"),ImageFormat.Png);
                Call("Go",Sheet.Music);
                foreach(var panel in Enum.GetValues<Sheet>())
                {
                    Call("Go",panel);
                    Idle();
                    Render("panel-"+panel);
                    English("panel-"+panel+"-en");
                    if(panel==Sheet.Devices)
                    {
                        Click("device.usb");
                        Render("panel-usb");
                        English("panel-usb-en");
                    }
                }
                Call("Go",Sheet.Music);
                Render();
                Click("layout");
                Render("panel-DS");
                Click("mini");
                Render("panel-mini");
                Click("mini");
                Click("layout");
            }
            Call("SelectSkin",Read<ThemeBank>("bank").Skins.Single(s=>s.Id==original),false);
            ui.SetScale(scale);
            ui.ClientSize = size;
            Call("ShowFiles");
            Render();
        }
        Contact("empty");
        var scan = ui.ImportFolder(folder);
        WaitFor(() => scan.IsCompleted && !ui.TagsPending, "Capture tags");
        Contact("songs");
        Check(Files.Items.Count == songs.Length && ui.TrackInfo(Path.Combine(folder, songs[2].File)) == (songs[2].Title, songs[2].Artist, songs[2].Album),
              "Capture songs " + Files.Items.Count);
        if (!ui.LibraryLayout) Click("layout");
        Files.ClearSelected();
        Files.SelectedIndex = 2;
        // The same views in English for the English guide. Korean afterwards.
        void Idle()
        {
            typeof(StudioForm).GetField("messageUntil", Private)!.SetValue(ui, 0L);
            SendMessage(ui.Handle, 0x2a3, 0, 0);
        }
        void English(string name, Action? arrange = null)
        {
            Click("lang");
            Check(Prefs.English, "English for " + name);
            arrange?.Invoke();
            Idle();
            Render(name);
            Click("lang");
            Check(!Prefs.English && !Preferences.Read(settings).English, "Korean again after " + name);
        }
        ui.SortMusic(2);
        Render("library-sorted");
        ui.SortMusic(0);
        Click("nav.Devices");
        if (Active("device.usb")) Click("device.usb");
        typeof(StudioForm).GetField("attached", Private)!.SetValue(ui, DSiMusic.UsbPresence.Boot);
        Render("library-usb-boot");
        English("library-usb-boot-en");
        typeof(StudioForm).GetField("attached", Private)!.SetValue(ui, DSiMusic.UsbPresence.None);
        Click("nav.Themes");
        Render("library-skins");
        Click("nav.Music");
        Files.ClearSelected();
        Files.SelectedIndex = 2;
        Render();
        if (audio)
        {
            // Muted by the test window. The third song plays from 42 %.
            Click("music.play");
            WaitFor(() => !Read<bool>("loading") && Read<bool>("playing"), "Capture playback");
            var player = Read<System.Windows.Media.MediaPlayer>("player");
            double total = player.NaturalDuration.TimeSpan.TotalSeconds;
            Check(player.IsMuted && total > 120 && Read<string>("localTitle") == songs[2].Title, $"Capture song {total:0} s");
            Call("SeekLocal", .42);
            WaitFor(() => player.Position.TotalSeconds >= .42 * total, "Capture position " + player.Position);
            WaitFor(() => Read<object?>("coverRequest") == null, "Capture cover");
            Check(Read<Bitmap?>("albumArt") != null && ui.DisplayProgress is > .4 and < .5, "Cover and position for the capture");
        }
        Idle();
        Render("library-view");
        English("library-view-en");
        string prior = Id;
        void Switch(string name)
        {
            Call("SelectSkin",Read<ThemeBank>("bank").Skins.Single(s=>s.Id==name),true);
            Idle();
            Render();
        }
        Switch("ipod");
        Check(!ui.LibraryLayout && Active("wheel.center"),"Default click wheel layout");
        Render("ipod-deck");
        var bounds=Read<RectangleF>("deck");
        float scale=Read<float>("zoom");
        nint Wheel(int x,int y) => (int)((bounds.X+bounds.Width*x/256)*scale) |
            ((int)((bounds.Y+6+bounds.Width*(192+y)/256)*scale)<<16);
        void TurnWheel()
        {
            SendMessage(ui.Handle,0x201,1,Wheel(128,52));
            SendMessage(ui.Handle,0x200,1,Wheel(168,68));
            SendMessage(ui.Handle,0x202,0,Wheel(168,68));
        }
        double beforeWheel=ui.DisplayVolume;
        TurnWheel();
        Check(ui.DisplayVolume>beforeWheel && Read<Sheet>("page")==Sheet.Music,"Wheel adjusts volume without Menu");
        Click("wheel.center");
        Check(Read<bool>("podSeek"),"Wheel switches to seek");
        if(audio)
        {
            double start=ui.DisplayProgress, volume=ui.DisplayVolume;
            TurnWheel();
            Check(ui.DisplayProgress>start+.03 && ui.DisplayVolume==volume && Read<bool>("playing"),
                  "Wheel seeks without changing volume or pausing");
        }
        Click("go.list");
        Render("ipod-menu");
        Click("wheel.center");
        TurnWheel();
        Render("ipod-songs");
        Check(Read<int>("podRow")==2 && ui.Browsing,"Turn to third song");
        Click("go.list");
        TurnWheel();
        Click("wheel.center");
        Check(Read<string[]>("podGroups").Length==4,"Wheel album groups");
        Click("wheel.center");
        Render("ipod-album");
        Click("go.list");
        Click("go.list");
        Click("go.list");
        Check(!ui.Browsing,"MENU returns from albums to Now Playing");
        if(audio)
        {
            Click("go.list");
            Click("wheel.center");
            SendMessage(ui.Handle,0x201,1,Wheel(128,52));
            SendMessage(ui.Handle,0x200,1,Wheel(150,56));
            SendMessage(ui.Handle,0x202,0,Wheel(150,56));
            Render();
            Check(Read<int>("podRow")==1,"One detent to second track");
            Click("wheel.center");
            WaitFor(()=>Read<bool>("playing") && Read<string>("localTitle")==songs[1].Title,"Click wheel plays second song");
            Check(!ui.Browsing && Files.SelectedIndex==1,"Selection follows wheel");
            Files.ClearSelected();
            Files.SelectedIndex=2;
            Click("music.play");
            WaitFor(()=>Read<bool>("playing") && Read<string>("localTitle")==songs[2].Title,"Restore third song");
            Call("SeekLocal",.42);
            WaitFor(()=>Read<object?>("coverRequest")==null,"Restore third cover");
        }
        foreach(string skinId in new[]{"classicamp","diner","luna"})
        {
            Switch(skinId);
            if(ui.LibraryLayout) Click("layout");
            if(skinId=="luna" && File.Exists(Path.Combine(AppContext.BaseDirectory,"LunaXP","bliss.jpg")))
                Check(Luna.For(Read<ThemeBank>("bank").Skins.Single(s=>s.Id=="luna"))!=null,"Luna resources loaded");
            Render(skinId+"-player");
            Call("ToggleBlur");
            WaitFor(()=>Read<object?>("coverRequest")==null,"Sharp player artwork");
            Render(skinId+"-player-sharp");
            Call("ToggleBlur");
            WaitFor(()=>Read<object?>("coverRequest")==null,"Soft player artwork");
            Click("layout");
            Render(skinId+"-library");
        }
        Switch("itunes");
        Check(ui.LibraryLayout && Active("view.list") && Active("albums"),"Cover Flow layout");
        WaitFor(()=>Read<object?>("sleeveJob")==null,"Cover Flow thumbnails");
        if(audio)
        {
            var cache=Read<Dictionary<string,Bitmap?>>("sleeves");
            Check(cache.Count==4 && cache.Values.All(art=>art?.Width==192),"Four album thumbnails");
            Call("ToggleBlur");
            Render();
            WaitFor(()=>Read<object?>("sleeveJob")==null,"Sharp Cover Flow");
            Check(cache.Count==4 && cache.Values.All(art=>art?.Width==384),"Four sharp albums");
            Render("itunes-flow-sharp");
            Call("ToggleBlur");
            Render();
            WaitFor(()=>Read<object?>("sleeveJob")==null,"Restore Cover Flow");
            Check(cache.Count==4 && cache.Values.All(art=>art?.Width==192),"Restore four thumbnails");
        }
        Click("album.1.1");
        Check(Files.SelectedIndex==1,"Album navigation");
        Idle();
        Render("itunes-flow");
        English("itunes-flow-en");
        Click("view.list");
        Check(!Active("albums"),"List view");
        Click("view.flow");
        Check(Active("albums"),"Restore Cover Flow");
        Click("layout");
        Check(!ui.LibraryLayout,"Alternate SilverMix DS deck");
        Click("layout");
        Switch(prior);
        Check(ui.LibraryLayout,"Independent layout preference");
        Files.ClearSelected();
        Files.SelectedIndex=2;
        Console.WriteLine("PASS Wheel wheel volume, seek, menu, songs, albums and back, SilverMix album navigation, list and layout switching");
        English("music-search-en", () =>
        {
            Call("SetMusicFilter", "night");
            Render();
            Check(Files.Items.Count == 2 && Active("clear.filter"), "English search shown " + Files.Items.Count);
        });
        Call("SetMusicFilter", "바다");
        Render();
        Check(Files.Items.Count == 1 && Active("clear.filter"), "Search shown");
        Idle();
        Render("music-search");
        Click("clear.filter");
        Check(ui.MusicFilter == "" && Files.Items.Count == songs.Length, "Clear by click");
        if (audio)
        {
            Features(ui);
            Check(Read<bool>("playing"), "Still playing after the captures");
            Click("transport.1");
        }
        Click("layout");
        Click("nav.Music");
        Call("SelectAllRows");
        Call("RemoveSelected");
        Check(Files.Items.Count == 0 && Read<object?>("player") == null, "Capture list cleared");
        Key(Keys.F6);
        ui.Close();
        File.Delete(Path.Combine(Path.GetDirectoryName(settings)!, "library.m3u8"));
        Check(!Prefs.English, "Captures leave the Korean interface");
        Console.WriteLine("PASS captures: library view, music search and USB boot in Korean and English, sorted view, skins" +
                          (audio ? ", real MP3 playback with cover" : ""));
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
            Call("ToggleBlur");
            WaitFor(() => Read<object?>("coverRequest") == null, "Sharp embedded art");
            Check(Read<Bitmap?>("albumArt")?.Size == (i == 0 ? new Size(384,384) : new Size(512,384)), "Source resolution");
            Call("ToggleBlur");
            WaitFor(() => Read<object?>("coverRequest") == null, "Restore embedded art");
            Check(Read<Bitmap?>("albumArt")?.Width == 192 && player == Read<System.Windows.Media.MediaPlayer>("player")
                  && Read<bool>("playing"), "Changing artwork must keep the player running");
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
        using (var small = AlbumCover.Load(fake, null, default, true))
            Check(small?.Size == new Size(90,135), "Do not upscale small originals");
        using (var large = new Bitmap(1024, 768)) large.Save(side, ImageFormat.Png);
        using (var sharp = AlbumCover.Load(fake, null, default, true))
            Check(sharp?.Size == new Size(512,384), "Sharp folder art limit");
        using (var soft = AlbumCover.Load(fake, null, default))
            Check(soft?.Size == new Size(192,144), "Original folder art limit");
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

    private static void Lettering()
    {
        using var fonts=new Typefaces();
        foreach(bool large in new[]{false,true})
            foreach(char ch in "가힣한글ABC123あいう")
                Check(fonts.Has(ch,large),"Missing UF12 glyph "+ch);
        Check(!fonts.Has(0x1f3b5),"Expected supplementary fallback");
        const string tiny="Wi-Fi USB DS형 DSi를 음량 012";
        Check(fonts.Measure(tiny,12,true)==fonts.Measure(tiny,12,false),"12-dot native width");
        Check(fonts.Measure("111",12,false)==fonts.Measure("888",12,false),"Tabular figures");
        const string sample="여름の音楽 0123 A long song title 🎵";
        string fit=fonts.Trim(sample,12,true,90);
        Check(fit.EndsWith('…') && fonts.Measure(fit,12,true)<=90,"Ellipsis");
        using var bank=new ThemeBank();
        var keys=new HashSet<string>();
        foreach(var skin in bank.Skins)
        {
            bank.Set(skin.Id);
            // Repaint only the decorative foot in a sentinel colour. Even after
            // scaling and filtering it must never reach the glyphs on press.
            var key=skin.Navigation(true);
            using var marked=(Bitmap)key.Clone();
            using(var brush=Graphics.FromImage(marked))
                brush.FillRectangle(Brushes.Magenta,0,key.Height-Skin.Foot,key.Width,Skin.Foot);
            foreach(int height in new[]{60,76})
            foreach(float scale in new[]{.75f,1f,1.5f,2f,3f})
            {
                Bitmap Paint(Bitmap image)
                {
                    var b=new Bitmap((int)(90*scale),(int)(height*scale));
                    using var g=Graphics.FromImage(b);
                    var c=new Canvas(g,skin,fonts,scale,null,null,null);
                    c.Image(image,new(1,1,88,height-2),pixel:skin.Id=="arcade");
                    return b;
                }
                using var clean=Paint(key);
                using var test=Paint(marked);
                int bottom=(int)Math.Round((height-20)*scale)+(int)Math.Ceiling(12*scale);
                for(int y=(int)((height-21)*scale);y<bottom;y++)
                    for(int x=0;x<test.Width;x++)
                        if(clean.GetPixel(x,y)!=test.GetPixel(x,y))
                            throw new InvalidOperationException($"Indicator under caption {skin.Id} {scale} {x} {y}");
            }
            using var stream=new MemoryStream();
            foreach(var name in new[]{"btn4_off","btn4_on","tab_on","row_sel20"})
                skin[name].Save(stream,ImageFormat.Png);
            Check(keys.Add(Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(stream.ToArray()))),"Duplicate controls "+skin.Id);
        }
        foreach(float scale in new[]{.75f,1f,1.5f,2f,3f})
        {
            using var b=new Bitmap((int)(360*scale),(int)(44*scale));
            using(var g=Graphics.FromImage(b))
            {
                var c=new Canvas(g,bank.Current,fonts,scale,null,null,null);
                c.Text(sample,new(0,0,320,20),Color.White,12);
                c.Text("🎵",new(0,21,30,22),Color.White,16);
            }
            bool drawn=false;
            for(int y=(int)(22*scale);y<b.Height;y++)
                for(int x=0;x<b.Width;x++) drawn|=b.GetPixel(x,y).A>0;
            Check(drawn,"Fallback raster "+scale);
            b.Save(Path.Combine(output,$"type-{scale*100}.png"),ImageFormat.Png);
        }
        Console.WriteLine("PASS UF12 coverage, fallback, tabular digits, ellipsis, five scales and distinct theme controls");
    }

    private static void PixelTests()
    {
        using var bank=new ThemeBank();
        using var fonts=new Typefaces();
        foreach(var skin in bank.Skins)
        {
            bank.Set(skin.Id);
            foreach(bool on in new[]{false,true})
            {
                string suffix=on?"_on":"_off";
                foreach(var face in new[]{ skin.Navigation(on),skin.KeyFace("seg82"+suffix,137),
                    skin["seg32"+suffix],skin["pill48"+suffix],skin["tab_on"],skin.TabFace(false,on),skin["row_sel20"],
                    skin.TransportFace(0,on),skin.TransportFace(1,on),skin.TransportFace(2,on) })
                {
                    using var b=new Bitmap(face.Width,face.Height);
                    using var g=Graphics.FromImage(b);
                    g.Clear(Color.Magenta);
                    g.DrawImageUnscaled(face,0,0);
                    foreach(int x in new[]{0,b.Width-1})
                    foreach(int y in new[]{0,b.Height-1})
                    {
                        var p=b.GetPixel(x,y);
                        Check(p.R>245 && p.B>245 && p.G<10,$"Corner {skin.Id} {face.Size} {x} {y} {p}");
                    }
                }
            }
            foreach(float dpi in new[]{1f,1.25f,1.5f,1.75f,2f})
            foreach(int zoom in StudioForm.ScaleSteps)
            {
                float scale=dpi*zoom/100;
                int width=zoom%2==0?836:372;
                Bitmap Paint(double value)
                {
                    var b=new Bitmap((int)((width+28)*scale),(int)(44*scale));
                    using var g=Graphics.FromImage(b);
                    g.Clear(Color.Magenta);
                    var c=new Canvas(g,skin,fonts,scale,null,null,null);
                    c.Slider("volume","",new(12,0,width,24),value,_=>{});
                    c.Progress(new(12,28,width,10),value);
                    return b;
                }
                using var low=Paint(.37);
                using var high=Paint(.76);
                using var full=Paint(1);
                foreach(int y in new[]{(int)(12*scale),(int)(33*scale)})
                for(int x=(int)(16*scale);x<(width*.76f-2)*scale;x+=3)
                {
                    var p=full.GetPixel(x,y);
                    Check(p==high.GetPixel(x,y) && (x>=(width*.37f-2)*scale || p==low.GetPixel(x,y)),
                          $"Pitch {skin.Id} {scale} {x},{y}");
                }
            }
        }
        Console.WriteLine("PASS key, tile and transport corners, fixed slider and progress pitch at 37/76/100%, all skins x 5 DPI x 6 zoom");
    }

    private static void Features(StudioForm ui)
    {
        void Set(string name,object? value)=>typeof(StudioForm).GetField(name,Private)!.SetValue(ui,value);
        var bank=Read<ThemeBank>("bank");
        var old=bank.Current;
        int volume=Prefs.Volume;
        var player=Read<System.Windows.Media.MediaPlayer>("player");
        var meter=Read<SongSpectrum>("songMeter");
        bool motion=Prefs.Motion;
        Prefs.Motion=true;
        WaitFor(()=>meter.Count>60 || meter.Finished,"Meter ready");
        Console.WriteLine($"Spectrum frames {meter.Count} / {meter.Work.Status} {meter.Work.Exception}");
        Check(meter.Count>60,"Missing decoded spectrum");
        var song=SongLyrics.Parse("[00:00]잠든 거리\n[01:00]작은 불빛 하나\n[01:30]바다 위의 라디오\n[01:48]창가로 흐르는 노래\n[02:06]여름의 시작")!;
        var title=Read<string>("localTitle");
        Set("localTitle",new string('가',500));
        Render("long-title");
        Set("localTitle",title);
        Click("clock"); Check(Prefs.Remaining,"Remaining time"); Click("clock");
        Key(Keys.Control|Keys.Y);
        Check(Active("lyric.empty"),"Missing lyrics");
        Set("lyrics",song);
        var overlay=typeof(StudioForm).GetNestedType("Overlay",BindingFlags.NonPublic)!;
        foreach(string view in new[]{"desk-line","notice","notice-no-icon"})
        {
            bool line=view=="desk-line";
            Prefs.Icon=view!="notice-no-icon";
            using var popup=(Form)Activator.CreateInstance(overlay,Private,null,[ui,line],null)!;
            if(line) overlay.GetMethod("Lyric",Private)!.Invoke(popup,[song,97d]);
            else overlay.GetMethod("Notice",Private)!.Invoke(popup,[280L]);
            Check(!popup.Visible,"Overlay preview stole focus");
            var surface=(Bitmap)overlay.GetField("surface",Private)!.GetValue(popup)!;
            if(line) Check(surface.GetPixel(0,0).A==0,"Lyric transparency");
            surface.Save(Path.Combine(output,view+".png"),ImageFormat.Png);
        }
        Prefs.Icon=true;
        Key(Keys.Control|Keys.Shift|Keys.Y);
        Check(Prefs.DeskLyrics,"Desktop lyrics on");
        Key(Keys.Control|Keys.Shift|Keys.Y);
        var size=ui.ClientSize;
        // Windows can cap a borderless form below the requested client
        // size on a 1080p display. Use the actual monitor for live captures.
        var available=Screen.FromControl(ui).WorkingArea;
        ui.Size=new Size(Math.Min(2120,available.Width),Math.Min(1320,available.Height));
        foreach(var skin in bank.Skins)
        {
            Call("SelectSkin",skin,false);
            Prefs.Panel=0;
            Call("Sample",meter,1d,1000L);
            Check(Read<bool>("ready"),"Live display");
            Render();
            if(skin.Id is not ("matrix" or "folder" or "studio")) continue;
            foreach(int level in new[]{37,76})
            {
                Prefs.Volume=level;
                Set("hover","nav.Devices");
                Render($"{skin.Id}-{level}");
            }
            Set("hover",null);
            Click("display");
            Call("Sample",meter,1d,1040L);
            Render(skin.Id+"-wave");
            Click("display");
            Call("Sample",meter,1d,1080L);
            Render(skin.Id+"-level");
            Click("display"); Click("display");
            Check(Prefs.Panel==0,"Panel cycle");
        }
        ui.ClientSize=size;
        Check(Read<bool>("playing"),"Skin change preserves playback");
        Call("SelectSkin",bank.Skins.Single(s=>s.Id=="folder"),false);
        Call("Sample",meter,1d,1120L);
        Click("layout");
        Render("lyrics-ds");
        Click("mini"); Render("lyrics-mini"); Click("mini");
        Click("layout");
        Click("lyric.1");
        WaitFor(()=>player.Position.TotalSeconds>=107,"Lyric seek");
        Set("lyrics",SongLyrics.Parse("봄날\n창가에서\n꽃잎 한 장"));
        Render("plain");
        Set("lyrics",song);
        Key(Keys.Control|Keys.Y);
        Call("SelectSkin",old,false);
        Prefs.Volume=volume;
        Prefs.Motion=motion;
        Set("lyrics",null);
        long now=Read<Stopwatch>("clock").ElapsedMilliseconds;
        Set("sleepEnd",now+10000);
        Call("ExtrasTick",now+5000);
        Check(Math.Abs(player.Volume-volume*.005)<.001,"Sleep fade");
        Call("ExtrasTick",now+10001);
        Check(!Read<bool>("playing") && Read<long>("sleepEnd")==0 && Math.Abs(player.Volume-volume*.01)<.001,"Sleep pause");
        long phase=Read<long>("motionTime");
        Call("Tick");
        Check(phase==Read<long>("motionTime"),"Paused motion");
        Click("transport.1");
        ui.WindowState=FormWindowState.Minimized;
        Call("Tick");
        Check(Read<long>("motionAt")==0,"Minimized motion");
        ui.WindowState=FormWindowState.Normal;
        Render();
        Console.WriteLine("PASS player panel, lyrics, clocks, motion and sleep timer");
    }

    [STAThread]
    public static int Main(string[] args)
    {
        if (args.Length < 1) return 2;
        output = Directory.CreateDirectory(Path.GetFullPath(args[0])).FullName;
        string tmp = Directory.CreateTempSubdirectory("DSi-DesktopTests-").FullName;
        settings = Path.Combine(tmp, "prefs.json");
        Application.SetHighDpiMode(Environment.GetEnvironmentVariable("DSI_CONTACT")=="1" || Environment.GetEnvironmentVariable("DSI_GALLERY")?.StartsWith("1 ")==true
            ? HighDpiMode.DpiUnaware : HighDpiMode.PerMonitorV2);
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
            using (var bank = new ThemeBank()) skins = bank.Skins.Select(s => s.Id).ToArray();
            // The drawer page alone, with the notes the player wrote.
            if (Environment.GetEnvironmentVariable("DSI_DRAWER") is { Length: > 0 } samples)
            {
                using var idle = new TestLink(@"C:\Music\DSi Inbox");
                Notes(idle, tmp, samples);
                return 0;
            }
            // The page with the song of this PC alone.
            if (Environment.GetEnvironmentVariable("DSI_SONG") == "1")
            {
                using var idle = new TestLink(@"C:\Music\DSi Inbox");
                SongPage(idle, tmp);
                return 0;
            }
            // The page that keeps a card and this PC the same, alone (SyncViews.cs).
            if (Environment.GetEnvironmentVariable("DSI_SYNC") is { Length: > 0 } heard)
            {
                using var idle = new TestLink(@"C:\Music\DSi Inbox");
                SyncViews(idle, tmp, heard, Environment.GetEnvironmentVariable("DSI_SYNC_DRAWER") ?? "");
                return 0;
            }
            Lettering();
            if(Environment.GetEnvironmentVariable("DSI_BENCH")!="1") PixelTests();
            Migration(tmp);
            UsbRules();
            using var link = new TestLink(@"C:\Music\DSi Inbox");
            if (Environment.GetEnvironmentVariable("DSI_CONTACT") is "1" or "2")
            {
                Captures(link, tmp, null);
                return 0;
            }
            if(Environment.GetEnvironmentVariable("DSI_FEATURES")=="1")
            {
                new Preferences {Library=true,LastPage=Sheet.Music}.Write(settings);
                Captures(link,tmp,Path.GetFullPath(args[1]));
                return 0;
            }
            if (Environment.GetEnvironmentVariable("DSI_BENCH")=="1")
            {
                using var ui=Open(link);
                if(!ui.LibraryLayout) Click("layout");
                Click("skin.matrix");
                Click("nav.Music");
                if(args.Length>1)
                {
                    Call("PlayLocal",Path.Combine(Path.GetFullPath(args[1]),"gallery","03 sea.mp3"));
                    WaitFor(()=>Read<bool>("playing") && Read<object?>("coverRequest")==null,"Bench song");
                    WaitFor(()=>Read<SongSpectrum>("songMeter").Finished,"Bench decode");
                }
                else typeof(StudioForm).GetField("playing",Private)!.SetValue(ui,true);
                Prefs.Motion=true;
                using var proc=Process.GetCurrentProcess();
                var cpu=proc.TotalProcessorTime;
                var watch=Stopwatch.StartNew();
                var timer=Read<System.Windows.Forms.Timer>("timer");
                timer.Start();
                while(watch.ElapsedMilliseconds<6000) { Application.DoEvents(); Thread.Sleep(5); }
                timer.Stop();
                Console.WriteLine($"6s UI playback CPU {(proc.TotalProcessorTime-cpu).TotalMilliseconds} ms");
                return 0;
            }
            Gallery(link);
            Caption(link);
            Transfer(link, tmp, args.Length > 1 ? Path.GetFullPath(args[1]) : null);
            Controls(link);
            Library(link, tmp);
            RemoteDrag(link);
            StaleDrag(link);
            Captures(link, tmp, args.Length > 1 ? Path.GetFullPath(args[1]) : null);
            if (args.Length > 1)
            {
                Pointer(link, Path.GetFullPath(args[1]));
                AudioAndMedia(link, tmp, Path.GetFullPath(args[1]));
            }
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
