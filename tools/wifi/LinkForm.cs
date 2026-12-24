using System.ComponentModel;
using System.Diagnostics;
using System.Drawing.Drawing2D;
using System.Globalization;

namespace DsiMusic.Wifi;

internal sealed class LinkForm : Form
{
    private const string Caption = "DSi Fliptune Wi-Fi";
    private const string HotspotSettings = "ms-settings:network-mobilehotspot";

    private sealed record Choice(string Key, string Label)
    {
        public override string ToString() => Label;
    }

    private static readonly Choice[] Targets =
    [
        new("auto", "자동 분류 (확장자 기준)"),
        new("music", "음악 · music"),
        new("photo", "사진 · photo"),
        new("video", "영상 · video"),
        new("books", "책 · books"),
        new("documents", "문서 · documents"),
        new("inbox", "받은 파일 · inbox"),
        new(TransferPaths.Drawer, "서랍 · Drawer"),
    ];

    private readonly IDeviceLink _link;
    private readonly Container _components = new();
    private readonly ToolTip _tips;
    private readonly List<Label> _wraps = [];

    // Worker → UI hand-off: only the newest snapshot is applied.
    private LinkView? _latest;
    private int _posted;
    private bool _subscribed;

    private LinkView? _view;
    private IReadOnlyList<RemoteEntry>? _shownEntries;
    private string? _shownFolder;
    private bool _browsedWhileConnected;

    // Colors: dark "now playing" band, system colors elsewhere.
    private readonly bool _contrast = SystemInformation.HighContrast;
    private readonly Color _bandBack;
    private readonly Color _bandText;
    private readonly Color _bandDim;
    private readonly Color _accent;

    private readonly Font _baseFont = new("Malgun Gothic", 9F);
    private readonly Font _titleFont = new("Malgun Gothic", 13F, FontStyle.Bold);
    private readonly Font _strongFont = new("Malgun Gothic", 9F, FontStyle.Bold);
    private readonly Font _transportFont = new("Malgun Gothic", 9.5F);

    // Now playing
    private readonly Label _title = new();
    private readonly Label _artist = new();
    private readonly Label _badge = new();
    private readonly Meter _position = new();
    private readonly Label _time = new();
    private readonly Label _playback = new();
    private readonly List<Button> _transport = [];

    private readonly TabControl _tabs = new();
    private readonly TabPage _connectPage = new("연결");
    private readonly TabPage _sendPage = new("보내기");
    private readonly TabPage _receivePage = new("받기");

    // Connect
    private readonly ComboBox _adapters = new();
    private readonly Button _refreshAdapters = new();
    private readonly Button _listen = new();
    private readonly Label _listenState = new();
    private readonly Panel _publicHint = new();
    private readonly Label _publicHintText = new();
    private readonly LinkLabel _hotspotLink = new();
    private readonly Label _pairState = new();
    private readonly Button _pair = new();

    // Send
    private readonly DropZone _drop = new();
    private readonly ListView _queue = new();
    private readonly Button _addFiles = new();
    private readonly Button _removeFiles = new();
    private readonly Button _clearFiles = new();
    private readonly ComboBox _target = new();
    private readonly Button _send = new();

    // Receive
    private readonly Button _root = new();
    private readonly Button _up = new();
    private readonly Button _reload = new();
    private readonly Label _path = new();
    private readonly ListView _remote = new();
    private readonly TextBox _inbox = new();
    private readonly Button _changeInbox = new();
    private readonly Button _openInbox = new();
    private readonly Button _receive = new();
    private readonly Button _playOnDsi = new();
    private readonly Button _enqueue = new();

    // Transfer + status
    private readonly Label _transferName = new();
    private readonly ProgressBar _transferBar = new();
    private readonly Label _transferInfo = new();
    private readonly Button _cancel = new();
    private readonly StatusStrip _status = new();
    private readonly ToolStripStatusLabel _stState = new();
    private readonly ToolStripStatusLabel _stPeer = new();
    private readonly ToolStripStatusLabel _stResult = new();

    public LinkForm(IDeviceLink link)
    {
        ArgumentNullException.ThrowIfNull(link);
        _link = link;
        _tips = new ToolTip(_components) { ShowAlways = true };

        _bandBack = _contrast ? SystemColors.Window : Color.FromArgb(28, 31, 38);
        _bandText = _contrast ? SystemColors.WindowText : Color.FromArgb(242, 244, 248);
        _bandDim = _contrast ? SystemColors.GrayText : Color.FromArgb(160, 167, 182);
        _accent = _contrast ? SystemColors.Highlight : Color.FromArgb(64, 170, 255);

        SuspendLayout();
        AutoScaleDimensions = new SizeF(96F, 96F);
        AutoScaleMode = AutoScaleMode.Dpi;
        Font = _baseFont;
        Text = Caption;
        StartPosition = FormStartPosition.CenterScreen;
        ClientSize = new Size(814, 674);
        MinimumSize = new Size(720, 520);
        AllowDrop = true;
        if (!_contrast) BackColor = SystemColors.Control;

        var root = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 3, Margin = Padding.Empty, Padding = Padding.Empty };
        root.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100F));
        root.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        root.RowStyles.Add(new RowStyle(SizeType.Percent, 100F));
        root.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        root.Controls.Add(BuildNowPlaying(), 0, 0);

        _tabs.Dock = DockStyle.Fill;
        _tabs.Margin = new Padding(8, 8, 8, 0);
        _tabs.Padding = new Point(14, 4);
        _tabs.TabPages.AddRange([_connectPage, _sendPage, _receivePage]);
        BuildConnect();
        BuildSend();
        BuildReceive();
        root.Controls.Add(_tabs, 0, 1);
        root.Controls.Add(BuildTransfer(), 0, 2);

        _status.SizingGrip = true;
        _stState.Text = "서버 꺼짐";
        _stPeer.Text = "DSi 없음";
        _stPeer.BorderSides = ToolStripStatusLabelBorderSides.Left;
        _stResult.Spring = true;
        _stResult.TextAlign = ContentAlignment.MiddleLeft;
        _stResult.BorderSides = ToolStripStatusLabelBorderSides.Left;
        _status.Items.AddRange([_stState, _stPeer, _stResult]);

        Controls.Add(root);
        Controls.Add(_status);
        ResumeLayout(true);

        _tabs.SelectedIndexChanged += (_, _) => MaybeAutoBrowse();
        HookDrop(this);
        HookDrop(_sendPage);
        HookDrop(_drop);
        HookDrop(_queue);

        _link.Changed += OnLinkChanged;
        _subscribed = true;
    }

    // ───────────────────────────── layout ─────────────────────────────

    private TableLayoutPanel BuildNowPlaying()
    {
        var band = new TableLayoutPanel
        {
            Dock = DockStyle.Fill,
            AutoSize = true,
            AutoSizeMode = AutoSizeMode.GrowAndShrink,
            ColumnCount = 2,
            RowCount = 5,
            BackColor = _bandBack,
            Margin = Padding.Empty,
            Padding = new Padding(16, 12, 16, 10),
        };
        band.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100F));
        band.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        for (var i = 0; i < 5; i++) band.RowStyles.Add(new RowStyle(SizeType.AutoSize));

        Style(_title, _titleFont, _bandText, 30, "재생 중인 곡 없음");
        Style(_artist, _baseFont, _bandDim, 20, "DSi와 연결되면 곡 정보가 여기에 표시됩니다");
        _badge.AutoSize = true;
        _badge.Font = _strongFont;
        _badge.ForeColor = _bandDim;
        _badge.Anchor = AnchorStyles.Top | AnchorStyles.Right;
        _badge.Margin = new Padding(8, 6, 0, 0);
        _badge.Text = "○ 꺼짐";

        _position.Dock = DockStyle.Fill;
        _position.Height = 6;
        _position.Margin = new Padding(0, 8, 0, 4);
        _position.SetColors(_contrast ? SystemColors.ControlDark : Color.FromArgb(58, 63, 75), _accent);

        _time.AutoSize = true;
        _time.ForeColor = _bandDim;
        _time.Margin = Padding.Empty;
        _time.Text = "0:00 / 0:00";
        _playback.AutoSize = true;
        _playback.ForeColor = _bandDim;
        _playback.Anchor = AnchorStyles.Right;
        _playback.Margin = Padding.Empty;

        // Two non-wrapping groups: a wrapping FlowLayoutPanel measures itself at its
        // default width inside an auto-size row and leaves a tall empty band.
        var transport = new TableLayoutPanel
        {
            Dock = DockStyle.Fill,
            AutoSize = true,
            AutoSizeMode = AutoSizeMode.GrowAndShrink,
            ColumnCount = 2,
            RowCount = 1,
            Margin = new Padding(0, 8, 0, 0),
            BackColor = _bandBack,
        };
        transport.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100F));
        transport.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        var play = TransportGroup(AnchorStyles.Left);
        var modes = TransportGroup(AnchorStyles.Right);
        AddTransport(play, "|◀", Transport.Previous, "이전 곡");
        AddTransport(play, "◀◀10초", Transport.Back10, "10초 뒤로");
        AddTransport(play, "▶ 재생 / ❚❚", Transport.Toggle, "재생 · 일시 정지", wide: true);
        AddTransport(play, "10초▶▶", Transport.Ahead10, "10초 앞으로");
        AddTransport(play, "▶|", Transport.Next, "다음 곡");
        AddTransport(modes, "음량−", Transport.Quieter, "소리 줄이기");
        AddTransport(modes, "음량+", Transport.Louder, "소리 키우기");
        AddTransport(modes, "음소거", Transport.Mute, "음소거 켜기 · 끄기");
        AddTransport(modes, "반복", Transport.Repeat, "반복 방식 바꾸기", gap: 8);
        AddTransport(modes, "셔플", Transport.Shuffle, "무작위 재생 켜기 · 끄기");
        transport.Controls.Add(play, 0, 0);
        transport.Controls.Add(modes, 1, 0);

        band.Controls.Add(_title, 0, 0);
        band.Controls.Add(_badge, 1, 0);
        band.Controls.Add(_artist, 0, 1);
        band.SetColumnSpan(_artist, 2);
        band.Controls.Add(_position, 0, 2);
        band.SetColumnSpan(_position, 2);
        band.Controls.Add(_time, 0, 3);
        band.Controls.Add(_playback, 1, 3);
        band.Controls.Add(transport, 0, 4);
        band.SetColumnSpan(transport, 2);
        return band;
    }

    private static void Style(Label label, Font font, Color color, int height, string text)
    {
        label.AutoSize = false;
        label.AutoEllipsis = true;
        label.Dock = DockStyle.Fill;
        label.Height = height;
        label.Font = font;
        label.ForeColor = color;
        label.Margin = Padding.Empty;
        label.TextAlign = ContentAlignment.MiddleLeft;
        label.UseMnemonic = false;
        label.Text = text;
    }

    private FlowLayoutPanel TransportGroup(AnchorStyles anchor) => new()
    {
        AutoSize = true,
        AutoSizeMode = AutoSizeMode.GrowAndShrink,
        WrapContents = false,
        Anchor = anchor,
        Margin = Padding.Empty,
        BackColor = _bandBack,
    };

    private void AddTransport(FlowLayoutPanel host, string text, Transport command, string tip, bool wide = false, int gap = 0)
    {
        var b = new Button
        {
            Text = text,
            AutoSize = true,
            AutoSizeMode = AutoSizeMode.GrowAndShrink,
            MinimumSize = new Size(wide ? 96 : 40, 30),
            Padding = new Padding(2, 0, 2, 0),
            Margin = new Padding(gap, 0, 4, 0),
            Font = _transportFont,
            Enabled = false,
            UseMnemonic = false,
            Tag = command,
        };
        if (!_contrast)
        {
            b.FlatStyle = FlatStyle.Flat;
            b.BackColor = wide ? _accent : Color.FromArgb(46, 51, 62);
            b.ForeColor = wide ? Color.FromArgb(10, 20, 32) : _bandText;
            b.FlatAppearance.BorderColor = wide ? _accent : Color.FromArgb(70, 76, 90);
            b.FlatAppearance.MouseOverBackColor = wide ? Color.FromArgb(110, 192, 255) : Color.FromArgb(62, 68, 82);
            b.FlatAppearance.MouseDownBackColor = wide ? Color.FromArgb(40, 140, 225) : Color.FromArgb(78, 85, 100);
            var back = b.BackColor;
            var off = Color.FromArgb(38, 42, 51);
            b.EnabledChanged += (_, _) =>
            {
                b.BackColor = b.Enabled ? back : off;
                b.FlatAppearance.BorderColor = b.Enabled ? (wide ? _accent : Color.FromArgb(70, 76, 90)) : Color.FromArgb(52, 57, 68);
            };
            b.BackColor = off;
            b.FlatAppearance.BorderColor = Color.FromArgb(52, 57, 68);
        }
        b.Click += (_, _) => Run("재생 조작", () => _link.Control(command));
        _tips.SetToolTip(b, tip);
        b.AccessibleName = tip;
        _transport.Add(b);
        host.Controls.Add(b);
    }

    private static TableLayoutPanel Stack(int rows)
    {
        var t = new TableLayoutPanel
        {
            Dock = DockStyle.Top,
            AutoSize = true,
            AutoSizeMode = AutoSizeMode.GrowAndShrink,
            ColumnCount = 1,
            RowCount = rows,
        };
        t.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100F));
        for (var i = 0; i < rows; i++) t.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        return t;
    }

    private static GroupBox Group(string title, Control body)
    {
        var g = new GroupBox
        {
            Text = title,
            Dock = DockStyle.Fill,
            AutoSize = true,
            AutoSizeMode = AutoSizeMode.GrowAndShrink,
            Padding = new Padding(10, 6, 10, 8),
            Margin = new Padding(0, 0, 0, 10),
        };
        body.Dock = DockStyle.Fill;
        g.Controls.Add(body);
        return g;
    }

    private Label Wrap(string text, Color? color = null)
    {
        var l = new Label
        {
            AutoSize = true,
            Text = text,
            UseMnemonic = false,
            Margin = new Padding(0, 2, 0, 6),
        };
        if (color is { } c) l.ForeColor = c;
        _wraps.Add(l);
        return l;
    }

    private void BuildConnect()
    {
        _connectPage.AutoScroll = true;
        _connectPage.Padding = new Padding(10);
        _connectPage.UseVisualStyleBackColor = true;
        _connectPage.SizeChanged += (_, _) => FitWraps();

        var page = Stack(3);

        // 1. Network
        var net = Stack(4);
        var row = new TableLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, ColumnCount = 4, RowCount = 1, Margin = Padding.Empty };
        row.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        row.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100F));
        row.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        row.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        var adapterLabel = new Label { Text = "이 PC 주소", AutoSize = true, Anchor = AnchorStyles.Left, Margin = new Padding(0, 0, 8, 0) };
        _adapters.DropDownStyle = ComboBoxStyle.DropDownList;
        _adapters.Dock = DockStyle.Fill;
        _adapters.MinimumSize = new Size(160, 0);
        _adapters.Margin = new Padding(0, 3, 6, 3);
        _adapters.AccessibleName = "이 PC의 사설 IPv4 주소";
        _adapters.SelectedIndexChanged += (_, _) => UpdateListenButton();
        Btn(_refreshAdapters, "새로고침", () => RefreshAdapters(report: true));
        _tips.SetToolTip(_refreshAdapters, "네트워크 어댑터 목록을 다시 읽습니다");
        Btn(_listen, "대기 시작", ToggleListen, min: 104);
        _listen.Font = _strongFont;
        row.Controls.Add(adapterLabel, 0, 0);
        row.Controls.Add(_adapters, 1, 0);
        row.Controls.Add(_refreshAdapters, 2, 0);
        row.Controls.Add(_listen, 3, 0);
        net.Controls.Add(row, 0, 0);
        _listenState.AutoSize = true;
        _listenState.UseMnemonic = false;
        _listenState.Margin = new Padding(0, 6, 0, 4);
        _wraps.Add(_listenState);
        _listenState.Text = "서버가 꺼져 있습니다. DSi와 같은 공유기·핫스팟에 연결된 주소를 고른 뒤 ‘대기 시작’을 누르세요.";
        net.Controls.Add(_listenState, 0, 1);

        // Public-only guidance (shown only when no private IPv4 exists)
        var hint = Stack(2);
        hint.Dock = DockStyle.Fill;
        hint.Margin = Padding.Empty;
        _publicHintText.AutoSize = true;
        _publicHintText.UseMnemonic = false;
        _publicHintText.Margin = new Padding(0, 0, 0, 4);
        _wraps.Add(_publicHintText);
        _hotspotLink.AutoSize = true;
        _hotspotLink.Text = "모바일 핫스팟 설정";
        _hotspotLink.Margin = Padding.Empty;
        _hotspotLink.LinkClicked += (_, _) => OpenSettings(HotspotSettings);
        var wifiSettings = new LinkLabel { AutoSize=true, Text="Windows Wi-Fi 설정", Margin=new Padding(0,0,18,0) };
        wifiSettings.LinkClicked += (_, _) => OpenSettings("ms-settings:network-wifi");
        var links = new FlowLayoutPanel { AutoSize=true, Dock=DockStyle.Fill, Margin=Padding.Empty };
        links.Controls.AddRange([wifiSettings,_hotspotLink]);
        hint.Controls.Add(_publicHintText, 0, 0);
        hint.Controls.Add(links, 0, 1);
        _publicHint.Dock = DockStyle.Fill;
        _publicHint.AutoSize = true;
        _publicHint.AutoSizeMode = AutoSizeMode.GrowAndShrink;
        _publicHint.Padding = new Padding(10, 8, 10, 8);
        _publicHint.Margin = new Padding(0, 4, 0, 0);
        _publicHint.BackColor = _contrast ? SystemColors.Info : Color.FromArgb(255, 246, 214);
        _publicHint.ForeColor = _contrast ? SystemColors.InfoText : Color.FromArgb(70, 52, 0);
        _publicHint.Controls.Add(hint);
        _publicHint.Visible = false;
        net.Controls.Add(_publicHint, 0, 2);
        page.Controls.Add(Group("1. PC 네트워크와 대기", net), 0, 0);

        // 2. Pairing
        var pair = Stack(3);
        pair.Controls.Add(Wrap("새 카드는 Wi-Fi판 설치 후 한 번만 등록하세요. 이미 이 PC에 등록한 카드는 바로 DSi에 꽂으면 됩니다."), 0, 0);
        var pairRow = new FlowLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, WrapContents = true, Margin = Padding.Empty };
        Btn(_pair, "SD 카드 등록 · 확인…", PairWithCard, min: 180);
        _pairState.AutoSize = true;
        _pairState.Anchor = AnchorStyles.Left;
        _pairState.Margin = new Padding(10, 9, 0, 0);
        _pairState.Font = _strongFont;
        _pairState.Text = "등록 전";
        pairRow.Controls.Add(_pair);
        pairRow.Controls.Add(_pairState);
        pair.Controls.Add(pairRow, 0, 1);
        page.Controls.Add(Group("2. SD 카드 등록", pair), 0, 1);

        // 3. DSi Wi-Fi registration
        var wps = Stack(1);
        wps.Controls.Add(Wrap(
            "① 공유기는 2.4 GHz · WPA2-PSK(AES)로 설정하세요. PC는 같은 공유기에 유선으로 연결해도 됩니다.\n" +
            "② DSi 본체 설정 → 인터넷 → 접속 설정 → 고급 설정으로 들어가 비어 있는 접속 4·5·6 중 하나를 고릅니다.\n" +
            "③ WPS 버튼 방식을 고르고 공유기의 WPS 버튼을 누릅니다. 핫스팟은 본체에서 직접 등록합니다.\n" +
            "④ 접속 테스트가 끝나면 PC에서 ‘대기 시작’을 누르고 Wi-Fi판에서 X → Y → A를 누릅니다."), 0, 0);
        page.Controls.Add(Group("3. DSi에 Wi-Fi 등록하기 (WPS)", wps), 0, 2);

        _connectPage.Controls.Add(page);
    }

    private void BuildSend()
    {
        _sendPage.Padding = new Padding(10);
        _sendPage.UseVisualStyleBackColor = true;
        _sendPage.AllowDrop = true;

        var t = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 3, Margin = Padding.Empty };
        t.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100F));
        t.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        t.RowStyles.Add(new RowStyle(SizeType.Percent, 100F));
        t.RowStyles.Add(new RowStyle(SizeType.AutoSize));

        _drop.Dock = DockStyle.Fill;
        _drop.Height = 74;
        _drop.Margin = new Padding(0, 0, 0, 8);
        _drop.Text = "보낼 파일을 여기에 끌어다 놓으세요\nMP3 · FLAC · 사진 · 영상 · 책 · 문서";
        _drop.AllowDrop = true;
        _drop.SetAccent(_contrast ? SystemColors.Highlight : Color.FromArgb(40, 140, 225));
        _drop.Click += (_, _) => AddFilesDialog();
        _tips.SetToolTip(_drop, "클릭하면 파일을 고를 수 있습니다");

        _queue.Dock = DockStyle.Fill;
        _queue.View = View.Details;
        _queue.FullRowSelect = true;
        _queue.HideSelection = false;
        _queue.MultiSelect = true;
        _queue.AllowDrop = true;
        _queue.Margin = new Padding(0, 0, 0, 8);
        _queue.Columns.Add("파일", 260);
        _queue.Columns.Add("크기", 80, HorizontalAlignment.Right);
        _queue.Columns.Add("위치", 260);
        _queue.AccessibleName = "보낼 파일 목록";
        _queue.SelectedIndexChanged += (_, _) => UpdateSendButtons();
        _queue.KeyDown += (_, e) => { if (e.KeyCode == Keys.Delete) RemoveSelectedQueue(); };

        var bar = new TableLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, ColumnCount = 7, RowCount = 1, Margin = Padding.Empty };
        for (var i = 0; i < 7; i++)
            bar.ColumnStyles.Add(i == 3 ? new ColumnStyle(SizeType.Percent, 100F) : new ColumnStyle(SizeType.AutoSize));
        Btn(_addFiles, "파일 추가…", AddFilesDialog);
        Btn(_removeFiles, "선택 빼기", RemoveSelectedQueue);
        Btn(_clearFiles, "모두 비우기", () => { _queue.Items.Clear(); UpdateSendButtons(); });
        var targetLabel = new Label { Text = "보낼 곳", AutoSize = true, Anchor = AnchorStyles.Left, Margin = new Padding(0, 0, 6, 0) };
        _target.DropDownStyle = ComboBoxStyle.DropDownList;
        _target.Items.AddRange(Targets);
        _target.SelectedIndex = 0;
        _target.Width = 170;
        _target.Anchor = AnchorStyles.Left;
        _target.Margin = new Padding(0, 0, 6, 0);
        _target.AccessibleName = "보낼 곳";
        Btn(_send, "DSi로 보내기", SendQueued, min: 110);
        _send.Font = _strongFont;
        _send.Margin = new Padding(0, 3, 0, 3);
        bar.Controls.Add(_addFiles, 0, 0);
        bar.Controls.Add(_removeFiles, 1, 0);
        bar.Controls.Add(_clearFiles, 2, 0);
        bar.Controls.Add(targetLabel, 4, 0);
        bar.Controls.Add(_target, 5, 0);
        bar.Controls.Add(_send, 6, 0);

        t.Controls.Add(_drop, 0, 0);
        t.Controls.Add(_queue, 0, 1);
        t.Controls.Add(bar, 0, 2);
        _sendPage.Controls.Add(t);
        UpdateSendButtons();
    }

    private void BuildReceive()
    {
        _receivePage.Padding = new Padding(10);
        _receivePage.UseVisualStyleBackColor = true;

        var t = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 3, Margin = Padding.Empty };
        t.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100F));
        t.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        t.RowStyles.Add(new RowStyle(SizeType.Percent, 100F));
        t.RowStyles.Add(new RowStyle(SizeType.AutoSize));

        var nav = new TableLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, ColumnCount = 6, RowCount = 1, Margin = new Padding(0, 0, 0, 6) };
        nav.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        nav.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        nav.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        nav.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100F));
        Btn(_root, "루트", () => Browse(""), min: 64);
        Btn(_up, "↑ 상위", BrowseUp, min: 64);
        Btn(_reload, "새로 고침", () => Browse(_view?.Folder ?? ""));
        _path.AutoSize = false;
        _path.Anchor = AnchorStyles.Left | AnchorStyles.Right;
        _path.Height = 20;
        _path.AutoEllipsis = true;
        _path.TextAlign = ContentAlignment.MiddleLeft;
        _path.UseMnemonic = false;
        _path.Font = _strongFont;
        _path.Margin = new Padding(6, 0, 0, 0);
        _path.Text = "DSi:/";
        nav.Controls.Add(_root, 0, 0);
        nav.Controls.Add(_up, 1, 0);
        nav.Controls.Add(_reload, 2, 0);
        nav.Controls.Add(_path, 3, 0);
        nav.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        nav.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        Btn(_playOnDsi,"DSi에서 재생",() => SelectTracks(true),min:96);
        Btn(_enqueue,"대기열 추가",() => SelectTracks(false),min:88);
        nav.Controls.Add(_playOnDsi, 4, 0);
        nav.Controls.Add(_enqueue, 5, 0);
        _tips.SetToolTip(_playOnDsi,"선택한 MP3 또는 FLAC을 DSi에서 재생합니다");
        _tips.SetToolTip(_enqueue,"선택한 곡을 DSi 대기열 끝에 추가합니다");

        _remote.Dock = DockStyle.Fill;
        _remote.View = View.Details;
        _remote.FullRowSelect = true;
        _remote.HideSelection = false;
        _remote.MultiSelect = true;
        _remote.Margin = new Padding(0, 0, 0, 8);
        _remote.Columns.Add("이름", 320);
        _remote.Columns.Add("종류", 110);
        _remote.Columns.Add("크기", 90, HorizontalAlignment.Right);
        _remote.AccessibleName = "DSi 파일 목록";
        _remote.SelectedIndexChanged += (_, _) => UpdateRemoteButtons();
        _remote.ItemActivate += (_, _) => OpenRemoteItem();
        _remote.KeyDown += (_, e) =>
        {
            if (e.KeyCode == Keys.Back) { BrowseUp(); e.Handled = true; }
            else if (e.KeyCode == Keys.F5) { Browse(_view?.Folder ?? ""); e.Handled = true; }
        };

        var save = new TableLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, ColumnCount = 5, RowCount = 1, Margin = Padding.Empty };
        save.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        save.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100F));
        save.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        save.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        save.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        var saveLabel = new Label { Text = "저장 폴더", AutoSize = true, Anchor = AnchorStyles.Left, Margin = new Padding(0, 0, 6, 0) };
        _inbox.ReadOnly = true;
        _inbox.Dock = DockStyle.Fill;
        _inbox.Margin = new Padding(0, 5, 6, 3);
        _inbox.AccessibleName = "받은 파일 저장 폴더";
        Btn(_changeInbox, "바꾸기…", ChangeInbox, min: 64);
        Btn(_openInbox, "열기", OpenInbox, min: 56);
        Btn(_receive, "선택 받기", ReceiveSelected, min: 100);
        _receive.Font = _strongFont;
        save.Controls.Add(saveLabel, 0, 0);
        save.Controls.Add(_inbox, 1, 0);
        save.Controls.Add(_changeInbox, 2, 0);
        save.Controls.Add(_openInbox, 3, 0);
        save.Controls.Add(_receive, 4, 0);

        t.Controls.Add(nav, 0, 0);
        t.Controls.Add(_remote, 0, 1);
        t.Controls.Add(save, 0, 2);
        _receivePage.Controls.Add(t);
    }

    private TableLayoutPanel BuildTransfer()
    {
        var t = new TableLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink,
            ColumnCount = 3, RowCount = 2, Margin = new Padding(8, 6, 8, 6) };
        t.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100F));
        t.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        t.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        t.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        t.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        _transferName.AutoSize = false;
        _transferName.Anchor = AnchorStyles.Left | AnchorStyles.Right;
        _transferName.Height = 20;
        _transferName.AutoEllipsis = true;
        _transferName.TextAlign = ContentAlignment.MiddleLeft;
        _transferName.UseMnemonic = false;
        _transferName.Text = "전송 없음";
        _transferBar.Height = 8;
        _transferBar.Maximum = 1000;
        _transferBar.Anchor = AnchorStyles.Left | AnchorStyles.Right;
        _transferBar.Margin = new Padding(2, 1, 8, 2);
        _transferInfo.AutoSize = true;
        _transferInfo.Anchor = AnchorStyles.Left;
        _transferInfo.Margin = new Padding(0, 0, 8, 0);
        _transferInfo.Text = "";
        Btn(_cancel, "전송 취소", () => Run("전송 취소", _link.Cancel), min: 84);
        _tips.SetToolTip(_cancel, "진행 중인 전송을 멈추고 대기 중인 작업을 모두 비웁니다");
        t.Controls.Add(_transferName, 0, 0);
        t.Controls.Add(_transferInfo, 1, 0);
        t.Controls.Add(_transferBar, 0, 1);
        t.SetColumnSpan(_transferBar, 2);
        t.Controls.Add(_cancel, 2, 0);
        t.SetRowSpan(_cancel, 2);
        return t;
    }

    private static void Btn(Button b, string text, Action click, int min = 76)
    {
        b.Text = text;
        b.AutoSize = true;
        b.AutoSizeMode = AutoSizeMode.GrowAndShrink;
        b.MinimumSize = new Size(min, 28);
        b.Padding = new Padding(6, 0, 6, 0);
        b.Margin = new Padding(0, 3, 6, 3);
        b.UseVisualStyleBackColor = true;
        b.UseMnemonic = false;
        b.Click += (_, _) => click();
    }

    private void FitWraps()
    {
        var width = Math.Max(LogicalToDeviceUnits(160), _connectPage.ClientSize.Width - LogicalToDeviceUnits(64));
        foreach (var l in _wraps)
        {
            var size = new Size(width, 0);
            if (l.MaximumSize != size) l.MaximumSize = size;
        }
    }

    // ───────────────────────────── lifetime ─────────────────────────────

    protected override void OnLoad(EventArgs e)
    {
        base.OnLoad(e);
        FitWraps();
        RefreshAdapters(report: false);
        try
        {
            Apply(Volatile.Read(ref _latest) ?? _link.View);
        }
        catch (Exception ex)
        {
            _stResult.Text = "상태를 읽지 못했습니다: " + ex.Message;
        }
    }

    protected override void OnDpiChanged(DpiChangedEventArgs e)
    {
        base.OnDpiChanged(e);
        FitWraps();
    }

    protected override void OnFormClosed(FormClosedEventArgs e)
    {
        Unsubscribe();
        base.OnFormClosed(e);
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing)
        {
            Unsubscribe();
            _components.Dispose();
        }
        base.Dispose(disposing);
        if (disposing)
        {
            _baseFont.Dispose();
            _titleFont.Dispose();
            _strongFont.Dispose();
            _transportFont.Dispose();
        }
    }

    private void Unsubscribe()
    {
        if (!_subscribed) return;
        _subscribed = false;
        _link.Changed -= OnLinkChanged;
    }

    // May run on a worker thread.
    private void OnLinkChanged(LinkView view)
    {
        Volatile.Write(ref _latest, view);
        if (Interlocked.Exchange(ref _posted, 1) != 0) return;
        if (!IsHandleCreated || IsDisposed || Disposing)
        {
            Volatile.Write(ref _posted, 0); // OnLoad picks up _latest
            return;
        }
        try
        {
            BeginInvoke(new Action(Flush));
        }
        catch (InvalidOperationException)
        {
            Volatile.Write(ref _posted, 0);
        }
    }

    private void Flush()
    {
        Volatile.Write(ref _posted, 0);
        if (IsDisposed || Disposing) return;
        if (Volatile.Read(ref _latest) is { } v) Apply(v);
    }

    // ───────────────────────────── view ─────────────────────────────

    private void Apply(LinkView v)
    {
        var was = _view;
        _view = v;

        // Now playing
        var hasTrack = v.Connected && !string.IsNullOrWhiteSpace(v.Track);
        Set(_title, hasTrack ? v.Track : v.Connected ? "재생 중인 곡 없음" : "DSi 연결 대기");
        Set(_artist, hasTrack && !string.IsNullOrWhiteSpace(v.Artist) ? v.Artist
            : v.Connected ? "받기 탭에서 카드의 MP3나 FLAC을 골라 재생할 수 있습니다" : "DSi와 연결되면 곡 정보가 여기에 표시됩니다");
        _title.ForeColor = hasTrack ? _bandText : _bandDim;
        Set(_badge, v.Connected ? "● 연결됨" : v.Listening ? "◌ 대기 중" : "○ 꺼짐");
        _badge.ForeColor = v.Connected ? (_contrast ? SystemColors.Highlight : Color.FromArgb(96, 214, 150)) : _bandDim;
        _position.SetFraction(v.DurationMs == 0 ? 0F : Math.Clamp((float)v.PositionMs / v.DurationMs, 0F, 1F));
        Set(_time, $"{Clock(v.PositionMs)} / {Clock(v.DurationMs)}");
        Set(_playback, v.Connected ? v.Playback : "");
        foreach (var b in _transport) b.Enabled = v.Connected && !v.Busy;

        // Connection
        _adapters.Enabled = !v.Listening;
        _refreshAdapters.Enabled = !v.Listening;
        UpdateListenButton();
        var address = (_adapters.SelectedItem as Adapter)?.Address.ToString();
        Set(_listenState,
            v.Connected ? $"DSi와 연결되었습니다 ({Fallback(v.Peer, "주소 알 수 없음")}). 보내기·받기 탭과 위쪽 재생 버튼을 쓸 수 있습니다."
            : v.Listening ? $"DSi를 기다리는 중입니다{(address is null ? "" : $" · PC 주소 {address}")}. DSi Fliptune에서 X → Y → A를 누르세요."
            : "서버가 꺼져 있습니다. DSi와 같은 공유기·핫스팟에 연결된 주소를 고른 뒤 ‘대기 시작’을 누르세요.");
        Set(_pairState, v.Paired ? "이 PC 등록됨" : "등록 전");
        _pairState.ForeColor = v.Paired ? (_contrast ? SystemColors.Highlight : Color.FromArgb(20, 130, 70)) : SystemColors.GrayText;
        _pair.Enabled = !v.Listening;

        // Remote list: rebuild only when the snapshot list instance or folder changes.
        if (!ReferenceEquals(v.Entries, _shownEntries) || !string.Equals(v.Folder, _shownFolder, StringComparison.Ordinal))
            ShowEntries(v);
        Set(_path, !v.Connected ? "DSi 연결 대기" : v.Listing ? "목록을 불러오는 중…" :
            "DSi:/" + v.Folder + (v.Entries.Count==0 ? "  ·  표시할 항목 없음" : ""));
        _tips.SetToolTip(_path, v.Connected && !v.Listing && v.Entries.Count==0 ?
            "보내기 탭에서 파일을 전송하면 폴더가 만들어집니다." : "DSi:/" + v.Folder);
        Set(_inbox, v.Inbox);
        if (!v.Connected) _browsedWhileConnected = false;
        UpdateRemoteButtons();
        UpdateSendButtons();

        // Transfer
        var active = v.Busy || v.Pending > 0 || !string.IsNullOrEmpty(v.Transfer);
        Set(_transferName, string.IsNullOrEmpty(v.Transfer)
            ? (v.Busy ? "작업 중…" : "전송 없음")
            : v.Transfer);
        _transferBar.Visible = active;
        _tips.SetToolTip(_transferName, v.Transfer);
        if (v.Total > 0)
        {
            if (_transferBar.Style != ProgressBarStyle.Continuous) _transferBar.Style = ProgressBarStyle.Continuous;
            _transferBar.Value = (int)Math.Clamp(v.Completed * 1000 / v.Total, 0, 1000);
        }
        else if (v.Busy)
        {
            if (_transferBar.Style != ProgressBarStyle.Marquee) _transferBar.Style = ProgressBarStyle.Marquee;
        }
        else
        {
            if (_transferBar.Style != ProgressBarStyle.Continuous) _transferBar.Style = ProgressBarStyle.Continuous;
            _transferBar.Value = 0;
        }
        Set(_transferInfo, active ? TransferInfo(v) : "");
        _cancel.Enabled = v.Busy || v.Pending > 0;

        // Status strip
        _stState.Text = Fallback(v.State, v.Connected ? "연결됨" : v.Listening ? "대기 중" : "서버 꺼짐");
        _stPeer.Text = v.Connected ? "DSi " + Fallback(v.Peer, "연결됨") : "DSi 없음";
        _stResult.Text = v.LastResult;
        _stResult.ToolTipText = v.LastResult;

        if (v.Connected && (was is null || !was.Connected)) MaybeAutoBrowse();
    }

    private void ShowEntries(LinkView v)
    {
        var sameFolder = string.Equals(v.Folder, _shownFolder, StringComparison.Ordinal);
        var keep = new HashSet<string>(StringComparer.Ordinal);
        string? focused = null;
        if (sameFolder)
        {
            foreach (ListViewItem item in _remote.SelectedItems) keep.Add(item.Name);
            focused = _remote.FocusedItem?.Name;
        }

        _remote.BeginUpdate();
        try
        {
            _remote.Items.Clear();
            var items = new ListViewItem[v.Entries.Count];
            for (var i = 0; i < items.Length; i++)
            {
                var e = v.Entries[i];
                items[i] = new ListViewItem([e.Directory ? e.Name + "/" : e.Name, Kind(e), e.Directory ? "" : Bytes(e.Size)]) { Tag = e, Name = e.Name };
            }
            _remote.Items.AddRange(items);
            foreach (var item in items)
            {
                if (keep.Contains(item.Name)) item.Selected = true;
                if (focused is not null && item.Name == focused) item.Focused = true;
            }
        }
        finally
        {
            _remote.EndUpdate();
        }
        _shownEntries = v.Entries;
        _shownFolder = v.Folder;
    }

    private void UpdateListenButton()
    {
        var v = _view;
        var listening = v?.Listening == true;
        Set(_listen, listening ? "대기 중지" : "대기 시작");
        _listen.Enabled = listening || (_view?.Paired == true && _adapters.SelectedItem is Adapter);
    }

    private void UpdateSendButtons()
    {
        var connected = _view?.Connected == true;
        _removeFiles.Enabled = _queue.SelectedItems.Count > 0;
        _clearFiles.Enabled = _queue.Items.Count > 0;
        _send.Enabled = connected && _queue.Items.Count > 0;
        Set(_send, _queue.Items.Count > 1 ? $"DSi로 보내기 ({_queue.Items.Count})" : "DSi로 보내기");
    }

    private void UpdateRemoteButtons()
    {
        var v = _view;
        var connected = v?.Connected == true;
        _root.Enabled = connected;
        _reload.Enabled = connected;
        _up.Enabled = connected && !string.IsNullOrEmpty(v?.Folder);
        _remote.Enabled = connected;
        var n = _remote.SelectedItems.Count;
        bool file = connected && n>0 && !_remote.SelectedItems.Cast<ListViewItem>()
            .Any(i => i.Tag is not RemoteEntry { Directory:false });
        _receive.Enabled = file;
        bool music = file && v?.Busy == false && _remote.SelectedItems.Cast<ListViewItem>()
            .All(i => TransferPaths.Playable(((RemoteEntry)i.Tag!).Name));
        _playOnDsi.Enabled = music && n==1;
        _enqueue.Enabled = music;
        Set(_receive, n > 1 ? $"선택 받기 ({n})" : "선택 받기");
        _openInbox.Enabled = !string.IsNullOrEmpty(v?.Inbox);
    }

    // ───────────────────────────── actions ─────────────────────────────

    private void RefreshAdapters(bool report)
    {
        IReadOnlyList<Adapter> all;
        try
        {
            all = _link.Adapters();
        }
        catch (Exception ex)
        {
            if (report) Fail("네트워크 목록 확인", ex);
            else _stResult.Text = "네트워크 목록을 읽지 못했습니다: " + ex.Message;
            all = [];
        }

        var previous = (_adapters.SelectedItem as Adapter)?.Address;
        var usable = all.Where(a => PrivateLan.IsPrivate(a.Address)).ToList();
        _adapters.BeginUpdate();
        _adapters.Items.Clear();
        foreach (var a in usable) _adapters.Items.Add(a);
        var index = previous is null ? -1 : usable.FindIndex(a => a.Address.Equals(previous));
        _adapters.SelectedIndex = index >= 0 ? index : usable.Count > 0 ? 0 : -1;
        _adapters.EndUpdate();

        _publicHint.Visible = usable.Count == 0;
        _publicHintText.Text = "사설망을 찾지 못했습니다. 같은 공유기 또는 2.4 GHz WPA2 핫스팟에 연결한 뒤 새로고침하세요.";
        _listenState.Visible = usable.Count != 0;
        UpdateListenButton();
    }

    private void ToggleListen()
    {
        if (_view?.Listening == true)
        {
            Run("대기 중지", _link.Stop);
            return;
        }
        if (_adapters.SelectedItem is not Adapter adapter)
        {
            MessageBox.Show(this, "DSi와 같은 네트워크에 있는 PC 주소를 먼저 고르세요.", Caption, MessageBoxButtons.OK, MessageBoxIcon.Information);
            return;
        }
        Run("대기 시작", () => _link.Start(adapter));
    }

    private void OpenSettings(string uri)
    {
        try
        {
            using var _ = Process.Start(new ProcessStartInfo(uri) { UseShellExecute = true });
        }
        catch (Exception ex)
        {
            Fail("네트워크 설정 열기", ex);
        }
    }

    private void PairWithCard()
    {
        using var dialog = new FolderBrowserDialog
        {
            Description = "DSi SD 카드의 맨 위(루트) 폴더를 고르세요",
            UseDescriptionForTitle = true,
            ShowNewFolderButton = false,
        };
        if (dialog.ShowDialog(this) != DialogResult.OK || string.IsNullOrEmpty(dialog.SelectedPath)) return;
        var path = dialog.SelectedPath;
        var root = Path.GetPathRoot(path);
        if (!string.Equals(Path.TrimEndingDirectorySeparator(path), Path.TrimEndingDirectorySeparator(root ?? ""), StringComparison.OrdinalIgnoreCase))
        {
            MessageBox.Show(this,"Wi-Fi판을 설치한 SD 카드의 맨 위 폴더를 선택해 주세요.",Caption);
            return;
        }
        Run("카드 페어링", () => _link.Pair(path));
    }

    private void HookDrop(Control c)
    {
        c.AllowDrop = true;
        c.DragEnter += OnDragEnter;
        c.DragOver += OnDragEnter;
        c.DragLeave += (_, _) => _drop.SetHot(false);
        c.DragDrop += OnDragDrop;
    }

    private void OnDragEnter(object? sender, DragEventArgs e)
    {
        var ok = e.Data?.GetDataPresent(DataFormats.FileDrop) == true;
        e.Effect = ok ? DragDropEffects.Copy : DragDropEffects.None;
        _drop.SetHot(ok);
    }

    private void OnDragDrop(object? sender, DragEventArgs e)
    {
        _drop.SetHot(false);
        if (e.Data?.GetData(DataFormats.FileDrop) is not string[] paths) return;
        if (_tabs.SelectedTab != _sendPage) _tabs.SelectedTab = _sendPage;
        AddToQueue(paths);
    }

    private void AddFilesDialog()
    {
        using var dialog = new OpenFileDialog
        {
            Title = "DSi로 보낼 파일 고르기",
            Multiselect = true,
            Filter = "지원 파일|*.mp3;*.flac;*.wav;*.ogg;*.opus;*.m4a;*.aac;*.wma;*.wv;*.ape;*.mid;*.mod;*.xm;*.s3m;*.it;*.nsf;*.vgm;*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.mp4;*.avi;*.txt;*.epub;*.pdf|음악 (MP3, FLAC 등)|*.mp3;*.flac;*.wav;*.ogg;*.opus;*.m4a;*.aac;*.wma;*.wv;*.ape;*.mid;*.mod;*.xm;*.s3m;*.it;*.nsf;*.vgm|모든 파일|*.*",
        };
        if (dialog.ShowDialog(this) == DialogResult.OK) AddToQueue(dialog.FileNames);
    }

    private void AddToQueue(IEnumerable<string> paths)
    {
        var existing = new HashSet<string>(_queue.Items.Cast<ListViewItem>().Select(i => (string)i.Tag!), StringComparer.OrdinalIgnoreCase);
        var skipped = 0;
        _queue.BeginUpdate();
        try
        {
            foreach (var path in paths)
            {
                if (!File.Exists(path)) { skipped++; continue; }
                if (!existing.Add(path)) continue;
                string size;
                try { size = Bytes(new FileInfo(path).Length); }
                catch (Exception) { size = ""; }
                _queue.Items.Add(new ListViewItem([Path.GetFileName(path), size, Path.GetDirectoryName(path) ?? ""]) { Tag = path, ToolTipText = path });
            }
        }
        finally
        {
            _queue.EndUpdate();
        }
        UpdateSendButtons();
        if (skipped > 0)
            _stResult.Text = $"폴더나 찾을 수 없는 항목 {skipped}개는 빼고 추가했습니다. 폴더 안의 파일을 직접 골라 주세요.";
    }

    private void RemoveSelectedQueue()
    {
        _queue.BeginUpdate();
        foreach (ListViewItem item in _queue.SelectedItems.Cast<ListViewItem>().ToList()) _queue.Items.Remove(item);
        _queue.EndUpdate();
        UpdateSendButtons();
    }

    private void SendQueued()
    {
        if (_queue.Items.Count == 0) return;
        var files = _queue.Items.Cast<ListViewItem>().Select(i => (string)i.Tag!).ToArray();
        var target = (_target.SelectedItem as Choice)?.Key ?? "auto";
        if (Run("파일 보내기", () => _link.Send(files, target)))
        {
            _queue.Items.Clear();
            UpdateSendButtons();
        }
    }

    private void Browse(string folder) => Run("목록 불러오기", () => _link.Browse(folder));

    private void BrowseUp()
    {
        var folder = _view?.Folder ?? "";
        if (folder.Length == 0) return;
        var cut = folder.TrimEnd('/').LastIndexOf('/');
        Browse(cut < 0 ? "" : folder[..cut]);
    }

    private void OpenRemoteItem()
    {
        if (_remote.SelectedItems.Count != 1 || _remote.SelectedItems[0].Tag is not RemoteEntry { Directory: true } entry) return;
        var folder = _view?.Folder ?? "";
        Browse(folder.Length == 0 ? entry.Name : folder.TrimEnd('/') + "/" + entry.Name);
    }

    private void MaybeAutoBrowse()
    {
        var v = _view;
        if (v is null || !v.Connected || _browsedWhileConnected || _tabs.SelectedTab != _receivePage) return;
        _browsedWhileConnected = true;
        if (!v.Listing && v.Entries.Count == 0) Browse(v.Folder);
    }

    private void SelectTracks(bool play)
    {
        var entries = _remote.SelectedItems.Cast<ListViewItem>().Select(i => (RemoteEntry)i.Tag!).ToArray();
        if (entries.Length==0) return;
        Run(play?"DSi에서 재생":"대기열 추가", () => _link.Tracks(entries,play));
    }

    private void ReceiveSelected()
    {
        var entries = _remote.SelectedItems.Cast<ListViewItem>().Select(i => (RemoteEntry)i.Tag!).ToArray();
        if (entries.Length == 0) return;
        Run("파일 받기", () => _link.Receive(entries));
    }

    private void ChangeInbox()
    {
        using var dialog = new FolderBrowserDialog
        {
            Description = "DSi에서 받은 파일을 저장할 폴더를 고르세요",
            UseDescriptionForTitle = true,
            ShowNewFolderButton = true,
        };
        var current = _view?.Inbox;
        if (!string.IsNullOrEmpty(current) && Directory.Exists(current)) dialog.InitialDirectory = current;
        if (dialog.ShowDialog(this) != DialogResult.OK || string.IsNullOrEmpty(dialog.SelectedPath)) return;
        var path = dialog.SelectedPath;
        Run("저장 폴더 바꾸기", () => _link.SetInbox(path));
    }

    private void OpenInbox()
    {
        var path = _view?.Inbox;
        if (string.IsNullOrEmpty(path)) return;
        if (!Directory.Exists(path))
        {
            MessageBox.Show(this, $"저장 폴더가 아직 없습니다.\n\n{path}\n\n파일을 처음 받으면 만들어집니다.", Caption, MessageBoxButtons.OK, MessageBoxIcon.Information);
            return;
        }
        try
        {
            using var _ = Process.Start(new ProcessStartInfo(path) { UseShellExecute = true });
        }
        catch (Exception ex)
        {
            Fail("저장 폴더 열기", ex);
        }
    }

    private bool Run(string what, Action action)
    {
        var cursor = Cursor.Current;
        try
        {
            Cursor.Current = Cursors.WaitCursor;
            action();
            return true;
        }
        catch (Exception ex)
        {
            Cursor.Current = cursor;
            Fail(what, ex);
            return false;
        }
        finally
        {
            Cursor.Current = cursor;
        }
    }

    private void Fail(string what, Exception ex)
    {
        _stResult.Text = $"{what} 실패: {ex.Message}";
        if (IsDisposed) return;
        MessageBox.Show(this, $"{what}에 실패했습니다.\n\n{ex.Message}", Caption, MessageBoxButtons.OK, MessageBoxIcon.Warning);
    }

    // ───────────────────────────── formatting ─────────────────────────────

    private static void Set(Control c, string text)
    {
        if (!string.Equals(c.Text, text, StringComparison.Ordinal)) c.Text = text;
    }

    private static string Fallback(string value, string fallback) => string.IsNullOrWhiteSpace(value) ? fallback : value;

    private static string Clock(uint ms)
    {
        var t = TimeSpan.FromMilliseconds(ms);
        return t.TotalHours >= 1
            ? string.Create(CultureInfo.InvariantCulture, $"{(int)t.TotalHours}:{t.Minutes:00}:{t.Seconds:00}")
            : string.Create(CultureInfo.InvariantCulture, $"{t.Minutes}:{t.Seconds:00}");
    }

    private static string Bytes(long n)
    {
        if (n < 1024) return string.Create(CultureInfo.InvariantCulture, $"{n} B");
        string[] units = ["KB", "MB", "GB", "TB"];
        double v = n;
        var i = -1;
        do { v /= 1024; i++; } while (v >= 1024 && i < units.Length - 1);
        return string.Create(CultureInfo.InvariantCulture, $"{v:0.#} {units[i]}");
    }

    private static string TransferInfo(LinkView v)
    {
        var parts = new List<string>(4);
        if (v.Total > 0) parts.Add($"{v.Completed * 100 / v.Total}%  ·  {Bytes(v.Completed)} / {Bytes(v.Total)}");
        if (v.BytesPerSecond > 0) parts.Add(Bytes(v.BytesPerSecond) + "/s");
        if (v.BytesPerSecond > 0 && v.Total > v.Completed)
        {
            var left = TimeSpan.FromSeconds(Math.Ceiling((double)(v.Total - v.Completed) / v.BytesPerSecond));
            parts.Add("남은 시간 " + (left.TotalHours >= 1 ? $"{(int)left.TotalHours}시간 {left.Minutes}분" : left.TotalMinutes >= 1 ? $"{left.Minutes}분 {left.Seconds}초" : $"{left.Seconds}초"));
        }
        if (v.Pending > 0) parts.Add($"대기 {v.Pending}건");
        return string.Join("  ·  ", parts);
    }

    private static string Kind(RemoteEntry e)
    {
        if (e.Directory) return "폴더";
        var ext = Path.GetExtension(e.Name).TrimStart('.').ToUpperInvariant();
        var label = TransferPaths.Classify(e.Name) switch {
            "music" => "음악", "photo" => "사진", "video" => "영상", "books" => "책", "documents" => "문서", _ => "파일"
        };
        return ext=="" ? label : $"{label} ({ext})";
    }

    // ───────────────────────────── small controls ─────────────────────────────

    private sealed class Meter : Control
    {
        private float _fraction;
        private Color _track = Color.DimGray;
        private Color _fill = Color.DodgerBlue;

        public Meter()
        {
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.UserPaint, true);
            SetStyle(ControlStyles.Selectable, false);
            TabStop = false;
            AccessibleRole = AccessibleRole.ProgressBar;
            AccessibleName = "재생 위치";
        }

        public void SetColors(Color track, Color fill)
        {
            _track = track;
            _fill = fill;
            Invalidate();
        }

        public void SetFraction(float value)
        {
            if (Math.Abs(value - _fraction) < 0.0005F) return;
            _fraction = value;
            Invalidate();
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.Clear(Parent?.BackColor ?? BackColor);
            g.SmoothingMode = SmoothingMode.AntiAlias;
            var r = new Rectangle(0, 0, Width - 1, Height - 1);
            if (r.Width <= 0 || r.Height <= 0) return;
            using (var track = new SolidBrush(_track)) Pill(g, track, r);
            var w = (int)Math.Round(r.Width * _fraction);
            if (w > 0)
            {
                using var fill = new SolidBrush(_fill);
                Pill(g, fill, new Rectangle(r.X, r.Y, Math.Max(w, r.Height), r.Height));
            }
        }

        private static void Pill(Graphics g, Brush brush, Rectangle r)
        {
            var d = Math.Min(r.Height, r.Width);
            using var path = new GraphicsPath();
            path.AddArc(r.X, r.Y, d, d, 90, 180);
            path.AddArc(r.Right - d, r.Y, d, d, 270, 180);
            path.CloseFigure();
            g.FillPath(brush, path);
        }
    }

    private sealed class DropZone : Control
    {
        private bool _hot;
        private Color _accent = SystemColors.Highlight;

        public DropZone()
        {
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.UserPaint, true);
            Cursor = Cursors.Hand;
            AccessibleRole = AccessibleRole.PushButton;
            AccessibleName = "파일 끌어 놓기 영역";
        }

        public void SetAccent(Color accent)
        {
            _accent = accent;
            Invalidate();
        }

        public void SetHot(bool hot)
        {
            if (_hot == hot) return;
            _hot = hot;
            Invalidate();
        }

        protected override void OnTextChanged(EventArgs e)
        {
            base.OnTextChanged(e);
            Invalidate();
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            var back = _hot ? Blend(SystemColors.Window, _accent, 0.12F) : SystemColors.Window;
            g.Clear(back);
            var r = new Rectangle(1, 1, Width - 3, Height - 3);
            using (var pen = new Pen(_hot ? _accent : SystemColors.ControlDark, Math.Max(1F, DeviceDpi / 96F)) { DashStyle = _hot ? DashStyle.Solid : DashStyle.Dash })
                g.DrawRectangle(pen, r);
            TextRenderer.DrawText(g, Text, Font, ClientRectangle, _hot ? _accent : SystemColors.GrayText,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.WordBreak | TextFormatFlags.NoPrefix);
        }

        private static Color Blend(Color a, Color b, float t) => Color.FromArgb(
            (int)(a.R + (b.R - a.R) * t), (int)(a.G + (b.G - a.G) * t), (int)(a.B + (b.B - a.B) * t));
    }
}
