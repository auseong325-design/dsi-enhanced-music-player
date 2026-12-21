using System.Buffers.Binary;
using System.Drawing.Imaging;
using System.IO.Compression;
using System.Media;
using System.Runtime.InteropServices;
using System.Text;

namespace DsiMusic.Desktop;

internal sealed class ThemeBank : IDisposable
{
    private readonly ZipArchive zip;
    private readonly SoundPlayer chime = new();
    internal readonly Skin[] Skins;
    internal readonly Icon Icon;
    public Skin Current { get; private set; }
    private long lastCue;

    public ThemeBank()
    {
        var source = typeof(ThemeBank).Assembly;
        using var icon = source.GetManifestResourceStream("DSiMusic.Icon")!;
        Icon = new Icon(icon);
        zip = new ZipArchive(source.GetManifestResourceStream("DSiMusic.Packs")!, ZipArchiveMode.Read);
        Skins = Encoding.ASCII.GetString(Read("index")).Split('\n')
            .Select(id => new Skin(this, id)).ToArray();
        Current = Skins[0];
    }

    internal byte[] Read(string entry)
    {
        var resource = zip.GetEntry(entry) ?? throw new InvalidDataException("Missing theme resource " + entry);
        byte[] bytes = new byte[checked((int)resource.Length)];
        using var encoded = resource.Open();
        encoded.ReadExactly(bytes);
        return bytes;
    }

    public void Set(string id)
    {
        Skin skin = Skins.FirstOrDefault(s => s.Id == id) ?? Skins[0];
        if (Current != skin) Current.Unload();
        Current = skin;
    }

    public void Cue(string action)
    {
        long now = Environment.TickCount64;
        if (action == "move" && now - lastCue < 75) return;
        try
        {
            chime.Stop();
            chime.Stream?.Dispose();
            chime.Stream = new MemoryStream(Read($"{Current.Id}.{action}.wav"), false);
            chime.Load();
            chime.Play();
            lastCue = now;
        }
        catch (Exception e) when (e is InvalidOperationException or TimeoutException or IOException) { }
    }

    public void Dispose()
    {
        chime.Stop();
        chime.Stream?.Dispose();
        chime.Dispose();
        foreach (var skin in Skins) skin.Dispose();
        zip.Dispose();
        Icon.Dispose();
    }
}

// Read the original DS sprite table. No screenshots, host palette substitutions or
// fonts baked into the controls. Only the active pack needs full-sized chrome.
internal sealed class Skin : IDisposable
{
    public readonly string Id, Name;
    public readonly Bitmap Cover;
    public readonly Color Background, Panel, Ink, Accent, Subtle, Button, Pressed, Tab, ActiveTab, Select,
                          Line, Bar, Meter, Peak, MeterBase, Glow, Edge;
    public readonly bool Dark;
    private readonly ThemeBank bank;
    private readonly Dictionary<string, Bitmap> art = new();
    private byte[]? data;

    public Skin(ThemeBank bank, string id)
    {
        this.bank = bank;
        Id = id;
        var ini = Encoding.UTF8.GetString(bank.Read(id + ".ini")).Split('\n')
            .Where(line => line.Contains('=')).Select(row => row.Trim().Split('=', 2))
            .ToDictionary(pair => pair[0], pair => pair[1]);
        Name = ini["name"];
        Color Get(string key, string fallback = "") => Hex(ini.GetValueOrDefault(key, fallback));
        Background = Get("bg"); Panel = Get("panel"); Ink = Get("text"); Accent = Get("hilite");
        Dark = Background.GetBrightness() < .45f;
        Subtle = Blend(Get("sub"), Ink, .25);
        Line = Get("line"); Bar = Get("bar_text"); Button = Get("btn_text"); Pressed = Get("btn_on_text");
        Tab = Get("tab_text"); ActiveTab = Get("tab_on_text"); Select = Get("sel_text");
        MeterBase = Get("scope_bg", "0a121e"); Meter = Get("scope_bar", "45c9ff"); Peak = Get("scope_peak", "ffb54d");
        Glow = Get("scroll");
        Edge = Blend(Line, Dark ? Color.White : Ink, .26);
        data = bank.Read(id + ".sleeve");
        Cover = Read("art_note");
        data = null;
    }

    public static Color Blend(Color a, Color b, double t)
    {
        t = Math.Clamp(t, 0, 1);
        return Color.FromArgb((int)Math.Round(a.R + (b.R - a.R) * t),
                              (int)Math.Round(a.G + (b.G - a.G) * t),
                              (int)Math.Round(a.B + (b.B - a.B) * t));
    }
    public static Color Hex(string rgb) => Color.FromArgb(Convert.ToInt32(rgb, 16) | unchecked((int)0xff000000));
    public Bitmap this[string key] => key == "art_note" ? Cover :
        art.TryGetValue(key, out var cached) ? cached : art[key] = Read(key);

    private Bitmap Read(string key)
    {
        byte[] raw = data ??= bank.Read(Id + ".pak");
        int U16(int at) => BinaryPrimitives.ReadUInt16LittleEndian(raw.AsSpan(at, 2));
        int I32(int at) => BinaryPrimitives.ReadInt32LittleEndian(raw.AsSpan(at, 4));
        if (!raw.AsSpan(0, 4).SequenceEqual("DPAK"u8)) throw new InvalidDataException();
        for (int i = 0; i < I32(4); i++)
        {
            int entry = 8 + 40 * i;
            if (Encoding.ASCII.GetString(raw, entry, 24).TrimEnd('\0') != key) continue;
            int w = U16(entry + 28), h = U16(entry + 30), pos = I32(entry + 36);
            if (w > 256 || h > 192) throw new InvalidDataException("Sprite dimensions");
            bool alpha = raw[entry + 32] != 0;
            int[] decoded = new int[w * h];
            static int Byte(int v) => (v & 31) * 255 / 31;
            for (int p = 0; p < decoded.Length; p++)
            {
                int pixel = U16(pos + p * 2);
                int a = alpha ? raw[pos + decoded.Length * 2 + p] : 255;
                decoded[p] = (a << 24) | (Byte(pixel) << 16) | (Byte(pixel >> 5) << 8) | Byte(pixel >> 10);
            }
            var image = new Bitmap(w, h, PixelFormat.Format32bppArgb);
            var target = image.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
            try { Marshal.Copy(decoded, 0, target.Scan0, decoded.Length); }
            finally { image.UnlockBits(target); }
            return image;
        }
        throw new InvalidDataException($"Missing {key} in {Id}");
    }
    public void Unload()
    {
        foreach (var image in art.Values) image.Dispose();
        art.Clear();
        data = null;
    }
    public void Dispose() { Unload(); Cover.Dispose(); }
}
