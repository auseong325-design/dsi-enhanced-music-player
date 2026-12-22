namespace DsiMusic.Desktop;

// PC interface scale and the two full-window layouts. Scale 0 follows the
// window and the monitor DPI (the 0.53 behaviour). A fixed percentage is
// relative to the monitor DPI; the window grows to fit it when it can, and
// otherwise the view is reduced and ScaleLimited reports the constraint.
internal sealed partial class StudioForm
{
    internal static readonly int[] ScaleSteps = [75, 90, 100, 110, 125, 150];
    // The smallest logical canvas each layout can draw without overlap.
    internal const float FullWidth = 884, FullHeight = 562, MiniWidth = 275, MiniHeight = 435;
    internal const float MiniDefaultWidth = 320, MiniDefaultHeight = 512;
    private bool scaleLimited;

    /// <summary>Columns of the skin grid, for Up and Down on the theme page. Set by the drawing code.</summary>
    internal int ThemeColumns = 7;

    /// <summary>True for the practical library layout. Always false in the mini player.</summary>
    public bool LibraryLayout => !mini && (skin.Id switch { "itunes" => prefs.TunesLibrary, "ipod" => prefs.PodLibrary, _ => prefs.Library });

    /// <summary>Saved scale: 0 = Auto, otherwise one of ScaleSteps.</summary>
    public int ScalePercent => prefs.Scale;

    /// <summary>The scale actually drawn, relative to the monitor DPI.</summary>
    public int EffectiveScalePercent => (int)Math.Round(zoom * 9600f / Math.Max(1, DeviceDpi));

    /// <summary>The window or the monitor is too small for the chosen scale.</summary>
    public bool ScaleLimited => scaleLimited;

    private float Dpi => DeviceDpi / 96f;
    private float ScaleFactor => prefs.Scale == 0 ? 1 : prefs.Scale / 100f;

    internal static bool ValidScale(int percent) => percent == 0 || Array.IndexOf(ScaleSteps, percent) >= 0;

    // The zoom for LayoutDesk. Kept separate so a test can check the arithmetic.
    private float ChooseZoom()
    {
        float minW = mini ? MiniWidth : FullWidth, minH = mini ? MiniHeight : FullHeight;
        float fit = Math.Min(ClientSize.Width / minW, ClientSize.Height / minH);
        if (prefs.Scale == 0 || mini)
        {
            // Mini: the window itself was sized for the scale (see MiniSize).
            float natural = Math.Min(ClientSize.Width / (mini ? MiniDefaultWidth : 1060f),
                                     ClientSize.Height / (mini ? MiniDefaultHeight : 660f));
            scaleLimited = false;
            return Math.Min(Math.Max(Dpi, natural), fit);
        }
        float wanted = Dpi * ScaleFactor;
        scaleLimited = fit < wanted - .005f;
        return Math.Min(wanted, fit);
    }

    private Size MiniSize()
    {
        var area = Screen.FromControl(this).WorkingArea;
        return new Size(Math.Min(area.Width, ScalePixel(MiniDefaultWidth * ScaleFactor)),
                        Math.Min(area.Height, ScalePixel(MiniDefaultHeight * ScaleFactor)));
    }

    /// <summary>Switch between the DS deck and the library layout. Leaves the mini player first.</summary>
    public void ToggleLayout()
    {
        if (mini) Mini();
        if (skin.Id == "itunes") prefs.TunesLibrary = !prefs.TunesLibrary;
        else if (skin.Id == "ipod") prefs.PodLibrary = !prefs.PodLibrary;
        else prefs.Library = !prefs.Library;
        Remember();
        focus = null;
        SetHover(null);
        LayoutDesk();
        ShowFiles();
        Notify(LibraryLayout ? T("실용형 보기", "Library view") : T("DS 보기", "DS view"), 2500);
    }

    /// <summary>Set the interface scale: 0 = Auto, or 75, 90, 100, 110, 125, 150.</summary>
    public void SetScale(int percent)
    {
        if (!ValidScale(percent)) throw new ArgumentOutOfRangeException(nameof(percent));
        prefs.Scale = percent;
        Remember();
        FitScale();
        string label = percent == 0 ? T("자동", "Auto") : percent + "%";
        Notify(scaleLimited ?
            T($"배율 {label} · 창이나 화면이 작아 {EffectiveScalePercent}%로 표시합니다.",
              $"Scale {label} · Shown at {EffectiveScalePercent}% because the window or screen is too small.") :
            T("배율 ", "Scale ") + label, scaleLimited ? 7000 : 2500);
    }

    // Ctrl + and Ctrl −. From Auto, step from the scale currently drawn.
    private void StepScale(int direction)
    {
        int current = prefs.Scale == 0 ? EffectiveScalePercent : prefs.Scale;
        int next = direction > 0 ? ScaleSteps.FirstOrDefault(s => s > current, 0) :
            ScaleSteps.LastOrDefault(s => s < current, 0);
        if (next == 0) { Notify(T("배율 한계", "Scale limit") + "  ·  " + current + "%", 2000); return; }
        SetScale(next);
    }

    // Grow a normal window to the scale, within the working area of its monitor.
    private void FitScale()
    {
        SetBoundsForDisplay();
        var area = Screen.FromControl(this).WorkingArea;
        if (mini)
        {
            Size = MiniSize();
        }
        else if (WindowState == FormWindowState.Normal && prefs.Scale != 0)
        {
            float wanted = Dpi * ScaleFactor;
            var client = new Size(Math.Max(ClientSize.Width, (int)Math.Ceiling(FullWidth * wanted)),
                                  Math.Max(ClientSize.Height, (int)Math.Ceiling(FullHeight * wanted)));
            var outer = SizeFromClientSize(client);
            if (outer != Size)
                Size = new Size(Math.Min(area.Width, outer.Width), Math.Min(area.Height, outer.Height));
        }
        KeepOnScreen();
        LayoutDesk();
        ShowFiles();
    }

    private void KeepOnScreen()
    {
        // The offscreen test window stays where the test placed it.
        if (WindowState != FormWindowState.Normal || testing) return;
        var area = Screen.FromControl(this).WorkingArea;
        if (Width > area.Width || Height > area.Height)
            Size = new Size(Math.Min(Width, area.Width), Math.Min(Height, area.Height));
        Location = new Point(Math.Clamp(Left, area.Left, Math.Max(area.Left, area.Right - Width)),
                             Math.Clamp(Top, area.Top, Math.Max(area.Top, area.Bottom - Height)));
    }
}
