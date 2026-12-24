using System.Diagnostics;
using System.Runtime.InteropServices;
using DsiMusic.Wifi;
using DSiMusic;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private bool usbPage, usbMuted, querying;
    private AudioLink? audio;
    private long nextDevicePoll, usbWatch = 4000;
    private readonly Arrival arrival = new();
    private List<Endpoint> inputs = [], outputs = [];
    private Endpoint? input, output;
    private UsbPresence attached;
    private bool speaker;
    private IReadOnlyList<Adapter> interfaces = [];
    private Adapter? adapter;
    private void DevicePage(bool usb)
    {
        usbPage = usb;
        songPage = syncTab = false;
        Go(Sheet.Devices);
    }

    private void RefreshInterfaces()
    {
        Try(() =>
        {
            var previous = adapter;
            interfaces = link.Adapters();
            adapter = interfaces.FirstOrDefault(a => a.Equals(previous)) ?? interfaces.FirstOrDefault();
            Invalidate();
        });
    }
    // A DSi that starts sending is played once on its own. After "Stop" it
    // stays quiet until it has gone and come back.
    internal sealed class Arrival
    {
        private string? seen;
        internal bool Check(string? id)
        {
            bool fresh = id != null && id != seen;
            seen = id;
            return fresh;
        }
    }
    private bool UsbShown => page == Sheet.Devices && usbPage && !mini;
    // Windows reports a change in several steps. Look a little longer.
    private void DevicesChanged()
    {
        usbWatch = clock.ElapsedMilliseconds + 10000;
        nextDevicePoll = Math.Min(nextDevicePoll, clock.ElapsedMilliseconds + 500);
        SyncLook();
    }

    private async void RefreshUsb()
    {
        if (testing || querying || USB || (menu?.Visible ?? false)) return;
        querying = true;
        nextDevicePoll = clock.ElapsedMilliseconds + 2200;
        try
        {
            var inventory = await Task.Run(() => (
                Inputs: Devices.Inputs(), Outputs: Devices.Outputs(),
                Speaker: Devices.HasSpeaker(), Attached: WindowsAudio.AttachedUsb(), Main: WindowsAudio.DefaultOutput()));
            if (closing || IsDisposed || USB || (menu?.Visible ?? false)) return;
            inputs = inventory.Inputs;
            outputs = inventory.Outputs;
            speaker = inventory.Speaker;
            attached = inventory.Attached;
            input = inputs.FirstOrDefault(item => item.Id == input?.Id) ?? (inputs.Count == 1 ? inputs[0] : null);
            // The Windows output until the user picks one. A picked output that
            // is gone is never replaced by the speakers.
            string? main = prefs.UsbOutput.Length > 0 ? prefs.UsbOutput : inventory.Main;
            output = outputs.FirstOrDefault(item => item.Id == main);
            if (prefs.UsbAuto && !loading && arrival.Check(input?.Id) && output != null)
            {
                StartUsb();
                Notify(T("DSi 소리를 PC에서 듣습니다  ·  ", "Playing the DSi on this PC  ·  ") + output);
            }
            if (UsbShown) Invalidate();
        }
        catch (Exception e) when (e is COMException or InvalidOperationException or IOException or UnauthorizedAccessException
                                  or ArgumentException or NotSupportedException or System.ComponentModel.Win32Exception)
        {
            inputs = []; outputs = []; input = null; output = null;
            if (UsbShown) Notify(T("오디오 장치 확인 실패  ·  ", "Audio device check failed  ·  ") + e.Message);
        }
        finally { querying = false; }
    }
    private void UpdateUsb(long now)
    {
        if (USB)
        {
            if (!string.IsNullOrEmpty(audio?.Error))
            {
                string error = audio.Error;
                StopUsb();
                DevicesChanged();
                Notify(error, 10000);
            }
            if (UsbShown) Invalidate(Rect(work));
        }
        else if (now >= nextDevicePoll && (UsbShown || (prefs.UsbAuto && now < usbWatch))) RefreshUsb();
    }
    private void StartUsb()
    {
        if (testing || USB || input == null || output == null) return;
        if (loading) throw new IOException(T("음악을 연 뒤 다시 눌러 주세요.", "Wait for the song to load."));
        PauseLocal();
        usbMuted = false;
        Listen(input, output);
        source = Source.Usb;
        Invalidate();
    }
    private void Listen(Endpoint from, Endpoint to)
    {
        audio?.Dispose();
        audio = new AudioLink(from, to, usbMuted ? 0 : prefs.UsbVolume);
        usbMeter = new LiveSpectrum(audio.Latest);
    }
    private void StopUsb()
    {
        audio?.Dispose();
        audio = null;
        usbMeter = null;
        usbMuted = false;
        if (source == Source.Usb) source = Source.Local;
        nextDevicePoll = 0;
        Invalidate();
    }
    private void UsbLevel(int value)
    {
        prefs.UsbVolume = Math.Clamp(value, 0, 100);
        usbMuted = false;
        if (audio != null) audio.Volume = prefs.UsbVolume;
        Invalidate();
    }
    private void UsbMute()
    {
        if (audio == null) return;
        usbMuted = !usbMuted;
        audio.Volume = usbMuted ? 0 : prefs.UsbVolume;
        Invalidate();
    }

    private bool SpeakerPresent => speaker || attached.HasFlag(UsbPresence.Speaker);
    private bool BootOnly => !USB && inputs.Count == 0 && !SpeakerPresent && attached.HasFlag(UsbPresence.Boot)
                             && !attached.HasFlag(UsbPresence.Source);
    private string UsbStatus()
    {
        if (audio != null) return audio.Playing ?
            T("듣는 중", "Listening") + $"  ·  {T("지연 약", "about")} {(audio.Delay + 2) / 5 * 5} ms" +
            (audio.Rebuffers > 0 ? $"  ·  {T("끊김", "gaps")} {audio.Rebuffers}" : "") :
            T("오디오 시작 중", "Starting audio");
        if (inputs.Count > 0) return T("DSi 오디오 입력 감지", "DSi audio source found");
        if (SpeakerPresent) return T("DSi 스피커 감지", "DSi speaker detected");
        if (BootOnly) return T("RP2040 부트로더 감지", "RP2040 bootloader detected");
        if (attached.HasFlag(UsbPresence.Source)) return T("USB 오디오 준비 중", "Waiting for USB audio");
        return T("DSi 오디오 대기", "No DSi audio source");
    }
    private void PickEndpoint(bool capture)
    {
        var items = capture ? inputs : outputs;
        var current = capture ? input : output;
        Pick(capture ? "usb.in" : "usb.out", items.Select(e => e.ToString()).ToArray(),
            current == null ? -1 : items.IndexOf(current), i =>
            {
                if (capture) { input = items[i]; return; }
                output = items[i];
                prefs.UsbOutput = output.Id;
                if (USB && input != null) Listen(input, output);
            });
    }
    private void PickAdapter()
    {
        var items = interfaces.ToArray();
        Pick("lan", items.Select(i => i.ToString()).ToArray(), Array.FindIndex(items, a => a == adapter), i => adapter = items[i]);
    }
    private void PairCard()
    {
        using var dialog = new FolderBrowserDialog
        {
            Description = T("플레이어를 설치한 SD 카드의 최상위 드라이브를 선택하세요.",
                          "Select the root drive of an SD card with DSi Fliptune installed."),
            UseDescriptionForTitle = true,
            ShowNewFolderButton = false,
            RootFolder = Environment.SpecialFolder.MyComputer
        };
        if (dialog.ShowDialog(this) == DialogResult.OK) link.Pair(dialog.SelectedPath);
    }
    private static void OpenSettings(string uri) =>
        Process.Start(new ProcessStartInfo(uri) { UseShellExecute = true });

    private void DrawDevices(Canvas c)
    {
        var b = Body;
        float x = b.Left + 15, y = b.Top + 14, w = b.Width - 30;
        var tabs = new List<(string Key, string Label, Action Open, bool On)> {
            ("wifi", T("Wi-Fi 연결", "Wi-Fi link"), () => DevicePage(false), !usbPage && !songPage && !syncTab),
            ("usb", T("USB 오디오", "USB audio"), () => DevicePage(true), usbPage),
            ("sync", T("맞추기", "Sync"), OpenSync, SyncPage) };
        if (SongSupported) tabs.Insert(2, ("song", T("지금 듣는 곡", "Now playing"), SongPage, songPage));
        float tab = Math.Min(133, (w - 106) / tabs.Count - 5);
        for (int i = 0; i < tabs.Count; i++)
            c.Key("device." + tabs[i].Key, tabs[i].Label, R(x + i * (tab + 5), y, tab, 34), tabs[i].Open, tabs[i].On);
        if (songPage) { DrawSong(c, x, y + 52, w, DeviceUnit); return; }
        c.Key("refresh", T("새로고침", "Refresh"), R(x + w - 100, y, 100, 34),
            () => { if (SyncPage) SyncAgain(); else if (usbPage) RefreshUsb(); else RefreshInterfaces(); },
            false, SyncPage ? syncWork == null : usbPage ? !USB : !remote.Listening);
        if (SyncPage) { DrawSync(c, x, y + 52, w, DeviceUnit); return; }
        float h = Math.Clamp((b.Height - 80) / 373, .79f, 1.38f);
        RectangleF Region(float offset, float high) => R(x, y + (52 + offset * h), w, high * h);
        string state = usbPage ? UsbStatus() : remote.Connected ? T("DSi 연결됨", "DSi connected") :
            remote.Listening ? T("DSi 연결 대기 중", "Waiting for DSi") :
            remote.Paired ? T("PC 등록 완료", "PC registered") : T("SD 카드 등록 필요", "SD pairing required");
        string address = usbPage ? BootOnly ? "RPI-RP2" : "48 kHz · 16 bit" : adapter?.Address.ToString() ?? "—";
        string detail = usbPage ? BootOnly ? T("현재 USB 오디오를 사용할 수 없습니다.", "USB audio is unavailable in this mode.") :
            SpeakerPresent && inputs.Count == 0 ? T("PC에서 본체로 소리를 보냅니다.", "Windows audio plays on the handheld.") :
            USB ? output?.ToString() ?? T("오디오 출력 중", "Playing on PC") :
            inputs.Count > 0 ? T("PC에서 들을 출력 장치를 선택하세요.", "Select a playback device on this PC.") :
            T("본체에서 먼저 USB 모드를 선택하세요.", "Choose a USB mode on the handheld.") :
            remote.Connected ? T("등록한 본체와 통신 중입니다.", "Connected to your paired console.") : remote.Listening ? T("본체에서 PC에 연결하세요.", "Choose this PC on your DSi.") :
            remote.Paired ? T("대기를 시작한 뒤 본체에서 접속하세요.", "Start the listener, then connect on your DSi.") :
            T("처음 한 번 카드 등록이 필요합니다.", "Pair your SD card once to get started.");
        DrawConnectionStrip(c, Region(0, 58), state, detail, address);
        if (usbPage) DrawUsb(c, x, y + 52, w, h);
        else DrawWifi(c, x, y + 52, w, h);
    }

    private void DrawConnectionStrip(Canvas c, RectangleF r, string state, string detail, string address, string? caption = null, bool on = false)
    {
        // An illustrated connection path, with an inset address field like a
        // mid-2000s control panel. The RPI boot volume is never an audio endpoint.
        var s = skin;
        bool boot = usbPage && BootOnly;
        bool connected = caption != null ? on : usbPage ? USB || inputs.Count>0 || SpeakerPresent : remote.Connected;
        Color signal = connected ? Skin.Hex(s.Dark ? "73e9a4" : "197648") :
            boot ? Skin.Hex(s.Dark ? "ffb26a" : "a44709") : s.Accent;
        c.Grad(r, Mix(s.Panel,s.Background,.6), Mix(s.Panel,s.Background,.13));
        c.Line(r.X, r.Top, r.Right, r.Top, s.Edge);
        c.Line(r.X, r.Bottom, r.Right, r.Bottom, s.Edge);
        float y = r.Y + r.Height/2, x = r.X + 9;
        c.Icon(6,x,y-13,26);
        c.Icon(usbPage || caption!=null && !(songPage && songLink is { OnAir: true } or { State: SongLinkState.Old or SongLinkState.Full })?8:7,x+44,y-12,24);
        for(int i=0;i<3;i++) c.Fill(R(x+29+5*i,y-1,3,3),boot ? signal : Mix(s.Panel,signal,.44+.24*i));
        float field = Math.Clamp(r.Width*.26f, 135, 176);
        c.Text(state, R(x+74, y-22, r.Width-field-98, 24), boot?signal:s.Ink, 15, true);
        c.Text(detail, R(x+74, y+1, r.Width-field-98, 21), s.Subtle, 12);
        var stripe = R(r.Right-field-8,y-17,field,34);
        c.Line(stripe.Left,y-16,stripe.Left,y+16,s.Edge);
        c.Right(caption ?? (boot ? "BOOTSEL" : usbPage ? "USB AUDIO" : T("PC 주소","PC ADDRESS")),
                R(stripe.X+5,y-19,field-10,16),s.Subtle,10.5f,true,prefs.English?"Tahoma":"Malgun Gothic");
        c.Right(address,R(stripe.X+5,y-4,field-10,22),s.Ink,14,true,"Consolas");
    }

    private void ConnectionStep(Canvas c, int number, RectangleF r, string message)
    {
        float y = r.Top + (r.Height-17)/2;
        c.Fill(R(r.X,y,18,17),Mix(skin.Panel,skin.Accent,.14));
        c.Frame(R(r.X,y,18,17),Mix(skin.Edge,skin.Accent,.45));
        c.Mid(number.ToString(),R(r.X,y,18,17),skin.Ink,11.5f,true,"Tahoma");
        c.Text(message,R(r.X+26,r.Y,r.Width-26,r.Height),skin.Ink,12.6f);
    }

    private void DrawWifi(Canvas c, float x, float y, float w, float h)
    {
        var s = skin;
        RectangleF At(float z, float high = 30) => R(x, y + z * h, w, high * h);
        c.Text(T("PC 네트워크", "PC network"), At(64, 25), s.Ink, 13, true);
        c.Combo("lan", adapter?.ToString() ?? (remote.Listening ? T("사용 중인 네트워크", "Current network") :
            T("사설 IPv4 주소 없음", "No private IPv4 address")), At(91, 33),
            PickAdapter, interfaces.Count > 0 && !remote.Listening);
        c.Key("pair", T("SD 등록 · 확인", "Pair / check SD"), R(x, y + 135 * h, 146, 35 * h), PairCard, false, !remote.Listening);
        c.Key("listen", remote.Listening ? T("대기 중지", "Stop listener") : T("대기 시작", "Start listener"),
            R(x + 154, y + 135 * h, 146, 35 * h),
            () => { if (remote.Listening) link.Stop(); else if (adapter != null) link.Start(adapter); },
            true, remote.Listening || (remote.Paired && adapter != null));
        string info = remote.Connected ? T("DSi 주소  ", "DSi address  ") + remote.Peer + "   ·   TLS 1.2" :
            adapter == null ? T("PC와 DSi를 같은 공유기나 핫스팟에 연결한 뒤 새로고침하세요.",
                            "Join the same LAN or hotspot, then refresh.") :
            remote.Paired ? T("본체에서 PC를 찾지 못하면 Y를 눌러 위 주소를 입력하세요.",
                            "Press Y during discovery to enter the PC address above.") :
            T("카드 리더에 SD를 꽂고 처음 한 번 등록하세요.", "Insert the SD into a reader and pair it once.");
        c.Text(info, At(173, 28), s.Accent, 12.5f, true);
        c.Line(x, y + 208 * h, x + w, y + 208 * h, s.Edge);
        if (remote.Connected)
        {
            c.Text(T("연결된 본체", "On your DSi"), At(214), s.Ink, 15, true);
            float step = (w+8)/3;
            void TaskKey(int i, string label, Sheet dest)
            {
                var rect = R(x+i*step,y+251*h,step-8,38*h);
                c.Key("linked."+i,label,rect,()=>Go(dest));
            }
            TaskKey(0, T("파일 보내기", "Send files"), Sheet.Send);
            TaskKey(1, T("본체 둘러보기", "Browse DSi"), Sheet.Receive);
            TaskKey(2, T("테마 맞추기", "Match skins"), Sheet.Themes);
            c.Text(T("전송이 끝나면 본체에서 B를 눌러 연결을 종료하세요.",
                    "After transfers finish, press B on your DSi to disconnect."), At(297), s.Subtle, 12.5f);
        }
        else
        {
            c.Text(T("본체 연결 순서", "Connect the console"), At(214), s.Ink, 15, true);
            ConnectionStep(c, 1, At(245, 26), T("본체 인터넷 고급 설정 4~6에서 2.4GHz WPA2 공유기 등록",
                     "Set up 2.4 GHz WPA2 in advanced connection 4–6."));
            ConnectionStep(c, 2, At(271, 26), T("PC에서 카드를 등록한 뒤 같은 네트워크에서 대기 시작",
                     "Pair the card and start listening on the same network."));
            ConnectionStep(c, 3, At(297, 26), T("본체에서 X → Y → A로 연결하고 B로 종료",
                     "Press X → Y → A on the DSi. Disconnect with B."));
        }
        c.Key("settings.wifi", T("Windows Wi-Fi 설정", "Windows Wi-Fi"), R(x, y + 341 * h, 160, 32 * h),
            () => OpenSettings("ms-settings:network-wifi"));
        c.Key("settings.hotspot", T("모바일 핫스팟 설정", "Mobile hotspot"), R(x + 168, y + 341 * h, 160, 32 * h),
            () => OpenSettings("ms-settings:network-mobilehotspot"));
    }

    internal const float PeakGap = 1.25f, PeakPitch = 5.5f;
    internal static int PeakBlocks(float width) => Math.Max(8, (int)Math.Round((width + PeakGap) / PeakPitch));
    private void PeakBar(Canvas c, RectangleF r, int peak)
    {
        // A longer bar gets more blocks. Their size and gaps stay the same.
        int blocks = PeakBlocks(r.Width);
        int lit = (int)Math.Ceiling(Math.Sqrt(Math.Clamp(peak / 32768d, 0, 1)) * blocks);
        float step = (r.Width + PeakGap) / blocks;
        for (int i = 0; i < blocks; i++)
            c.Fill(R(r.X + step * i, r.Y, step - PeakGap, r.Height), i >= lit ? Mix(skin.Panel, skin.Ink, .17) :
                   i >= blocks * 27 / 32 ? Skin.Hex("ea642b") : skin.Accent);
    }
    private void DrawUsb(Canvas c, float x, float y, float w, float h)
    {
        var s = skin;
        float margin = 100;
        void Label(string title, float z) => c.Text(title, R(x, y + z * h, margin - 3, 33 * h), s.Ink, 13, true);
        Label(T("DSi 입력", "DSi input"), 71);
        Label(T("PC 출력", "PC output"), 112);
        c.Combo("usb.in", input?.ToString() ?? T("오디오 입력 대기", "Waiting for DSi"),
            R(x + margin, y + 71 * h, w - margin, 33 * h), () => PickEndpoint(true), inputs.Count > 0 && !USB);
        c.Combo("usb.out", output?.ToString() ?? T("이어폰 또는 스피커 선택", "Choose headphones or speakers"),
            R(x + margin, y + 112 * h, w - margin, 33 * h), () => PickEndpoint(false), outputs.Count > 0);
        Label(T("음량", "Level") + $"  {prefs.UsbVolume}%", 151);
        var adjust = R(x + margin, y + 153 * h, w - margin - 98, 30 * h);
        c.Slider("usb.level", T("PC 모니터 음량", "Monitor volume"), adjust, prefs.UsbVolume*.01,
                 v => UsbLevel((int)Math.Round(v*100)));
        c.Key("usb.mute", usbMuted ? T("해제", "Unmute") : T("음소거", "Mute"), R(x + w - 85, y + 151 * h, 85, 31 * h), UsbMute, usbMuted, USB);
        var meter = R(x, y + 193 * h, w - 169, 50 * h);
        c.Grad(meter, Mix(s.Background,s.Panel,.38), s.Panel);
        c.Frame(meter, s.Edge);
        for (int i = 0; i < 2; i++)
        {
            c.Mid(i == 0 ? "L" : "R", R(x + 3, meter.Y + (5 + 20 * i) * h, 23, h * 20), s.Subtle, 12, true, "Tahoma");
            PeakBar(c, R(x + 29, meter.Y + (10 + 20 * i) * h, meter.Width - 36, h * 10),
                i == 0 ? audio?.Left ?? 0 : audio?.Right ?? 0);
        }
        c.Key("usb.start", USB ? T("듣기 중지", "Stop monitor") : T("PC로 듣기", "Monitor on PC"),
            R(x + w - 159, meter.Y, 159, meter.Height), () => { if (USB) StopUsb(); else StartUsb(); },
            true, USB || (input != null && output != null));
        string first, second, third;
        if (BootOnly)
        {
            first = T("RPI-RP2에는 파일을 복사하지 마세요.", "Do not copy files to RPI-RP2.");
            second = T("DSpico라면 안전하게 제거한 뒤 USB 케이블을 분리하세요.",
                       "If this is DSpico, safely eject it and disconnect the USB cable.");
            third = T("DSi 파일 목록에서 X → Y → Y로 USB 오디오를 여세요.",
                      "On DSi, open the file list and press X → Y → Y for USB audio.");
        }
        else if (!USB && inputs.Count == 0 && SpeakerPresent)
        {
            first = T("Windows 출력에서 DSi Music Speaker 선택", "Choose DSi Music Speaker for Windows output");
            second = T("PC 소리를 본체에서 듣는 모드입니다. 음량을 낮춰 시작하세요.",
                       "PC audio plays on the DSi. Start at a low volume.");
            third = T("DSi에서 ↑↓ 음량  ·  A 음소거  ·  B 연결 해제", "On DSi use ↑↓ for volume, A to mute and B to disconnect.");
        }
        else
        {
            first = T("DSi 파일 목록에서 X → Y → Y, 방향을 고른 뒤 A를 누르세요.",
                      "DSi file list   X → Y → Y, select a direction and press A.");
            second = T("본체의 안내가 나타난 뒤 데이터 케이블로 PC와 연결하세요.",
                       "Wait for the prompt before connecting the USB data cable.");
            third = T("인식이 안 되면 본체 안내에 따라 케이블을 다시 연결하세요.",
                      "If not detected, reconnect the cable when prompted.");
        }
        ConnectionStep(c, 1, R(x,y+253*h,w,26*h), first);
        ConnectionStep(c, 2, R(x,y+282*h,w,25*h), second);
        ConnectionStep(c, 3, R(x,y+307*h,w,25*h), third);
        c.Key("sound.panel", T("Windows 소리 설정", "Windows sound"), R(x, y + 341 * h, 140, 32 * h),
            () => OpenSettings("ms-settings:sound"));
        c.Key("usb.auto", T("연결되면 바로 듣기", "Play on connect"), R(x + 146, y + 341 * h, 140, 32 * h),
            () => { prefs.UsbAuto = !prefs.UsbAuto; DevicesChanged(); }, prefs.UsbAuto);
        c.Right(T("USB-C 이어폰은 PC에 연결하세요.", "USB-C headphones go in the PC."),
            R(x + 292, y + 341 * h, w - 292, 32 * h), s.Accent, 12, true);
    }
}
