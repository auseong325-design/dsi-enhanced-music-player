// Korean/English WinForms window of the DSi Music USB audio monitor.
// Target: .NET Framework 4.8 x64, csc /langversion:5, System.Windows.Forms + System.Drawing.
// Layout and events only: device lists come from Devices, audio from AudioLink.
// Rules kept here:
//  - nothing connects by itself: a new AudioLink is made only by the Start button;
//  - the PC output (earphones) is always picked by the user, never defaulted or replaced;
//  - one verified DSi input is pre-selected in its list only;
//  - device lists refresh every 2 s only while idle and never while a list is open.

using System;
using System.Collections.Generic;
using System.Drawing;
using System.Text;
using System.Windows.Forms;

namespace DSiMusic
{
    internal sealed partial class MonitorForm : Form
    {
        // Same palette as the DSi USB panel (player/experiments/usb/arm9/panel.c), RGB15 -> RGB24.
        static readonly Color Paper = Color.FromArgb(16, 33, 66);
        static readonly Color Tile = Color.FromArgb(33, 58, 99);
        static readonly Color Edge = Color.FromArgb(49, 90, 140);
        static readonly Color Ink = Color.FromArgb(247, 255, 255);
        static readonly Color Muted = Color.FromArgb(156, 189, 222);
        static readonly Color Cyan = Color.FromArgb(66, 206, 255);
        static readonly Color Mint = Color.FromArgb(99, 239, 189);
        static readonly Color Amber = Color.FromArgb(255, 189, 66);
        static readonly Color Coral = Color.FromArgb(255, 132, 132);
        static readonly Color Dim = Color.FromArgb(108, 132, 160);

        const int DefaultVolume = 25;
        const int RefreshMs = 2000;
        const int MeterMs = 50;

        readonly float scale;
        readonly Font baseFont, titleFont, smallFont, boldFont, kickerFont;
        readonly ToolTip tips;
        readonly Timer refreshTimer, meterTimer;
        readonly TableLayoutPanel root;
        readonly Label kickerLabel, titleLabel, subtitleLabel;
        readonly Label inputLabel, outputLabel, volumeLabel, volumeValue, levelLabel;
        readonly Label statusLabel, detailLabel, guideTitle, guideOut, guideIn, speakerLabel;
        readonly Panel statusStripe;
        readonly ComboBox inputBox, outputBox;
        readonly TrackBar volumeBar;
        readonly LevelMeter meter;
        readonly FlatButton langButton, refreshButton, startButton, stopButton;

        bool korean = true;
        bool populating;
        bool listed;              // at least one enumeration finished
        AudioLink link;
        string wantedInput, wantedOutput;   // endpoint ids the user (or the single-input rule) chose
        string linkError, listError;
        int inputCount, outputCount;
        bool speakerPresent;
        UsbPresence attached;

        public MonitorForm()
        {
            scale = DeviceDpi / 96f;
            if (scale < 1f) scale = 1f;

            string family = PickFamily();
            baseFont = new Font(family, 9.75f, FontStyle.Regular, GraphicsUnit.Point);
            boldFont = new Font(family, 9.75f, FontStyle.Bold, GraphicsUnit.Point);
            smallFont = new Font(family, 9f, FontStyle.Regular, GraphicsUnit.Point);
            kickerFont = new Font(family, 8.25f, FontStyle.Bold, GraphicsUnit.Point);
            titleFont = new Font(family, 15f, FontStyle.Bold, GraphicsUnit.Point);

            SuspendLayout();
            AutoScaleMode = AutoScaleMode.None;
            Font = baseFont;
            BackColor = Paper;
            ForeColor = Ink;
            FormBorderStyle = FormBorderStyle.Sizable;
            MaximizeBox = false;
            StartPosition = FormStartPosition.CenterScreen;
            AutoScroll = true;
            ShowIcon = true;
            ClientSize = new Size(S(580), S(560));
            MinimumSize = SizeFromClientSize(new Size(S(460), S(300)));

            tips = new ToolTip();
            tips.AutoPopDelay = 15000;
            tips.InitialDelay = 400;
            tips.ReshowDelay = 100;
            tips.ShowAlways = true;

            root = new TableLayoutPanel();
            root.Dock = DockStyle.Top;
            root.AutoSize = true;
            root.AutoSizeMode = AutoSizeMode.GrowAndShrink;
            root.BackColor = Paper;
            root.ColumnCount = 2;
            root.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            root.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            root.Padding = new Padding(S(20), S(14), S(20), S(16));

            // Header: kicker, title, subtitle and the language switch.
            TableLayoutPanel header = Grid(2);
            header.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            header.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            header.Margin = new Padding(0, 0, 0, S(12));
            TableLayoutPanel heading = Grid(1);
            heading.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            kickerLabel = MakeLabel(kickerFont, Cyan);
            titleLabel = MakeLabel(titleFont, Ink);
            subtitleLabel = MakeLabel(baseFont, Muted);
            kickerLabel.Margin = new Padding(0, 0, 0, S(2));
            titleLabel.Margin = new Padding(0, 0, 0, S(2));
            subtitleLabel.Margin = Padding.Empty;
            heading.Controls.Add(kickerLabel, 0, 0);
            heading.Controls.Add(titleLabel, 0, 1);
            heading.Controls.Add(subtitleLabel, 0, 2);
            langButton = new FlatButton(scale, Paper, Edge, Cyan);
            langButton.Font = boldFont;
            langButton.Anchor = AnchorStyles.Top | AnchorStyles.Right;
            langButton.Margin = new Padding(S(12), S(2), 0, 0);
            langButton.Click += delegate { korean = !korean; ApplyLanguage(); };
            header.Controls.Add(heading, 0, 0);
            header.Controls.Add(langButton, 1, 0);
            root.Controls.Add(header, 0, 0);
            root.SetColumnSpan(header, 2);

            // Devices.
            inputLabel = FieldLabel();
            inputBox = DeviceBox();
            outputLabel = FieldLabel();
            outputBox = DeviceBox();
            root.Controls.Add(inputLabel, 0, 1);
            root.Controls.Add(inputBox, 1, 1);
            root.Controls.Add(outputLabel, 0, 2);
            root.Controls.Add(outputBox, 1, 2);

            // Volume.
            volumeLabel = FieldLabel();
            TableLayoutPanel volumeRow = Grid(2);
            volumeRow.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            volumeRow.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            volumeRow.Dock = DockStyle.Fill;
            volumeRow.Margin = new Padding(0, S(4), 0, S(4));
            volumeBar = new TrackBar();
            volumeBar.Minimum = 0;
            volumeBar.Maximum = 100;
            volumeBar.SmallChange = 1;
            volumeBar.LargeChange = 5;
            volumeBar.TickStyle = TickStyle.None;
            volumeBar.Value = DefaultVolume;
            volumeBar.BackColor = Paper;
            volumeBar.Dock = DockStyle.Fill;
            volumeBar.Margin = Padding.Empty;
            volumeBar.ValueChanged += OnVolume;
            volumeValue = MakeLabel(boldFont, Ink);
            volumeValue.TextAlign = ContentAlignment.MiddleRight;
            volumeValue.Anchor = AnchorStyles.Right;
            volumeValue.MinimumSize = new Size(TextRenderer.MeasureText("100%", boldFont).Width + S(4), 0);
            volumeValue.Margin = new Padding(S(8), 0, 0, 0);
            volumeRow.Controls.Add(volumeBar, 0, 0);
            volumeRow.Controls.Add(volumeValue, 1, 0);
            root.Controls.Add(volumeLabel, 0, 3);
            root.Controls.Add(volumeRow, 1, 3);

            // Level meter.
            levelLabel = FieldLabel();
            meter = new LevelMeter(scale);
            meter.Font = smallFont;
            meter.BackColor = Paper;
            meter.Dock = DockStyle.Fill;
            meter.Height = S(30);
            meter.MinimumSize = new Size(S(120), S(30));
            meter.Margin = new Padding(0, S(4), 0, S(8));
            root.Controls.Add(levelLabel, 0, 4);
            root.Controls.Add(meter, 1, 4);

            // Status card: colored stripe + headline + detail.
            TableLayoutPanel card = Grid(2);
            card.BackColor = Tile;
            card.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, Math.Max(3, S(4))));
            card.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            card.Dock = DockStyle.Fill;
            card.Margin = new Padding(0, S(6), 0, S(10));
            statusStripe = new Panel();
            statusStripe.Dock = DockStyle.Fill;
            statusStripe.Margin = Padding.Empty;
            statusStripe.BackColor = Cyan;
            statusStripe.Height = 1;          // default 100 px would stretch the card row
            TableLayoutPanel cardText = Grid(1);
            cardText.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            cardText.Dock = DockStyle.Fill;
            cardText.Padding = new Padding(S(12), S(9), S(12), S(10));
            cardText.Margin = Padding.Empty;
            statusLabel = MakeLabel(boldFont, Cyan);
            statusLabel.Dock = DockStyle.Fill;
            statusLabel.Margin = new Padding(0, 0, 0, S(3));
            detailLabel = MakeLabel(baseFont, Ink);
            detailLabel.Dock = DockStyle.Fill;
            detailLabel.Margin = Padding.Empty;
            // Two lines reserved so ordinary messages do not make the window jump.
            detailLabel.MinimumSize = new Size(0, TextRenderer.MeasureText("가\nA", baseFont).Height);
            cardText.Controls.Add(statusLabel, 0, 0);
            cardText.Controls.Add(detailLabel, 0, 1);
            card.Controls.Add(statusStripe, 0, 0);
            card.Controls.Add(cardText, 1, 0);
            root.Controls.Add(card, 0, 5);
            root.SetColumnSpan(card, 2);

            // Buttons: refresh on the left, start/stop on the right.
            TableLayoutPanel buttons = Grid(4);
            buttons.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            buttons.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            buttons.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            buttons.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            buttons.Dock = DockStyle.Fill;
            buttons.Margin = new Padding(0, 0, 0, S(14));
            refreshButton = new FlatButton(scale, Paper, Edge, Ink);
            refreshButton.Margin = Padding.Empty;
            refreshButton.Click += delegate { listError = null; RefreshDevices(true); };
            startButton = new FlatButton(scale, Mint, Mint, Paper);
            startButton.Font = boldFont;
            startButton.Margin = new Padding(S(8), 0, 0, 0);
            startButton.Click += OnStart;
            stopButton = new FlatButton(scale, Amber, Amber, Paper);
            stopButton.Font = boldFont;
            stopButton.Margin = new Padding(S(8), 0, 0, 0);
            stopButton.Click += OnStop;
            buttons.Controls.Add(refreshButton, 0, 0);
            buttons.Controls.Add(startButton, 2, 0);
            buttons.Controls.Add(stopButton, 3, 0);
            root.Controls.Add(buttons, 0, 6);
            root.SetColumnSpan(buttons, 2);

            // Footer guide.
            Panel rule = new Panel();
            rule.BackColor = Edge;
            rule.Height = Math.Max(1, S(1));
            rule.Dock = DockStyle.Fill;
            rule.Margin = new Padding(0, 0, 0, S(10));
            root.Controls.Add(rule, 0, 7);
            root.SetColumnSpan(rule, 2);
            guideTitle = MakeLabel(kickerFont, Cyan);
            guideTitle.Margin = new Padding(0, 0, 0, S(5));
            root.Controls.Add(guideTitle, 0, 8);
            root.SetColumnSpan(guideTitle, 2);
            TableLayoutPanel guide = Grid(2);       // bullet column keeps wrapped lines indented
            guide.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            guide.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100f));
            guideOut = MakeLabel(smallFont, Muted);
            guideIn = MakeLabel(smallFont, Muted);
            speakerLabel = MakeLabel(smallFont, Dim);
            guideOut.Margin = new Padding(0, 0, 0, S(4));
            guideIn.Margin = new Padding(0, 0, 0, S(2));
            speakerLabel.Margin = Padding.Empty;
            for (int i = 0; i < 2; i++)
            {
                Label dot = MakeLabel(smallFont, Cyan);
                dot.Text = "•";
                dot.Dock = DockStyle.None;
                dot.Anchor = AnchorStyles.Top | AnchorStyles.Left;
                dot.Margin = new Padding(0, 0, S(6), 0);
                guide.Controls.Add(dot, 0, i);
            }
            guide.Controls.Add(guideOut, 1, 0);
            guide.Controls.Add(guideIn, 1, 1);
            guide.Controls.Add(speakerLabel, 1, 2);
            root.Controls.Add(guide, 0, 9);
            root.SetColumnSpan(guide, 2);

            Controls.Add(root);
            Panel accent = new Panel();     // 3 px top bar like the DSi panel heading
            accent.BackColor = Cyan;
            accent.Height = Math.Max(2, S(3));
            accent.Dock = DockStyle.Top;
            Controls.Add(accent);

            refreshTimer = new Timer();
            refreshTimer.Interval = RefreshMs;
            refreshTimer.Tick += delegate { RefreshDevices(false); };
            meterTimer = new Timer();
            meterTimer.Interval = MeterMs;
            meterTimer.Tick += OnMeter;

            ApplyLanguage();
            ResumeLayout(true);
            FitHeight(true);
        }

        // ---- small helpers -------------------------------------------------------------

        int S(int v) { return (int)Math.Round(v * scale); }

        string T(string ko, string en) { return korean ? ko : en; }

        // Screen.FromControl would create the window handle early and break CenterScreen.
        Rectangle WorkArea()
        {
            return IsHandleCreated ? Screen.FromControl(this).WorkingArea : Screen.PrimaryScreen.WorkingArea;
        }

        static string PickFamily()
        {
            string[] wanted = { "Malgun Gothic", "Segoe UI" };
            foreach (string name in wanted)
            {
                foreach (FontFamily f in FontFamily.Families)
                    if (string.Equals(f.Name, name, StringComparison.OrdinalIgnoreCase))
                        return f.Name;
            }
            return SystemFonts.MessageBoxFont.FontFamily.Name;
        }

        static TableLayoutPanel Grid(int columns)
        {
            TableLayoutPanel t = new TableLayoutPanel();
            t.ColumnCount = columns;
            t.AutoSize = true;
            t.AutoSizeMode = AutoSizeMode.GrowAndShrink;
            t.Dock = DockStyle.Fill;
            t.Margin = Padding.Empty;
            t.Padding = Padding.Empty;
            t.BackColor = Color.Transparent;
            return t;
        }

        static Label MakeLabel(Font font, Color color)
        {
            Label l = new Label();
            l.AutoSize = true;
            l.UseMnemonic = false;
            l.Font = font;
            l.ForeColor = color;
            l.BackColor = Color.Transparent;
            l.Dock = DockStyle.Fill;
            return l;
        }

        Label FieldLabel()
        {
            Label l = MakeLabel(baseFont, Muted);
            l.Dock = DockStyle.None;
            l.Anchor = AnchorStyles.Left;
            l.Margin = new Padding(0, S(4), S(14), S(4));
            return l;
        }

        ComboBox DeviceBox()
        {
            ComboBox b = new ComboBox();
            b.DropDownStyle = ComboBoxStyle.DropDownList;
            b.DrawMode = DrawMode.OwnerDrawFixed;
            b.FlatStyle = FlatStyle.Flat;
            b.BackColor = Tile;
            b.ForeColor = Ink;
            b.Font = baseFont;
            b.ItemHeight = baseFont.Height + S(8);
            b.MaxDropDownItems = 10;
            b.IntegralHeight = false;
            b.Dock = DockStyle.Fill;
            b.Margin = new Padding(0, S(4), 0, S(4));
            b.DrawItem += OnDrawItem;
            b.SelectionChangeCommitted += OnPick;
            b.SizeChanged += delegate { FitDropWidth(b); };
            return b;
        }

        sealed class Item
        {
            public readonly Endpoint Device;
            public Item(Endpoint e) { Device = e; }
            public override string ToString() { return Device.ToString(); }
        }

        static Endpoint Selected(ComboBox box)
        {
            Item it = box.SelectedItem as Item;
            return it == null ? null : it.Device;
        }

        static int IndexOf(ComboBox box, string id)
        {
            if (id == null) return -1;
            for (int i = 0; i < box.Items.Count; i++)
            {
                Item it = box.Items[i] as Item;
                if (it != null && it.Device.Id == id) return i;
            }
            return -1;
        }

        // ---- language ------------------------------------------------------------------

        void ApplyLanguage()
        {
            SuspendLayout();
            Text = T("DSi Fliptune USB 오디오 모니터", "DSi Fliptune USB Audio Monitor");
            kickerLabel.Text = "DSi MUSIC · USB-C";
            titleLabel.Text = T("오디오 모니터", "Audio Monitor");
            subtitleLabel.Text = T("DSi에서 오는 소리를 PC의 이어폰으로 듣습니다.",
                                   "Listen to the DSi's USB audio on the PC's earphones.");
            langButton.Text = korean ? "English" : "한국어";
            tips.SetToolTip(langButton, T("Switch to English", "한국어로 전환"));
            inputLabel.Text = T("DSi 입력", "DSi input");
            outputLabel.Text = T("PC 출력", "PC output");
            volumeLabel.Text = T("음량", "Volume");
            levelLabel.Text = T("레벨", "Level");
            inputBox.AccessibleName = inputLabel.Text;
            outputBox.AccessibleName = outputLabel.Text;
            volumeBar.AccessibleName = volumeLabel.Text;
            refreshButton.Text = T("새로고침", "Refresh");
            tips.SetToolTip(refreshButton, T("연결된 오디오 장치를 다시 찾습니다.", "Look for audio devices again."));
            startButton.Text = T("시작", "Start");
            stopButton.Text = T("정지", "Stop");
            guideTitle.Text = T("연결 방법", "HOW TO CONNECT");
            guideOut.Text = T("이어폰은 PC에 꽂고 DSi 파일 목록에서 X → Y → Y로 USB를 여세요.",
                              "Plug headphones into the PC. In the DSi file list, press X → Y → Y. Choose Send DSi sound to the PC and press A.");
            guideIn.Text = T("PC 소리를 DSi로 듣기 모드는 Windows에서 ‘DSi Music Speaker’를 고르세요.",
                             "For PC to DSi, select Play PC sound on the DSi and choose “DSi Music Speaker” as your Windows output.");
            volumeValue.Text = volumeBar.Value + "%";
            UpdateSpeaker();
            UpdateTip(inputBox);
            UpdateTip(outputBox);
            inputBox.Invalidate();
            outputBox.Invalidate();
            UpdateUi();
            ResumeLayout(true);
            if (IsHandleCreated) FitHeight(true);
        }

        void UpdateSpeaker()
        {
            if (!listed)
                speakerLabel.Text = "";
            else if (speakerPresent)
                speakerLabel.Text = T("Windows에서 DSi Music Speaker를 사용할 수 있습니다.", "DSi Music Speaker is present as a Windows output.");
            else
                speakerLabel.Text = T("DSi Music Speaker는 지금 보이지 않습니다.", "DSi Music Speaker is not present right now.");
            speakerLabel.ForeColor = speakerPresent ? Mint : Dim;
        }

        // ---- device lists --------------------------------------------------------------

        void RefreshDevices(bool force)
        {
            if (link != null) return;                         // lists are frozen while connected
            if (!force && (inputBox.DroppedDown || outputBox.DroppedDown)) return;
            List<Endpoint> inputs, outputs;
            bool speaker;
            try
            {
                inputs = Devices.Inputs();
                outputs = Devices.Outputs();
                speaker = Devices.HasSpeaker();
                attached = !speaker && inputs.Count == 0 ? WindowsAudio.AttachedUsb() : UsbPresence.None;
            }
            catch (Exception ex)
            {
                listError = ex.Message;
                UpdateUi();
                return;
            }
            listError = null;
            listed = true;
            inputCount = inputs == null ? 0 : inputs.Count;
            outputCount = outputs == null ? 0 : outputs.Count;
            speakerPresent = speaker;
            Fill(inputBox, inputs, ref wantedInput, true);
            Fill(outputBox, outputs, ref wantedOutput, false);
            UpdateSpeaker();
            UpdateUi();
        }

        void Fill(ComboBox box, List<Endpoint> list, ref string wanted, bool autoSingle)
        {
            if (list == null) list = new List<Endpoint>();
            StringBuilder sig = new StringBuilder();
            foreach (Endpoint e in list)
                sig.Append(e.Id).Append('\u0001').Append(e.Name).Append('\u0002');
            string signature = sig.ToString();
            bool same = signature == (box.Tag as string);

            if (!same)
            {
                populating = true;
                try
                {
                    box.BeginUpdate();
                    box.Items.Clear();
                    foreach (Endpoint e in list)
                        if (e != null) box.Items.Add(new Item(e));
                    box.EndUpdate();
                    box.Tag = signature;
                    box.SelectedIndex = IndexOf(box, wanted);
                }
                finally { populating = false; }
                FitDropWidth(box);
            }
            // A single verified DSi input is selected in the list only; nothing starts.
            if (autoSingle && box.SelectedIndex < 0 && box.Items.Count == 1)
            {
                populating = true;
                try { box.SelectedIndex = 0; }
                finally { populating = false; }
                wanted = Selected(box).Id;
            }
            UpdateTip(box);
            box.Invalidate();
        }

        void FitDropWidth(ComboBox box)
        {
            int widest = box.Width;
            int pad = S(16) + SystemInformation.VerticalScrollBarWidth;
            foreach (object o in box.Items)
            {
                int w = TextRenderer.MeasureText(o.ToString(), box.Font, Size.Empty, TextFormatFlags.NoPrefix).Width + pad;
                if (w > widest) widest = w;
            }
            int limit = WorkArea().Width - S(40);
            box.DropDownWidth = Math.Max(box.Width, Math.Min(widest, limit));
        }

        void UpdateTip(ComboBox box)
        {
            Endpoint e = Selected(box);
            string tip;
            if (e == null)
                tip = Placeholder(box);
            else
            {
                tip = e.Name ?? e.Id;
                if (!string.IsNullOrEmpty(e.Product) && e.Product != e.Name)
                    tip += "\n" + e.Product;
            }
            tips.SetToolTip(box, tip);
        }

        string Placeholder(ComboBox box)
        {
            if (box == inputBox)
            {
                if (box.Items.Count == 0) return T("DSi 입력을 찾지 못함", "No DSi input found");
                return T("DSi 입력을 고르세요", "Choose the DSi input");
            }
            if (box.Items.Count == 0) return T("출력 장치 없음", "No output device");
            return T("들을 출력 장치를 직접 고르세요", "Choose where to listen");
        }

        void OnDrawItem(object sender, DrawItemEventArgs e)
        {
            ComboBox box = (ComboBox)sender;
            bool edit = (e.State & DrawItemState.ComboBoxEdit) != 0;
            bool hot = !edit && (e.State & DrawItemState.Selected) != 0;
            Color back = hot ? Edge : (box.Enabled ? Tile : Paper);
            using (SolidBrush b = new SolidBrush(back))
                e.Graphics.FillRectangle(b, e.Bounds);

            string text;
            Color fore;
            if (e.Index < 0 || e.Index >= box.Items.Count)
            {
                text = Placeholder(box);
                fore = box.Items.Count == 0 ? Dim : Muted;
            }
            else
            {
                text = box.Items[e.Index].ToString();
                fore = box.Enabled ? Ink : Muted;
            }
            Rectangle r = Rectangle.FromLTRB(e.Bounds.Left + S(8), e.Bounds.Top, e.Bounds.Right - S(4), e.Bounds.Bottom);
            TextRenderer.DrawText(e.Graphics, text, box.Font, r, fore,
                TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis |
                TextFormatFlags.SingleLine | TextFormatFlags.NoPrefix);
            if (edit && box.Focused && (e.State & DrawItemState.NoFocusRect) == 0)
            {
                using (Pen p = new Pen(Cyan))
                    e.Graphics.DrawRectangle(p, e.Bounds.X, e.Bounds.Y, e.Bounds.Width - 1, e.Bounds.Height - 1);
            }
        }

        void OnPick(object sender, EventArgs e)
        {
            if (populating) return;
            ComboBox box = (ComboBox)sender;
            Endpoint ep = Selected(box);
            if (box == inputBox) wantedInput = ep == null ? null : ep.Id;
            else wantedOutput = ep == null ? null : ep.Id;
            UpdateTip(box);
            UpdateUi();
        }

        // ---- connection ----------------------------------------------------------------

        void OnStart(object sender, EventArgs e)
        {
            if (link != null) return;
            Endpoint source = Selected(inputBox);
            Endpoint output = Selected(outputBox);
            if (source == null || output == null) { UpdateUi(); return; }
            linkError = null;
            try
            {
                link = new AudioLink(source, output, volumeBar.Value);
            }
            catch (Exception ex)
            {
                link = null;
                linkError = ex.Message;
            }
            if (link != null)
            {
                refreshTimer.Stop();
                meter.Reset();
                meterTimer.Start();
            }
            UpdateUi();
            if (link != null) stopButton.Focus();
        }

        void OnStop(object sender, EventArgs e)
        {
            StopLink();
            AfterStop();
            startButton.Focus();
        }

        void OnMeter(object sender, EventArgs e)
        {
            AudioLink l = link;
            if (l == null) { meterTimer.Stop(); return; }
            string err = l.Error;
            if (err != null)
            {
                StopLink();
                linkError = err;
                AfterStop();
                return;
            }
            meter.SetLevels(l.Left, l.Right);
            UpdateUi();
        }

        void OnVolume(object sender, EventArgs e)
        {
            volumeValue.Text = volumeBar.Value + "%";
            AudioLink l = link;
            if (l != null) l.Volume = volumeBar.Value;
        }

        void StopLink()
        {
            meterTimer.Stop();
            AudioLink l = link;
            link = null;
            if (l != null)
            {
                try { l.Dispose(); }
                catch (Exception ex) { if (linkError == null) linkError = ex.Message; }
            }
        }

        void AfterStop()
        {
            meter.Reset();
            RefreshDevices(true);
            UpdateUi();
            if (!IsDisposed && !Disposing) refreshTimer.Start();
        }

        // ---- status --------------------------------------------------------------------

        void Describe(out string head, out string detail, out Color color)
        {
            Endpoint input = Selected(inputBox);
            Endpoint output = Selected(outputBox);
            if (link != null)
            {
                if (link.Playing)
                {
                    head = T("재생 중", "Playing");
                    detail = T("DSi → ", "DSi → ") + Short(output) + "\n" +
                             T("재버퍼링 " + link.Rebuffers + "회", "Rebuffers: " + link.Rebuffers);
                    color = Mint;
                }
                else
                {
                    head = T("연결 중…", "Connecting…");
                    detail = T("DSi 입력과 출력 장치를 여는 중입니다.", "Opening the DSi input and the output device.");
                    color = Cyan;
                }
                return;
            }
            if (linkError != null)
            {
                head = T("연결이 멈췄습니다", "Audio stopped");
                detail = linkError + "\n" + T("장치를 확인한 뒤 다시 시작을 누르세요.", "Check the devices, then press Start again.");
                color = Coral;
                return;
            }
            if (listError != null)
            {
                head = T("오디오 장치 목록을 읽지 못했습니다", "Could not list audio devices");
                detail = listError + "\n" + T("잠시 후 새로고침을 누르세요.", "Press Refresh in a moment.");
                color = Coral;
                return;
            }
            if (!listed)
            {
                head = T("장치를 찾는 중", "Looking for devices");
                detail = T("잠시 기다려 주세요.", "Please wait.");
                color = Cyan;
                return;
            }
            if (input == null)
            {
                color = Amber;
                if (inputCount == 0 && speakerPresent)
                {
                    head = T("PC → DSi 스피커 모드", "PC → DSi speaker mode");
                    detail = T("Windows 출력을 DSi Music Speaker로 바꾸세요. 이 앱을 닫아도 됩니다.",
                               "Choose DSi Music Speaker in Windows sound settings. You can close this app.");
                    color = Mint;
                }
                else if (inputCount == 0 && (attached & (UsbPresence.Source | UsbPresence.Speaker)) != 0)
                {
                    head = T("USB 연결됨 · 오디오 장치 대기 중", "USB connected · waiting for audio");
                    detail = T("Windows 소리 설정에서 DSi Music 장치가 사용 가능한지 확인하세요.",
                               "Check that the DSi Music device is enabled in Windows sound settings.");
                }
                else if (inputCount == 0 && (attached & UsbPresence.Boot) != 0)
                {
                    head = T("RP2040 부트로더 감지", "RP2040 bootloader detected");
                    detail = T("DSpico라면 안전하게 제거하고 USB를 분리하세요.\nDSi에서 USB판을 켠 뒤 다시 연결하세요.",
                               "If this is DSpico, safely eject and unplug it.\nStart USB in DSi Fliptune on the DSi before reconnecting.");
                }
                else if (inputCount == 0)
                {
                    head = wantedInput != null ? T("DSi가 분리되었습니다", "The DSi was disconnected")
                                               : T("DSi를 기다리는 중", "Waiting for the DSi");
                    detail = T("DSi에서 USB 오디오를 시작하고 안내가 뜨면 DSpico와 PC를 연결하세요.",
                               "Start USB audio on your DSi and connect DSpico to the PC with a USB data cable when prompted.");
                }
                else
                {
                    head = T("DSi 입력을 고르세요", "Choose the DSi input");
                    detail = T("DSi 입력이 여러 개 보입니다. 들을 DSi를 목록에서 고르세요.",
                               "More than one DSi input is present. Pick the one to listen to.");
                }
                return;
            }
            if (output == null)
            {
                if (wantedOutput != null)
                {
                    head = T("선택한 출력 장치가 분리되었습니다", "The chosen output was disconnected");
                    detail = T("이어폰을 다시 꽂으면 같은 장치가 다시 선택됩니다. 다른 장치를 쓰려면 직접 고르세요.",
                               "Plug the earphones back in to reselect them, or choose another output yourself.");
                    color = Amber;
                }
                else if (outputCount == 0)
                {
                    head = T("출력 장치가 없습니다", "No output device");
                    detail = T("USB-C 이어폰을 PC에 꽂으세요. 자동으로 다른 출력으로 바꾸지 않습니다.",
                               "Plug the USB-C earphones into the PC. The output is never switched for you.");
                    color = Amber;
                }
                else
                {
                    head = T("들을 출력 장치를 고르세요", "Choose where to listen");
                    detail = T("PC 출력 목록에서 이어폰을 직접 고르세요. 자동으로 고르지 않습니다.",
                               "Pick the earphones in the PC output list. Nothing is chosen for you.");
                    color = Cyan;
                }
                return;
            }
            head = T("준비됨", "Ready");
            detail = T("시작을 누르면 DSi 소리가 고른 PC 출력으로 나옵니다.",
                       "Press Start to hear the DSi on the chosen PC output.");
            color = Mint;
        }

        static string Short(Endpoint e)
        {
            if (e == null) return "";
            string s = e.Name ?? e.Id ?? "";
            return s.Length > 60 ? s.Substring(0, 57) + "…" : s;
        }

        void UpdateUi()
        {
            bool idle = link == null;
            bool ready = idle && Selected(inputBox) != null && Selected(outputBox) != null;
            SetEnabled(inputBox, idle);
            SetEnabled(outputBox, idle);
            SetEnabled(refreshButton, idle);
            SetEnabled(startButton, ready);
            SetEnabled(stopButton, !idle);

            string head, detail;
            Color color;
            Describe(out head, out detail, out color);
            bool changed = false;
            if (statusLabel.Text != head) { statusLabel.Text = head; changed = true; }
            if (detailLabel.Text != detail) { detailLabel.Text = detail; changed = true; }
            if (statusLabel.ForeColor != color) { statusLabel.ForeColor = color; statusStripe.BackColor = color; }
            if (changed)
            {
                tips.SetToolTip(detailLabel, linkError ?? listError ?? "");
                if (IsHandleCreated) FitHeight(false);
            }
        }

        static void SetEnabled(Control c, bool on)
        {
            if (c.Enabled != on) { c.Enabled = on; c.Invalidate(); }
        }

        // Grows the window to show everything; exact=true also shrinks it (start, language).
        void FitHeight(bool exact)
        {
            if (WindowState != FormWindowState.Normal) return;
            root.PerformLayout();
            int need = root.Bottom - AutoScrollPosition.Y;
            int limit = WorkArea().Height - (Height - ClientSize.Height);
            int target = Math.Min(need, limit);
            if (exact ? ClientSize.Height != target : ClientSize.Height < target)
                Height = target + (Height - ClientSize.Height);   // keep the outer width as is
            // AutoScroll may keep a stale scroll bar after growing; drop it when all fits.
            if (VerticalScroll.Visible && root.Bottom - AutoScrollPosition.Y <= ClientSize.Height)
            {
                AutoScroll = false;
                AutoScroll = true;
                root.PerformLayout();
            }
        }

        // ---- lifetime ------------------------------------------------------------------

        protected override void OnShown(EventArgs e)
        {
            base.OnShown(e);
            RefreshDevices(true);
            FitHeight(true);
            refreshTimer.Start();
            if (startButton.Enabled) startButton.Focus();
            else if (Selected(outputBox) == null && outputBox.Items.Count > 0) outputBox.Focus();
        }

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            refreshTimer.Stop();
            StopLink();
            base.OnFormClosing(e);
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing)
            {
                refreshTimer.Stop();
                StopLink();
                refreshTimer.Dispose();
                meterTimer.Dispose();
                tips.Dispose();
            }
            base.Dispose(disposing);
            if (disposing)
            {
                baseFont.Dispose();
                boldFont.Dispose();
                smallFont.Dispose();
                kickerFont.Dispose();
                titleFont.Dispose();
            }
        }

        // ---- controls ------------------------------------------------------------------

        sealed class FlatButton : Button
        {
            readonly float scale;
            readonly Color fill, line, ink;
            bool hover, down;

            public FlatButton(float scale, Color fill, Color line, Color ink)
            {
                this.scale = scale;
                this.fill = fill;
                this.line = line;
                this.ink = ink;
                SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint |
                         ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
                FlatStyle = FlatStyle.Flat;
                FlatAppearance.BorderSize = 0;
                UseVisualStyleBackColor = false;
                UseMnemonic = false;
                AutoSize = true;
                AutoSizeMode = AutoSizeMode.GrowAndShrink;
                Cursor = Cursors.Hand;
            }

            int S(int v) { return (int)Math.Round(v * scale); }

            public override Size GetPreferredSize(Size proposedSize)
            {
                Size t = TextRenderer.MeasureText(Text, Font, Size.Empty, TextFormatFlags.NoPrefix | TextFormatFlags.SingleLine);
                return new Size(Math.Max(S(84), t.Width + S(28)), t.Height + S(14));
            }

            protected override void OnMouseEnter(EventArgs e) { hover = true; Invalidate(); base.OnMouseEnter(e); }
            protected override void OnMouseLeave(EventArgs e) { hover = false; down = false; Invalidate(); base.OnMouseLeave(e); }
            protected override void OnMouseDown(MouseEventArgs e) { if (e.Button == MouseButtons.Left) down = true; Invalidate(); base.OnMouseDown(e); }
            protected override void OnMouseUp(MouseEventArgs e) { down = false; Invalidate(); base.OnMouseUp(e); }
            protected override void OnEnabledChanged(EventArgs e) { hover = false; down = false; Invalidate(); base.OnEnabledChanged(e); }

            static Color Mix(Color a, Color b, float t)
            {
                return Color.FromArgb((int)(a.R + (b.R - a.R) * t), (int)(a.G + (b.G - a.G) * t), (int)(a.B + (b.B - a.B) * t));
            }

            protected override void OnPaint(PaintEventArgs e)
            {
                Graphics g = e.Graphics;
                Color back, border, fore;
                if (!Enabled) { back = Tile; border = Tile; fore = Dim; }
                else
                {
                    back = down ? Mix(fill, Paper, 0.25f) : hover ? Mix(fill, Ink, 0.15f) : fill;
                    border = hover ? Mix(line, Ink, 0.3f) : line;
                    fore = ink;
                }
                Rectangle r = new Rectangle(0, 0, Width - 1, Height - 1);
                using (SolidBrush b = new SolidBrush(back)) g.FillRectangle(b, r);
                using (Pen p = new Pen(border)) g.DrawRectangle(p, r);
                TextRenderer.DrawText(g, Text, Font, ClientRectangle, fore,
                    TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter |
                    TextFormatFlags.SingleLine | TextFormatFlags.NoPrefix | TextFormatFlags.EndEllipsis);
                if (Focused && ShowFocusCues && Enabled)
                {
                    Rectangle f = Rectangle.Inflate(r, -S(3), -S(3));
                    using (Pen p = new Pen(fill == Paper ? Cyan : Paper))
                    {
                        p.DashStyle = System.Drawing.Drawing2D.DashStyle.Dot;
                        g.DrawRectangle(p, f);
                    }
                }
            }
        }

        // Two horizontal L/R bars on a -48..0 dBFS scale with peak hold.
        sealed class LevelMeter : Control
        {
            const double FloorDb = -48.0;
            readonly float scale;
            float left, right, holdL, holdR;
            int ticksL, ticksR;

            public LevelMeter(float scale)
            {
                this.scale = scale;
                SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint |
                         ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
                SetStyle(ControlStyles.Selectable, false);
                TabStop = false;
            }

            int S(int v) { return (int)Math.Round(v * scale); }

            public void Reset()
            {
                left = right = holdL = holdR = 0f;
                ticksL = ticksR = 0;
                Invalidate();
            }

            public void SetLevels(int l, int r)
            {
                Step(ref left, ref holdL, ref ticksL, Norm(l));
                Step(ref right, ref holdR, ref ticksR, Norm(r));
                Invalidate();
            }

            static float Norm(int v)
            {
                if (v <= 0) return 0f;
                double db = 20.0 * Math.Log10(Math.Min(v, 32768) / 32768.0);
                if (db <= FloorDb) return 0f;
                return (float)((db - FloorDb) / -FloorDb);
            }

            static void Step(ref float level, ref float hold, ref int ticks, float target)
            {
                level = target >= level ? target : Math.Max(target, level - 0.04f);
                if (target >= hold) { hold = target; ticks = 16; }
                else if (ticks > 0) ticks--;
                else hold = Math.Max(0f, hold - 0.015f);
            }

            protected override void OnPaint(PaintEventArgs e)
            {
                Graphics g = e.Graphics;
                g.Clear(BackColor);
                int gap = S(4);
                int labelW = TextRenderer.MeasureText("R", Font).Width + S(4);
                int barH = Math.Max(4, (Height - gap) / 2);
                Bar(g, 0, "L", left, holdL, labelW, barH);
                Bar(g, barH + gap, "R", right, holdR, labelW, barH);
            }

            void Bar(Graphics g, int y, string name, float level, float hold, int labelW, int h)
            {
                TextRenderer.DrawText(g, name, Font, new Rectangle(0, y, labelW, h), Muted,
                    TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
                Rectangle track = new Rectangle(labelW, y, Width - labelW, h);
                if (track.Width <= 0) return;
                int seg = Math.Max(3, S(6));
                int space = Math.Max(1, S(2));
                int n = Math.Max(8, (track.Width + space) / (seg + space));
                float step = (track.Width + space) / (float)n;
                int holdIndex = hold > 0f ? Math.Min(n - 1, (int)(hold * n)) : -1;
                using (SolidBrush off = new SolidBrush(Tile))
                using (SolidBrush on = new SolidBrush(Mint))
                {
                    for (int i = 0; i < n; i++)
                    {
                        int x0 = track.Left + (int)(i * step);
                        int x1 = track.Left + (int)((i + 1) * step) - space;
                        if (i == n - 1) x1 = track.Right;
                        Rectangle r = new Rectangle(x0, y, Math.Max(1, x1 - x0), h);
                        float pos = (i + 0.5f) / n;
                        bool lit = pos <= level;
                        if (lit || i == holdIndex)
                        {
                            on.Color = i == holdIndex && !lit ? Ink
                                     : pos < 0.75f ? Mint          // below -12 dBFS
                                     : pos < 0.9375f ? Amber       // -12..-3 dBFS
                                     : Coral;                      // above -3 dBFS
                            g.FillRectangle(on, r);
                        }
                        else g.FillRectangle(off, r);
                    }
                }
            }
        }
    }
}
