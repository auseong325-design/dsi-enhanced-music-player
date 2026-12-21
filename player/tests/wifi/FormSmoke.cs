using System.Net;
using System.Reflection;
using System.Text;

namespace DsiMusic.Wifi;

// Offscreen LinkForm smoke: the form is never shown; only fake data and private addresses.
internal static partial class TestLink
{
    private sealed class FormFakeLink : IDeviceLink
    {
        public event Action<LinkView>? Changed;
        public bool PublicOnly;
        public int Browses;
        public LinkView View { get; private set; } = new(false, false, false, "서버 꺼짐", "", "", "", "", 0, 0, "", [], "", 0, 0, 0, 0, @"C:\DSi-Inbox", false, "");
        public void Set(LinkView v) { View = v; Changed?.Invoke(v); }
        public IReadOnlyList<Adapter> Adapters() => PublicOnly
            ? [new("Ethernet", IPAddress.Parse("203.0.113.5"), IPAddress.Parse("255.255.255.0"))]
            : [new("Wi-Fi", IPAddress.Parse("192.168.0.12"), IPAddress.Parse("255.255.255.0")), new("Ethernet", IPAddress.Parse("10.0.0.7"), IPAddress.Parse("255.255.255.0"))];
        public void Pair(string root) { }
        public void Start(Adapter adapter) { }
        public void Stop() { }
        public void Browse(string folder) => Browses++;
        public void Send(string[] localFiles,string target, IReadOnlyCollection<string>? photoResults=null) { }
        public void Receive(RemoteEntry[] entries) { }
        public void Control(Transport command) { }
        public void ApplyTheme(string id) { }
        public void Tracks(RemoteEntry[] entries, bool play) { }
        public void Cancel() { }
        public void SetInbox(string folder) { }
        public void Dispose() { }
    }

    private static T FormField<T>(LinkForm f, string name) =>
        (T)(typeof(LinkForm).GetField(name, BindingFlags.Instance | BindingFlags.NonPublic)?.GetValue(f)
            ?? throw new MissingFieldException(nameof(LinkForm), name));

    private static void Pump()
    {
        for (var i = 0; i < 5; i++) { Application.DoEvents(); Thread.Sleep(10); }
    }

    // The form is hidden, so Control.Visible would skip every child.
    // Measure controls on the selected page from their laid-out bounds.
    private static void Audit(LinkForm form, int tab, bool sending, bool small, string shot, List<string> issues)
    {
        var tabs=FormField<TabControl>(form,"_tabs");
        if (tabs.SelectedIndex!=tab || tabs.DisplayRectangle.Height<140)
            issues.Add($"{shot}: tab selection or height");
        if (tab==0 && !small && tabs.TabPages[0].VerticalScroll.Visible)
            issues.Add($"{shot}: connection instructions below the fold");
        if (tab==2)
        {
            var remote=FormField<ListView>(form,"_remote");
            if (remote.ClientSize.Height<75 || remote.ClientSize.Width<480)
                issues.Add($"{shot}: file list too small");
        }
        if (!sending) return;
        var info=FormField<Label>(form,"_transferInfo");
        var title=FormField<Label>(form,"_transferName");
        var bar=FormField<ProgressBar>(form,"_transferBar");
        if (!info.Text.Contains('%') || !info.Text.Contains(" / ") || !info.Text.Contains("/s") ||
            info.Width < TextRenderer.MeasureText(info.Text,info.Font).Width-3 ||
            title.Width<150 || title.Right>info.Left || bar.ClientSize.Width<470)
            issues.Add($"{shot}: transfer label, byte counters or progress bar");
    }

    internal static void FormSmoke(string outputDir)
    {
        Directory.CreateDirectory(outputDir);
        var issues = new List<string>();
        var shots = new List<string>();
        var off = new LinkView(false, false, false, "서버 꺼짐", "", "", "", "", 0, 0, "", [], "", 0, 0, 0, 0, @"C:\DSi-Inbox", false, "");
        var root = (IReadOnlyList<RemoteEntry>)[new("music", true, 0), new("photo", true, 0), new("books", true, 0), new("inbox", true, 0)];
        var album = (IReadOnlyList<RemoteEntry>)[
            new("Morning Walk", true, 0), new("01 새벽 정류장.flac", false, 28_431_002), new("02 Paper Lanterns.mp3", false, 7_912_448),
            new("03 바람이 지나간 자리 (Acoustic Version).flac", false, 41_220_118), new("04 Tin Roof Rain.mp3", false, 6_120_576), new("cover.jpg", false, 214_332)];
        var playing = off with
        {
            Listening = true, Connected = true, Paired = true, State = "연결됨", Peer = "192.168.0.31",
            Track = "바람이 지나간 자리 (Acoustic Version)", Artist = "가상의 밴드 · Imaginary Band", Playback = "재생 중 · 전체 반복",
            PositionMs = 83_000, DurationMs = 247_000, Folder = "music/Imaginary Band", Entries = album, LastResult = "곡 목록을 받았습니다",
        };

        void Shot(string name, LinkView view, int tab, bool small = false, bool publicOnly = false, string[]? queue = null, int select = -1)
        {
            using var link = new FormFakeLink { PublicOnly = publicOnly };
            link.Set(view);
            using var f = new LinkForm(link) { StartPosition = FormStartPosition.Manual, ShowInTaskbar = false };
            // Hidden: create every child handle without Show() or activation.
            typeof(Control).GetMethod("CreateControl", BindingFlags.Instance | BindingFlags.NonPublic, [typeof(bool)])!.Invoke(f, [true]);
            typeof(Form).GetMethod("OnLoad", BindingFlags.Instance | BindingFlags.NonPublic)!.Invoke(f, [EventArgs.Empty]);
            FormField<TabControl>(f, "_tabs").SelectedIndex = tab;
            if (queue is not null)
            {
                var q = FormField<ListView>(f, "_queue");
                foreach (var p in queue) q.Items.Add(new ListViewItem([Path.GetFileName(p), "8.4 MB", Path.GetDirectoryName(p) ?? ""]) { Tag = p });
            }
            link.Set(view); // through BeginInvoke like a worker update
            Pump();
            if (select >= 0) FormField<ListView>(f, "_remote").Items[select].Selected = true;
            if (small) f.Size = f.MinimumSize;
            f.PerformLayout();
            Pump();
            using var bmp = new Bitmap(f.Width, f.Height);
            f.DrawToBitmap(bmp, new Rectangle(Point.Empty, f.Size));
            var colors = new HashSet<int>();
            for (var y = bmp.Height / 8; y < bmp.Height * 7 / 8; y += 7)
                for (var x = 16; x < bmp.Width - 16; x += 7) colors.Add(bmp.GetPixel(x, y).ToArgb());
            if (colors.Count < 8) issues.Add($"{name}: 빈 화면 의심 (색 {colors.Count}개)");
            Audit(f, tab, view.Busy, small, name, issues);
            var adapters = FormField<ComboBox>(f, "_adapters");
            if ((!publicOnly && adapters.SelectedIndex < 0) || FormField<ComboBox>(f, "_target").SelectedIndex < 0)
                issues.Add($"{name}: 콤보 비어 있음 (주소 {adapters.Items.Count}개, 선택 {adapters.SelectedIndex})");
            if (view.Connected && tab == 2 && view.Entries.Count == 0 && link.Browses == 0) issues.Add($"{name}: 자동 목록 요청 없음");
            var file = Path.Combine(outputDir, name + ".png");
            bmp.Save(file);
            shots.Add(file);
        }

        Shot("form-01-new", off, 0);
        Shot("form-02-public-only", off, 0, publicOnly: true);
        Shot("form-03-listening", off with { Listening = true, Paired = true, State = "대기 중" }, 0);
        Shot("form-04-connected", playing, 0);
        Shot("form-05-receive-root", playing with { Folder = "", Entries = root, Track = "", Playback = "정지" }, 2);
        Shot("form-06-receive-album", playing, 2, select: 3);
        Shot("form-07-sending", playing with
        {
            Transfer = "Paper Lanterns.mp3 보내는 중", Completed = 3_145_728, Total = 7_912_448, BytesPerSecond = 612_000, Pending = 2, Busy = true,
            LastResult = "3개 중 1번째 전송",
        }, 1, queue: [@"D:\Music\Imaginary Band\04 Tin Roof Rain.mp3", @"D:\Music\Imaginary Band\05 Last Ferry.flac"]);
        Shot("form-08-small", playing, 2, small: true, select: 1);
        Shot("form-09-empty-browse", playing with { Entries = [], Folder = "" }, 2);
        Shot("wifi-demo", playing, 2, select: 3);

        var report = new StringBuilder();
        foreach (var s in shots) report.AppendLine("PNG " + s);
        foreach (var i in issues) report.AppendLine("ISSUE " + i);
        report.AppendLine(issues.Count == 0 ? "OK" : $"ISSUES {issues.Count}");
        File.WriteAllText(Path.Combine(outputDir, "form-smoke.txt"), report.ToString());
    }
}
