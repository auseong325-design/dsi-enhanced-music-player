using System.Runtime.InteropServices;
using DsiMusic.Wifi;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private ContextMenuStrip? menu;
    private Hotspot? At(string? key) => key == null ? null : hits.Find(h => h.Key == key) is { Key: not null } found ? found : null;
    private Hotspot? At(Point p)
    {
        if (zoom <= 0) return null;
        for (int i = hits.Count - 1; i >= 0; i--)
            if (hits[i].Area.Contains(p.X / zoom, p.Y / zoom)) return hits[i];
        return null;
    }
    private void Run(Hotspot? h, bool twice = false)
    {
        if (h is not { } target) return;
        Try(twice && target.Double != null ? target.Double : target.Activate);
        if (IsDisposed) return;
        if (target.Key.StartsWith("nav.") || target.Key.StartsWith("go.")) Cue("open");
        Invalidate();
    }
    private void Pick(string key, string[] labels, int selected, Action<int> change)
    {
        var h = At(key);
        if (h == null || labels.Length == 0) return;
        menu?.Dispose();
        menu = new ContextMenuStrip
        {
            Font = fonts.Get(13*zoom),
            ShowImageMargin = true,
            BackColor = skin.Panel,
            ForeColor = skin.Ink,
            Renderer = new MenuPaint(skin,fonts,zoom)
        };
        menu.ShowCheckMargin = false;
        for (int i = 0; i < labels.Length; i++)
        {
            int index = i;
            var choice = new ToolStripMenuItem(labels[i].Replace("&", "&&"))
            {
                Checked = i == selected,
                BackColor = skin.Panel,
                ForeColor = skin.Ink,
                Padding = new Padding(5, 3, 12, 3),
                AutoSize = false,
                Size = new Size((int)((labels.Max(label=>fonts.Measure(label,12,false))+56)*zoom), (int)(24*zoom))
            };
            choice.Click += (_, _) => { Try(() => change(index)); Invalidate(); };
            menu.Items.Add(choice);
        }
        var at = Rect(h.Value.Area);
        menu.Show(this, new Point(at.Left, at.Bottom));
    }
    private sealed class MenuPaint(Skin s,Typefaces fonts,float scale) : ToolStripProfessionalRenderer
    {
        protected override void OnRenderItemText(ToolStripItemTextRenderEventArgs e)
        {
            var saved=e.Graphics.Save();
            var c=new Canvas(e.Graphics,s,fonts,scale,null,null,null);
            var r=e.TextRectangle;
            c.Text(e.Text??"",R(r.Left/scale,0,(e.Item.Width-r.Left)/scale,e.Item.Height/scale),s.Ink,12);
            e.Graphics.Restore(saved);
        }
        protected override void OnRenderMenuItemBackground(ToolStripItemRenderEventArgs e)
        {
            using var b = new SolidBrush(e.Item.Selected ? Mix(s.Accent, s.Panel, .72) : s.Panel);
            e.Graphics.FillRectangle(b, new Rectangle(Point.Empty, e.Item.Size));
        }
        protected override void OnRenderImageMargin(ToolStripRenderEventArgs e) { }
        protected override void OnRenderArrow(ToolStripArrowRenderEventArgs e) { e.ArrowColor = s.Ink; base.OnRenderArrow(e); }
    }
    private void SetHover(string? next)
    {
        if (next == hover || Sliding) return;
        hover = next;
        Cursor = hover == null ? Cursors.Default : Cursors.Hand;
        tip.SetToolTip(this, At(hover)?.Label);
        Invalidate();
    }
    protected override void OnMouseMove(MouseEventArgs e)
    {
        base.OnMouseMove(e);
        if (podDrag) { MovePod(e.Location); return; }
        // A captured slider follows the pointer anywhere, also outside the window,
        // and its value is clamped to the track. Hover stays on the slider.
        if (held != null && At(held) is { Slide: not null } slide)
        {
            Try(() => slide.Slide(SlideRatio(slide, e.X)));
            InvalidateDeck();
            return;
        }
        SetHover(At(e.Location)?.Key);
    }
    private float SlideRatio(Hotspot slide, int x) =>
        slide.Area.Width <= 0 || zoom <= 0 ? 0 : Math.Clamp((x / zoom - slide.Area.Left) / slide.Area.Width, 0, 1);
    protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); SetHover(null); }
    private bool doublePress;
    protected override void OnMouseDown(MouseEventArgs e)
    {
        base.OnMouseDown(e);
        if (e.Button != MouseButtons.Left) return;
        if (slipBox.Focused) ActiveControl = null;
        Focus();
        if (PodLayout && StartPod(e.Location)) return;
        focus = null;
        var h = At(e.Location);
        if (h == null) return;
        SetHover(h.Value.Key);
        Capture = true;
        held = h.Value.Key;
        doublePress = e.Clicks > 1;
        if (h.Value.Slide != null) OnMouseMove(e);
        Invalidate();
    }
    protected override void OnMouseCaptureChanged(EventArgs e)
    {
        base.OnMouseCaptureChanged(e);
        if (!Capture) { podDrag=false; held = null; FinishSlide(); Invalidate(); }
    }
    protected override void OnMouseUp(MouseEventArgs e)
    {
        base.OnMouseUp(e);
        if (e.Button != MouseButtons.Left) return;
        if (podDrag)
        {
            MovePod(e.Location);
            var key=held;
            bool click=!podTurned && key!=null && key==At(e.Location)?.Key;
            podDrag=false;
            Capture=false;
            if(click) Run(At(key));
            Invalidate();
            return;
        }
        var target = At(e.Location);
        bool match = held == target?.Key;
        var slider = held != null && At(held) is { Slide: not null } s ? s : (Hotspot?)null;
        // The release point counts, also without a move message before it.
        if (slider is { } last) Try(() => last.Slide!(SlideRatio(last, e.X)));
        held = null;
        Capture = false;
        if (slider != null) FinishSlide();
        if (match && target is { Slide: null } && slider == null) Run(target, doublePress || e.Clicks > 1);
        if (!IsDisposed) Invalidate();
    }
    protected override void OnMouseDoubleClick(MouseEventArgs e)
    {
        base.OnMouseDoubleClick(e);
        if (At(e.Location) is { Double: not null } action)
        {
            held = null;
            Run(action, true);
        }
    }
    protected override void OnMouseWheel(MouseEventArgs e)
    {
        base.OnMouseWheel(e);
        string? key = At(e.Location)?.Key;
        if ((ModifierKeys & Keys.Control) != 0) StepScale(Math.Sign(e.Delta));
        else if(Browsing && Rect(deck).Contains(e.Location))
        {
            PodIndex();
            PodScroll(-Math.Sign(e.Delta));
        }
        else if(Classic && flow && Rect(R(work.X,work.Y,work.Width,ShelfHeight)).Contains(e.Location))
            SelectAlbum(CurrentAlbum()-Math.Sign(e.Delta));
        else if(key?.StartsWith("lyric.")==true && lyrics is {Timed:false})
        {
            lyricScroll=Math.Clamp(lyricScroll-Math.Sign(e.Delta),0,lyrics.Lines.Count-1);
            Invalidate();
        }
        else if (key != null && key.StartsWith("volume")) AdjustVolume(Math.Sign(e.Delta));
        else if (key != null && key.StartsWith("seek")) Try(() => TransportKey(e.Delta > 0 ? Transport.Ahead10 : Transport.Back10));
        else if (Rect(deck).Contains(e.Location)) AdjustVolume(Math.Sign(e.Delta));
        else if (noteLarge && page == Sheet.Drawer) StepNote(-Math.Sign(e.Delta));
        else if (!mini && page == Sheet.Themes) Cycle(-Math.Sign(e.Delta));
    }
    private void Cycle(int amount)
    {
        int index = Array.IndexOf(bank.Skins, skin);
        SelectSkin(bank.Skins[(index + bank.Skins.Length + amount) % bank.Skins.Length], false);
    }
    protected override bool ProcessCmdKey(ref Message msg, Keys key)
    {
        if (SlipKey(key) is { } typed) return typed || base.ProcessCmdKey(ref msg, key);
        if (page == Sheet.Drawer && !mini && NoteKey(key) is { } used) return used || base.ProcessCmdKey(ref msg, key);
        if(key==(Keys.Control|Keys.Y)) { ToggleWords(); return true; }
        if(key==(Keys.Control|Keys.Shift|Keys.Y)) { ToggleDesktop(); return true; }
        if (key == (Keys.Control | Keys.M)) { Mini(); return true; }
        if (key is (Keys.Control | Keys.Oemplus) or (Keys.Control | Keys.Add) or (Keys.Control | Keys.Shift | Keys.Oemplus))
        { Try(() => StepScale(1)); return true; }
        if (key is (Keys.Control | Keys.OemMinus) or (Keys.Control | Keys.Subtract)) { Try(() => StepScale(-1)); return true; }
        if (key is (Keys.Control | Keys.D0) or (Keys.Control | Keys.NumPad0)) { Try(() => SetScale(0)); return true; }
        if (key == (Keys.Control | Keys.L)) { ToggleLayout(); return true; }
        if (key == (Keys.Control | Keys.F)) { Try(SearchMusic); return true; }
        if (key == (Keys.Control | Keys.Shift | Keys.O)) { ImportFolder(); return true; }
        if (key == (Keys.Control | Keys.S)) { Try(SavePlaylist); return true; }
        if (key == (Keys.Control | Keys.Shift | Keys.S)) { Try(SendSelection); return true; }
        if (key == (Keys.Control | Keys.O)) { Try(PickFiles); return true; }
        if (key == (Keys.Control | Keys.Space) || key == Keys.MediaPlayPause) { Try(() => TransportKey(Transport.Toggle)); return true; }
        if (key == Keys.MediaNextTrack || key == Keys.MediaPreviousTrack)
        {
            Try(() => TransportKey(key == Keys.MediaNextTrack ? Transport.Next : Transport.Previous));
            return true;
        }
        if (key is >= Keys.F1 and <= Keys.F7) { Go((Sheet)(key - Keys.F1)); return true; }
        if (key == Keys.Escape)
        {
            if (mini) Mini();
            else if (page == Sheet.Music && musicFilter.Length > 0) ClearSearch();
            else if (Preview) { bank.Set(prefs.Theme); Cue("back"); RecolorList(); Notify(T("미리보기 취소", "Preview closed")); }
            else { focus = null; Focus(); Invalidate(); }
            return true;
        }
        if ((key == Keys.Tab || key == (Keys.Tab | Keys.Shift)) && hits.Count > 0)
        {
            int delta = key == Keys.Tab ? 1 : -1;
            int index = hits.FindIndex(h => h.Key == focus);
            // The list, then the songs or words of a note, then the keys again.
            Control[] windows = [.. new Control[] { fileList, songList, noteBox, slipBox }.Where(w => w.Visible)];
            int inside = Array.FindIndex(windows, w => w.Focused);
            if (inside >= 0)
            {
                if (inside + delta >= 0 && inside + delta < windows.Length) { windows[inside + delta].Focus(); return true; }
                Focus();
                index = delta > 0 ? -1 : 0;
            }
            else if (windows.Length > 0 && (index + delta == hits.Count || (index <= 0 && delta < 0)))
            { focus = null; windows[delta > 0 ? 0 : ^1].Focus(); Invalidate(); return true; }
            focus = hits[(index + delta + hits.Count) % hits.Count].Key;
            Invalidate();
            return true;
        }
        if (!fileList.Focused && !songList.Focused)
        {
            if (key is Keys.Enter or Keys.Space && At(focus) is { } button) { Run(button); return true; }
            if (!mini && page == Sheet.Themes)
            {
                int step = key switch { Keys.Left => -1, Keys.Right => 1, Keys.Up => -ThemeColumns, Keys.Down => ThemeColumns, _ => 0 };
                if (step != 0) { focus = null; Cycle(step); return true; }
                if (key == Keys.Enter) { SelectSkin(skin, true); return true; }
            }
            if (key == Keys.Space) { Try(() => TransportKey(Transport.Toggle)); return true; }
            if (key is Keys.Left or Keys.Right)
            {
                Try(() => TransportKey(key == Keys.Left ? Transport.Back10 : Transport.Ahead10));
                return true;
            }
            if (key is Keys.Up or Keys.Down) { AdjustVolume(key == Keys.Up ? 1 : -1); return true; }
        }
        return base.ProcessCmdKey(ref msg, key);
    }

    protected override void WndProc(ref Message m)
    {
        const int wmHitTest = 0x84, client = 1, caption = 2;
        base.WndProc(ref m);
        if (m.Msg == 0x219 && prefs != null) { DevicesChanged(); DrawerDevices(); }   // WM_DEVICECHANGE
        if (m.Msg != wmHitTest || m.Result != client || prefs == null) return;
        var p = PointToClient(new Point(unchecked((short)m.LParam.ToInt64()), unchecked((short)(m.LParam.ToInt64() >> 16))));
        if (!mini && WindowState == FormWindowState.Normal)
        {
            int margin = Math.Min(ScalePixel(5), Math.Max(1, (int)(zoom * 5)));
            bool top = p.Y < margin, bottom = p.Y >= ClientSize.Height - margin;
            bool left = p.X < margin, right = p.X >= ClientSize.Width - margin;
            if (top || bottom || left || right)
            {
                m.Result = top ? (left ? 13 : right ? 14 : 12) : bottom ? (left ? 16 : right ? 17 : 15) : left ? 10 : 11;
                return;
            }
        }
        if (p.Y < (mini ? 32 : 36) * zoom && At(p) == null) m.Result = caption;
    }

    protected override AccessibleObject CreateAccessibilityInstance() => new DeskAccess(this);
    private sealed class DeskAccess(StudioForm form) : ControlAccessibleObject(form)
    {
        public override int GetChildCount() => form.hits.Count + Windows.Length;
        private Control[] Windows => [.. new Control[] { form.fileList, form.songList, form.noteBox, form.slipBox }.Where(w => w.Visible)];
        public override AccessibleObject? GetChild(int index) => index < 0 ? null :
            index < form.hits.Count ? new ButtonAccess(form, form.hits[index]) :
            Windows.ElementAtOrDefault(index - form.hits.Count)?.AccessibilityObject;
        public override AccessibleObject? HitTest(int x, int y) => form.At(form.PointToClient(new(x, y))) is { } h ?
            new ButtonAccess(form, h) : base.HitTest(x, y);
    }
    private sealed class ButtonAccess(StudioForm form, Hotspot target) : AccessibleObject
    {
        public override AccessibleRole Role => target.Slide == null ? AccessibleRole.PushButton : AccessibleRole.Slider;
        public override string? Name { get => target.Label; set { } }
        public override AccessibleStates State => AccessibleStates.Focusable |
            (form.focus == target.Key ? AccessibleStates.Focused : 0);
        public override Rectangle Bounds => form.RectangleToScreen(form.Rect(target.Area));
        public override AccessibleObject Parent => form.AccessibilityObject;
        public override string DefaultAction => form.T("선택", "Select");
        public override void DoDefaultAction() => form.Run(form.At(target.Key));
    }
}
