using DsiMusic.Wifi;
using System.Security.Cryptography;
using System.Text.Json;

namespace DsiMusic.Desktop;

internal enum Sheet { Music, Send, Receive, Convert, Devices, Themes, Drawer }
internal enum Source { Local, Wifi, Usb }
internal sealed class Preferences
{
    // 0 or missing: 0.53 and earlier. 2: one-step skins, scale, layout and library.
    internal const int Current = 2;
    public int Version { get; set; }
    public string Theme { get; set; } = "crystal";
    public bool Sound { get; set; } = true;
    public bool Blur { get; set; } = true;
    public bool Motion { get; set; } = true;
    public int Volume { get; set; } = 30;
    public int UsbVolume { get; set; } = 25;
    public bool UsbAuto { get; set; } = true;   // listen as soon as the DSi sends sound
    public string UsbOutput { get; set; } = ""; // endpoint chosen by the user, "" = not yet
    public bool English { get; set; }
    public Sheet LastPage { get; set; } = Sheet.Themes;
    public string Inbox { get; set; } = "";
    public string Export { get; set; } = "";
    public string Drawer { get; set; } = "";       // the drawer opened last, chosen by the user
    public string DrawerCopy { get; set; } = "";
    public string DrawerBackup { get; set; } = "";
    public string Preset { get; set; } = "balanced";
    public int Minutes { get; set; } = 20;
    public int Width { get; set; }
    public int Height { get; set; }
    public int Scale { get; set; }              // 0 = Auto
    public bool PodLibrary { get; set; }
    public bool TunesLibrary { get; set; } = true;
    public bool Library { get; set; }           // false = the DS deck layout
    public string LastFolder { get; set; } = "";
    public int Sort { get; set; }               // 0 library order, 1 title, 2 artist, 3 album
    public bool Descending { get; set; }
    public int Panel { get; set; }              // display panel: 0 spectrum, 1 wave, 2 level needles, 3 skin motif
    public bool Remaining { get; set; }         // the clock counts down
    public int? LyricX { get; set; }
    public int? LyricY { get; set; }
    public bool DeskLyrics { get; set; }        // one lyric line over the desktop
    public bool Bubble { get; set; } = true;    // song change notice while the window is away
    public bool Icon { get; set; } = true;      // the small music box beside the wordmark
    public bool SongLink { get; set; }          // the song of this PC goes to the DSi
    public bool SongHistory { get; set; }       // songs heard on this PC are written down, on this PC only
    public string LyricFolder { get; set; } = ""; // .lrc files beside those of the library
    public int SlipColor { get; set; }

    public static Preferences Read(string? path)
    {
        if (path == null) return new();
        try
        {
            var file = new FileInfo(path);
            if (!file.Exists || file.Length > 32768) return new();
            var p = JsonSerializer.Deserialize<Preferences>(File.ReadAllBytes(path)) ?? new();
            p.Theme ??= "crystal";
            p.Inbox ??= "";
            p.Export ??= "";
            p.Drawer ??= "";
            p.DrawerCopy ??= "";
            p.DrawerBackup ??= "";
            p.Preset ??= "balanced";
            p.LastFolder ??= "";
            p.UsbOutput ??= "";
            p.LyricFolder ??= "";
            p.Migrate();
            if (!Enum.IsDefined(p.LastPage)) p.LastPage = Sheet.Themes;
            p.Minutes = Math.Clamp(p.Minutes, 1, 20);
            p.Volume = Math.Clamp(p.Volume, 0, 100);
            p.UsbVolume = Math.Clamp(p.UsbVolume, 0, 100);
            return p;
        }
        catch (Exception e) when (e is IOException or JsonException or UnauthorizedAccessException) { return new(); }
    }

    // Older files keep every value they had. Out-of-range new values reset alone.
    internal void Migrate()
    {
        if (Version < 2)
        {
            // 0.53 saved only the applied skin, never a preview, so the theme
            // carries over. Its window size was in 96-DPI units, as now.
            Scale = 0;
            Library = false;
        }
        if (Scale != 0 && Array.IndexOf(StudioForm.ScaleSteps, Scale) < 0) Scale = 0;
        if (Sort is < 0 or > 3) Sort = 0;
        if (Panel is < 0 or > 3) Panel = 0;
        if (LyricX is < -100000 or > 100000 || LyricY is < -100000 or > 100000) LyricX = LyricY = null;
        if (Width is < 0 or > 10000) Width = 0;
        if (Height is < 0 or > 10000) Height = 0;
        if (Theme.Length == 0 || Theme.Length > 31) Theme = "crystal";
        Version = Current;
    }

    public bool Write(string? path)
    {
        if (path == null) return true;
        string pending = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            using (var output = new FileStream(pending, FileMode.CreateNew, FileAccess.Write))
            {
                JsonSerializer.Serialize(output, this);
                output.Flush(true);
            }
            File.Move(pending, path, true);
            return true;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            try { File.Delete(pending); } catch (IOException) { } catch (UnauthorizedAccessException) { }
            return false;
        }
    }
}

internal static class Program
{
    [STAThread]
    private static int Main(string[] args)
    {
        bool command = args.Length > 0 && args[0].StartsWith("--", StringComparison.Ordinal);
        try
        {
            if (args.Length == 2 && args[0] is "--pair-card" or "--check-card")
            {
                using var card = Identity.Pair(Identity.DefaultStore, args[1], checkOnly: args[0] == "--check-card");
                return 0;
            }
            if (args is ["--convert", ..]) return ConvertCommand.Run(args);
            if (args is ["--check-lan"]) return PrivateLan.List().Count > 0 ? 0 : 6;
            if (args is ["--check-resources"])
            {
                ApplicationConfiguration.Initialize();
                using var bank = new ThemeBank();
                // 14 original skins in 0.53; the 0.54 packs add more. Each must be unique.
                if (bank.Skins.Length < 14 || bank.Skins.Select(s => s.Id).Distinct().Count() != bank.Skins.Length) return 7;
                foreach (var skin in bank.Skins)
                {
                    bank.Set(skin.Id);
                    if (skin.Cover.Width != 96 || skin["bot_play"].Width != 256 || skin["top_now"].Height != 192 ||
                        skin["btn4_on"].Width != 58) return 7;
                    foreach (var key in new[] { "move", "open", "apply", "back" })
                        if (!bank.Read(skin.Id + "." + key + ".wav").AsSpan(0, 4).SequenceEqual("RIFF"u8)) return 7;
                }
                using var scratch = new DeviceLink(Path.Combine(Path.GetTempPath(), Guid.NewGuid().ToString("N") + ".unused"));
                using var test = new StudioForm(scratch, null, true);
                using var capture = new Bitmap(test.Width, test.Height);
                test.DrawToBitmap(capture, test.ClientRectangle);
                return 0;
            }
            if (command) return 2;
            ApplicationConfiguration.Initialize();
            string settings = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                                         "DSiMusic", "Desktop", "settings.json");
            using var link = new DeviceLink();
            using var form = new StudioForm(link, settings);
            if (args.Length > 0) form.Shown += (_, _) => form.Import(args);
            System.Windows.Forms.Application.Run(form);
            return 0;
        }
        catch (Exception error)
        {
            if (command) Console.Error.WriteLine(error.Message);
            else MessageBox.Show(error.Message, Brand.Name, MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return error switch { CryptographicException => 3, IOException => 4, UnauthorizedAccessException => 5, _ => 1 };
        }
    }
}
