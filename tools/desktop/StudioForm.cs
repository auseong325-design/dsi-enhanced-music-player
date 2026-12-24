using System.ComponentModel;
using System.Diagnostics;
using System.Runtime.InteropServices;
using DsiMusic.Wifi;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm : Form
{
    private readonly IDeviceLink link;
    private readonly ThemeBank bank = new();
    private readonly Typefaces fonts = new();
    private readonly Preferences prefs;
    private readonly string? settingsPath;
    private readonly bool testing;
    private readonly System.Windows.Forms.Timer timer = new() { Interval = 80 };
    private readonly ToolTip tip = new() { InitialDelay = 480, AutoPopDelay = 6500, ReshowDelay = 220 };
    private readonly Stopwatch clock = Stopwatch.StartNew();
    private string? hover, held, focus;
    private List<Hotspot> hits = [];
    private long lastPaint, lastProgress, messageUntil;
    private string status = "";
    private bool closing, mini, returnMaximized;
    private Rectangle normalBounds;
    private LinkView remote;
    private Sheet page;
    private Source source;
    private float zoom = 1;
    private float width, height;
    private RectangleF deck, work;
    private Skin skin => bank.Current;
    private string T(string ko, string en) => prefs.English ? en : ko;
    protected override bool ShowWithoutActivation => testing;
    private int Phase => prefs.Motion && !testing ? (int)(motionTime / 95) : 0;
    private bool USB => audio != null;
    private bool Preview => skin.Id != prefs.Theme;

    public StudioForm(IDeviceLink link, string? settingsPath, bool testing = false)
    {
        this.link = link;
        this.testing = testing;
        this.settingsPath = settingsPath;
        remote = link.View;
        prefs = Preferences.Read(settingsPath);
        if (!testing && prefs.Inbox.Length > 0 && Directory.Exists(prefs.Inbox))
        {
            link.SetInbox(prefs.Inbox);
            remote = link.View;
        }
        if (remote.LastResult.Length > 0) Notify(remote.LastResult, 10000);
        fonts.Bank = bank;
        bank.Blur = prefs.Blur;
        bank.Set(prefs.Theme);
        prefs.Theme = skin.Id;
        page = prefs.LastPage;
        AutoScaleMode = AutoScaleMode.None;
        Text = Brand.Name;
        Icon = bank.Icon;
        FormBorderStyle = FormBorderStyle.None;
        StartPosition = FormStartPosition.CenterScreen;
        KeyPreview = true;
        DoubleBuffered = true;
        SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.ResizeRedraw, true);
        SetBoundsForDisplay();
        var usable = Screen.FromControl(this).WorkingArea;
        ClientSize = new Size(Math.Min(usable.Width, ScalePixel(Math.Clamp(prefs.Width > 0 ? prefs.Width : 1060, 880, 1920))),
                            Math.Min(usable.Height, ScalePixel(Math.Clamp(prefs.Height > 0 ? prefs.Height : 660, 555, 1200))));
        AllowDrop = true;
        tip.OwnerDraw=true;
        tip.Popup+=(_,e)=>e.ToolTipSize=new Size((int)Math.Ceiling((fonts.Measure(tip.GetToolTip(this)??"",12,false)+16)*zoom),(int)(24*zoom));
        tip.Draw+=(_,e)=>
        {
            var c=new Canvas(e.Graphics,skin,fonts,zoom,null,null,null);
            var box=R(0,0,e.Bounds.Width/zoom,e.Bounds.Height/zoom);
            c.Fill(box,skin.Panel);
            c.Frame(box,skin.Edge);
            c.Mid(e.ToolTipText??"",box,skin.Ink,12);
        };
        InitFiles();
        InitNotes();
        InitPlayback();
        LoadLibrary();
        InitSong();
        if (prefs.Scale != 0 && !testing) FitScale();
        LayoutDesk();
        ShowFiles();
        link.Changed += RemoteChanged;
        timer.Tick += (_, _) => Tick();
        if (!testing) timer.Start();
        Shown += (_, _) => { LayoutFiles(); if (!testing) RefreshInterfaces(); if (page == Sheet.Drawer) EnterDrawer(); };
        AppDomain.CurrentDomain.ProcessExit += OnExit;
    }

    private void OnExit(object? sender, EventArgs e) => converting?.Cancel();
    private int ScalePixel(float n) => (int)Math.Round(n * DeviceDpi / 96f);
    private Rectangle Rect(RectangleF logical) => Rectangle.Round(R(logical.X * zoom, logical.Y * zoom, logical.Width * zoom, logical.Height * zoom));
    private void SetBoundsForDisplay()
    {
        var area = Screen.FromControl(this).WorkingArea;
        MaximizedBounds = new Rectangle(0, 0, area.Width, area.Height);
        MinimumSize = new Size(Math.Min(area.Width, ScalePixel(mini ? 246 : 850)), Math.Min(area.Height, ScalePixel(mini ? 380 : 536)));
    }

    protected override void OnDpiChanged(DpiChangedEventArgs e)
    {
        base.OnDpiChanged(e);
        // A fixed scale follows the new monitor: grow or clamp to its working area.
        if (mini || prefs.Scale != 0) FitScale();
        else { SetBoundsForDisplay(); KeepOnScreen(); }
        LayoutDesk();
    }

    protected override void OnResize(EventArgs e)
    {
        base.OnResize(e);
        if (prefs != null && WindowState != FormWindowState.Minimized) LayoutDesk();
    }

    private void LayoutDesk()
    {
        if (ClientSize.Width < 10 || ClientSize.Height < 10) return;
        if (!Classic && wanted.Length>0) ClearSleeves();
        if (!PodLayout) { podDrag=false; podSeek=false; podPage=PodPage.Playing; }
        zoom = ChooseZoom();
        width = ClientSize.Width / zoom;
        height = ClientSize.Height / zoom;
        if (LibraryLayout)
        {
            float side = Math.Clamp(width * .174f, 150, 219);
            if (Classic)
            {
                deck = R(1, 23, width - 2, 61);
                work = R(side, 84, width - side - 1, height - 115);
                LayoutFiles();
                Invalidate();
                return;
            }
            deck = R(10, 44, width - 20, 88);
            work = R(17 + side, 140, width - 27 - side, height - 178);
            LayoutFiles();
            Invalidate();
            return;
        }
        float pad = mini ? 6 : 12;
        float top = mini ? 38 : 48;
        float h = height - top - (mini ? 6 : 40);
        float w = mini ? width - 2 * pad : Math.Min(width * .405f - 10, (h - 6) * 2 / 3f);
        float dh = Math.Min(w * 1.5f + 6, h);
        w = (dh - 6) * 2 / 3f;
        deck = R(mini ? (width - w) / 2 : pad, top + (h - dh) / 2, w, dh);
        work = R(deck.Right + 14, top, width - deck.Right - 26, h);
        LayoutFiles();
        Invalidate();
    }

    private void Go(Sheet next)
    {
        if (next != page && !LeaveText()) return;
        if (next != Sheet.Drawer) { CloseVoice(); noteLarge = false; }
        if (mini) Mini();
        if (next != Sheet.Themes && Preview) bank.Set(prefs.Theme);
        page = prefs.LastPage = next;
        focus = hover = null;
        if (next == Sheet.Devices && !testing) { RefreshInterfaces(); RefreshUsb(); }
        if (next == Sheet.Receive && remote.Connected && !remote.Busy && !remote.Listing && remote.Pending == 0)
            Try(() => link.Browse(remote.Folder));
        LayoutDesk();
        ShowFiles();
        if (next == Sheet.Drawer) EnterDrawer();
        Invalidate();
    }

    private void Mini()
    {
        if (!mini && !LeaveText()) return;
        if (!mini) CloseVoice();
        SetHover(null);
        focus = null;
        if (!mini)
        {
            returnMaximized = WindowState == FormWindowState.Maximized;
            if (returnMaximized) WindowState = FormWindowState.Normal;
            normalBounds = Bounds;
            mini = true;
            SetBoundsForDisplay();
            Size = MiniSize();
        }
        else
        {
            mini = false;
            SetBoundsForDisplay();
            Bounds = normalBounds;
        }
        var area = Screen.FromControl(this).WorkingArea;
        Location = new Point(Math.Clamp(Left, area.Left, Math.Max(area.Left, area.Right - Width)),
                           Math.Clamp(Top, area.Top, Math.Max(area.Top, area.Bottom - Height)));
        if (!mini && returnMaximized) WindowState = FormWindowState.Maximized;
        LayoutDesk();
        ShowFiles();
    }
    private void MaximizeRestore()
    {
        if (mini) { Mini(); return; }
        SetBoundsForDisplay();
        WindowState = WindowState == FormWindowState.Maximized ? FormWindowState.Normal : FormWindowState.Maximized;
    }

    private void Notify(string message, int duration = 6000)
    {
        status = prefs.English ? LinkMessages.English(message) : message;
        messageUntil = clock.ElapsedMilliseconds + duration;
        Invalidate();
    }

    private void Remember()
    {
        if (!prefs.Write(settingsPath))
            Notify(T("PC 설정을 저장하지 못했습니다. 폴더 권한을 확인하세요.", "Could not save preferences. Check folder permissions."));
    }

    // One choice applies and saves the PC skin. There is no separate preview or
    // apply step. Sending it to the DSi stays explicit (write.skin).
    private void SelectSkin(Skin s, bool save = true)
    {
        bool changed = prefs.Theme != s.Id || skin != s;
        bank.Set(s.Id);
        prefs.Theme = skin.Id;
        if (changed)
        {
            Remember();
            if (save) Notify(T("PC 테마  ·  ", "PC skin  ·  ") + skin.Name, 2500);
        }
        Cue(save ? "apply" : "move");
        RecolorList();
        LayoutDesk();
    }

    private void Cue(string action)
    {
        if (!testing && prefs.Sound && !playing && !USB && remote.PlayState != 1)
            bank.Cue(action);
    }

    private void Try(Action action)
    {
        try { action(); }
        catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException or InvalidOperationException or
            ArgumentException or NotSupportedException or Win32Exception or COMException or DeviceError or
            System.Net.Sockets.SocketException or System.Security.Cryptography.CryptographicException)
        {
            Notify(NoteError(e), 9000);
        }
    }

    private void RemoteChanged(LinkView next)
    {
        if (closing || !IsHandleCreated) return;
        try
        {
            if (InvokeRequired) BeginInvoke(() => ReceiveView(next));
            else ReceiveView(next);
        }
        catch (InvalidOperationException) { } // handle destroyed during shutdown
    }
    private void ReceiveView(LinkView next)
    {
        if (closing || IsDisposed) return;
        bool update = !ReferenceEquals(next.Entries, remote.Entries) || next.Folder != remote.Folder;
        if (next.Connected && !remote.Connected && !USB && !playing && !loading) source = Source.Wifi;
        if (!next.Connected && source == Source.Wifi) source = Source.Local;
        if (next.LastResult.Length > 0 && next.LastResult != remote.LastResult) Notify(next.LastResult);
        SettleHold(next);
        remote = next;
        if (page == Sheet.Receive && update) ShowFiles();
        Invalidate();
    }

    private long lastAmp;
    private void Tick()
    {
        if(closing) return;
        long now=clock.ElapsedMilliseconds;
        bool moving=Moving;
        int interval=moving || NotesMove || bubble?.Visible==true || deskLine?.Visible==true ? 40 : 100;
        if(timer.Interval!=interval) timer.Interval=interval;
        ExtrasTick(now);
        SongTick(now);
        if(WindowState==FormWindowState.Minimized) { motionAt=0; return; }
        if(messageUntil>0 && messageUntil<=now) { messageUntil=0; Invalidate(); }
        UpdateUsb(now);
        NotesTick(now);
        FlushSlide();
        if(previousMeter!=ActiveMeter) ready=false;
        if(moving)
        {
            if(motionAt>0) motionTime+=Math.Min(120,now-motionAt);
            motionAt=now;
            Sample(ActiveMeter,PlayTime,now);
        }
        else motionAt=0;
        bool easing=ShowWords && moving && lyrics is {Timed:true} song &&
            song.Index(PlayTime) is int i && i>0 && PlayTime-song.Lines[i].At<.27;
        if((playing || USB) && now-lastProgress>=(easing?40:240))
        {
            lastProgress=now;
            Invalidate(Rect(In(deck,-1)));
        }
        else if(moving && now-lastPaint>=34 && !panelBox.IsEmpty && SignalChanged())
        {
            lastPaint=now;
            if(skin.Id=="classicamp" && !LibraryLayout && ready && now-lastAmp>=75)
            {
                lastAmp=now;
                Invalidate(Rect(In(deck,-1)));
            }
            else Invalidate(Rect(panelBox));
        }
    }

    protected override void OnPaintBackground(PaintEventArgs e) { }
    protected override void OnPaint(PaintEventArgs e)
    {
        if (prefs == null || ClientSize.Width < 20 || ClientSize.Height < 20) return;
        var c = new Canvas(e.Graphics, skin, fonts, zoom, hover, held, focus);
        if (Classic)
        {
            if (hits.Count > 0 && Rect(In(deck, -2)).Contains(e.ClipRectangle)) { DrawDeck(c); return; }
            DrawClassic(c);
            hits = c.Hits;
            return;
        }
        // The animation only touches a small rectangle above the progress bar.
        if(hits.Count>0 && !panelBox.IsEmpty && Rect(panelBox).Contains(e.ClipRectangle))
        {
            if((!ready || prefs.Panel==3) && LibraryLayout) c.Sprite("bot_flow",R(deck.X+156,deck.Y+7,deck.Width-377,74),R(4,60,248,48));
            else if(!ready || prefs.Panel==3) c.Sprite("top_now",R(deck.X,deck.Y,deck.Width,deck.Width*192/256));
            Display(c,panelBox);
            return;
        }
        // Keep the transport refresh independent of the album shelf.
        if (hits.Count > 0 && Rect(In(deck, -2)).Contains(e.ClipRectangle))
        {
            DrawDeck(c);
            return;
        }
        // A page of a film or the place in a recording.
        if (NotesMove && hits.Count > 0 && Parts() is var parts && Rect(RectangleF.Union(parts.View, parts.Tools)).Contains(e.ClipRectangle))
        {
            c.Fill(parts.Tools, skin.Panel);
            DrawNoteView(c, parts);
            DrawNoteTools(c, parts.Tools);
            return;
        }
        DrawFrame(c);
        DrawDeck(c);
        if (!mini)
        {
            DrawTabs(c);
            switch (page)
            {
                case Sheet.Themes: DrawSkins(c); break;
                case Sheet.Devices: DrawDevices(c); break;
                case Sheet.Drawer: DrawNotes(c); break;
                default: DrawFiles(c); break;
            }
            DrawFooter(c);
        }
        Luna.For(skin)?.Frame(c,width,height,mini?32:36);
        hits = c.Hits;
    }

    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        if (converting != null)
        {
            e.Cancel = true;
            closeAfterConversion = true;
            converting.Cancel();
            Notify(T("변환을 정리하고 있습니다.", "Stopping converter…"));
            return;
        }
        if (!testing && e.CloseReason == CloseReason.UserClosing && (remote.Busy || remote.Pending > 0) &&
            !ShowNotice(T("파일 전송을 중단하고 닫을까요?", "Stop transfers and close?"),true))
        { e.Cancel = true; return; }
        if (!LeaveText()) { e.Cancel = true; return; }
        noteWork?.Cancel();
        EndSong();
        closing = true;
        CloseVoice();
        FinishSlide();
        SaveLibrary();
        if (!mini && WindowState == FormWindowState.Normal)
        {
            prefs.Width = (int)Math.Round(ClientSize.Width * 96f / DeviceDpi);
            prefs.Height = (int)Math.Round(ClientSize.Height * 96f / DeviceDpi);
        }
        Remember();
        base.OnFormClosing(e);
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing && !IsDisposed)
        {
            closing = true;
            AppDomain.CurrentDomain.ProcessExit -= OnExit;
            link.Changed -= RemoteChanged;
            timer.Dispose();
            ClearSleeves();
            deskLine?.Dispose();
            bubble?.Dispose();
            converting?.Cancel();
            indexing?.Cancel();
            noteReading?.Cancel();
            noteWork?.Cancel();
            CloseNote();
            EndSong();
            songCover?.Dispose();
            slipFace?.Dispose();
            ClearThumbs();
            audio?.Dispose();
            player?.Close();
            lyricRequest?.Cancel();
            songMeter?.Dispose();
            ClearCover();
            menu?.Dispose();
            tip.Dispose();
            bank.Dispose();
            fonts.Dispose();
        }
        base.Dispose(disposing);
    }
}
