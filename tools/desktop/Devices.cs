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
    private long nextDevicePoll;
    private List<Endpoint> inputs = [], outputs = [];
    private Endpoint? input, output;
    private UsbPresence attached;
    private bool speaker;
    private IReadOnlyList<Adapter> interfaces = [];
    private Adapter? adapter;
    private void DevicePage(bool usb)
    {
        usbPage = usb;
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
    private async void RefreshUsb()
    {
        if (testing || querying || USB || (menu?.Visible ?? false) || !usbPage) return;
        querying = true;
        nextDevicePoll = clock.ElapsedMilliseconds + 2200;
        try
        {
            var inventory = await Task.Run(() => (
                Inputs: Devices.Inputs(), Outputs: Devices.Outputs(),
                Speaker: Devices.HasSpeaker(), Attached: WindowsAudio.AttachedUsb()));
            if (closing || IsDisposed || USB || (menu?.Visible ?? false)) return;
            inputs = inventory.Inputs;
            outputs = inventory.Outputs;
            speaker = inventory.Speaker;
            attached = inventory.Attached;
            input = inputs.FirstOrDefault(item => item.Id == input?.Id) ?? (inputs.Count == 1 ? inputs[0] : null);
            // Intentionally never switch to the user's speakers on removal.
            output = outputs.FirstOrDefault(item => item.Id == output?.Id);
            Invalidate();
        }
        catch (Exception e) when (e is COMException or InvalidOperationException or IOException or UnauthorizedAccessException
                                  or ArgumentException or NotSupportedException or System.ComponentModel.Win32Exception)
        {
            inputs = []; outputs = []; input = null; output = null;
            Notify(T("오디오 장치 확인 실패  ·  ", "Audio device check failed  ·  ") + e.Message);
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
                Notify(error, 10000);
            }
            if (page == Sheet.Devices && usbPage && !mini) Invalidate(Rect(work));
        }
        else if (page == Sheet.Devices && !mini && usbPage && now >= nextDevicePoll) RefreshUsb();
    }
    private void StartUsb()
    {
        if (testing || USB || input == null || output == null) return;
        if (loading) throw new IOException(T("음악을 연 뒤 다시 눌러 주세요.", "Wait for the song to load."));
        PauseLocal();
        usbMuted = false;
        audio = new AudioLink(input, output, prefs.UsbVolume);
        source = Source.Usb;
        Invalidate();
    }
    private void StopUsb()
    {
        audio?.Dispose();
        audio = null;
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
            T("모니터링 중", "Monitoring") + $"    ·    {T("다시 채움", "Rebuffers")}  {audio.Rebuffers}" :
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
            current == null ? -1 : items.IndexOf(current), i => { if (capture) input = items[i]; else output = items[i]; });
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
                          "Select the root drive of an SD card with DSi Music installed."),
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
        c.Key("device.wifi", T("Wi-Fi 연결", "Wi-Fi link"), R(x, y, 132, 34),
            () => DevicePage(false), !usbPage);
        c.Key("device.usb", T("USB 오디오", "USB audio"), R(x + 137, y, 133, 34),
            () => DevicePage(true), usbPage);
        c.Key("refresh", T("새로고침", "Refresh"), R(x + w - 100, y, 100, 34),
            () => { if (usbPage) RefreshUsb(); else RefreshInterfaces(); }, false, usbPage ? !USB : !remote.Listening);
        float h = Math.Clamp((b.Height - 80) / 373, .9f, 1.32f);
        RectangleF Region(float offset, float high) => R(x, y + (52 + offset * h), w, high * h);
        var lcd = Region(0, 58);
        c.Fill(lcd, skin.MeterBase);
        c.Frame(lcd, skin.Edge, 2);
        c.Frame(In(lcd, 2), A(Color.Black, 130));
        string state = usbPage ? UsbStatus() : remote.Connected ? T("DSi 연결됨", "DSi connected") :
            remote.Listening ? T("DSi 연결 대기 중", "Waiting for DSi") :
            remote.Paired ? T("PC 등록 완료", "PC registered") : T("SD 카드 등록 필요", "SD pairing required");
        c.Lamp(x + 14, lcd.Y + lcd.Height / 2 - 6, (usbPage ? USB : remote.Connected) ? Skin.Hex("79f351") :
               (usbPage ? inputs.Count > 0 : remote.Listening) ? skin.Peak : Mix(skin.MeterBase, skin.Meter, .5), 11);
        c.Text(state, R(x + 33, lcd.Top, w * .59f - 12, lcd.Height), skin.Meter, 16, true);
        string address = usbPage ? BootOnly ? "RPI-RP2" : "48 kHz  /  16 bit" : adapter?.Address.ToString() ?? "—";
        c.Right(address, R(x + w * .62f, lcd.Top, w * .38f - 14, lcd.Height), skin.Peak, 16, true, "Consolas");
        if (usbPage) DrawUsb(c, x, y + 52, w, h);
        else DrawWifi(c, x, y + 52, w, h);
    }

    private void DrawWifi(Canvas c, float x, float y, float w, float h)
    {
        var s = skin;
        RectangleF At(float z, float high = 30) => R(x, y + z * h, w, high * h);
        c.Text(T("PC 네트워크", "PC network"), At(64, 25), s.Ink, 13, true);
        c.Key("lan", (adapter?.ToString() ?? T("사설 IPv4 주소 없음", "No private IPv4 address")) + "    ▾", At(91, 33),
            PickAdapter, false, interfaces.Count > 0 && !remote.Listening, adapter?.ToString());
        c.Key("pair", T("SD 등록 · 확인", "Pair / check SD"), R(x, y + 135 * h, w * .42f, 35 * h), PairCard, false, !remote.Listening);
        c.Key("listen", remote.Listening ? T("대기 중지", "Stop listener") : T("대기 시작", "Start listener"),
            R(x + w * .42f + 8, y + 135 * h, w * .58f - 8, 35 * h),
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
        c.Text(T("본체 연결 순서", "Connect the console"), At(214), s.Ink, 15, true);
        c.Text(T("1    본체 인터넷 고급 설정 4~6에서 WPS 버튼 방식으로 등록",
                 "1    Register with WPS in System Settings, Advanced 4–6."), At(245, 26), s.Ink, 13);
        c.Text(T("2    같은 공유기에서 연결 대기 시작   ·   2.4 GHz WPA2-AES",
                 "2    Start the listener on the same 2.4 GHz WPA2-AES LAN."), At(271, 26), s.Ink, 13);
        c.Text(T("3    DSi Music에서 X → Y → A   ·   B로 연결 종료",
                 "3    In DSi Music press X → Y → A. Use B to disconnect."), At(297, 26), s.Ink, 13);
        c.Key("settings.wifi", T("Windows Wi-Fi 설정", "Windows Wi-Fi"), R(x, y + 341 * h, w * .5f - 4, 32 * h),
            () => OpenSettings("ms-settings:network-wifi"));
        c.Key("settings.hotspot", T("모바일 핫스팟 설정", "Mobile hotspot"), R(x + w * .5f + 4, y + 341 * h, w * .5f - 4, 32 * h),
            () => OpenSettings("ms-settings:network-mobilehotspot"));
    }

    private void PeakBar(Canvas c, RectangleF r, int peak)
    {
        int lit = (int)Math.Ceiling(Math.Sqrt(Math.Clamp(peak / 32768d, 0, 1)) * 32);
        float step = r.Width / 32;
        for (int i = 0; i < 32; i++)
            c.Fill(R(r.X + step * i, r.Y, step * .78f, r.Height), i >= lit ? Mix(skin.MeterBase, skin.Meter, .22) : i > 26 ? skin.Peak : skin.Meter);
    }
    private void DrawUsb(Canvas c, float x, float y, float w, float h)
    {
        var s = skin;
        float margin = 100;
        void Label(string title, float z) => c.Text(title, R(x, y + z * h, margin - 3, 33 * h), s.Ink, 13, true);
        Label(T("DSi 입력", "DSi input"), 71);
        Label(T("PC 출력", "PC output"), 112);
        c.Key("usb.in", (input?.ToString() ?? T("오디오 입력 대기", "Waiting for DSi")) + "    ▾",
            R(x + margin, y + 71 * h, w - margin, 33 * h), () => PickEndpoint(true), false, inputs.Count > 0 && !USB);
        c.Key("usb.out", (output?.ToString() ?? T("이어폰 또는 스피커 선택", "Choose headphones or speakers")) + "    ▾",
            R(x + margin, y + 112 * h, w - margin, 33 * h), () => PickEndpoint(false), false, outputs.Count > 0 && !USB);
        Label(T("음량", "Level") + $"  {prefs.UsbVolume}%", 151);
        var adjust = R(x + margin, y + 153 * h, w - margin - 98, 30 * h);
        var line = R(adjust.X, adjust.Y + adjust.Height / 2 - 4, adjust.Width, 8);
        c.Progress(line, prefs.UsbVolume * .01);
        c.Sprite("seek_knob", R(line.X + line.Width * prefs.UsbVolume / 100f - 9, line.Y - 8, 18, 24));
        c.Hit("usb.level", T("PC 모니터 음량", "Monitor volume"), adjust, () => { }, v => UsbLevel((int)Math.Round(v * 100)));
        c.Key("usb.mute", usbMuted ? T("해제", "Unmute") : T("음소거", "Mute"), R(x + w - 85, y + 151 * h, 85, 31 * h), UsbMute, usbMuted, USB);
        var meter = R(x, y + 193 * h, w - 169, 50 * h);
        c.Fill(meter, s.MeterBase);
        for (int i = 0; i < 2; i++)
        {
            c.Mid(i == 0 ? "L" : "R", R(x + 3, meter.Y + (5 + 20 * i) * h, 23, h * 20), s.Meter, 12, true, "Tahoma");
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
            third = T("DSi에서 먼저 USB 모드를 선택하고 연결 안내를 기다리세요.",
                      "Choose a USB mode on DSi first. Wait for the connection prompt.");
        }
        else if (!USB && inputs.Count == 0 && SpeakerPresent)
        {
            first = T("Windows 출력에서 DSi Music Speaker 선택", "Choose DSi Music Speaker for Windows output");
            second = T("PC 소리를 본체에서 듣는 모드입니다. 음량을 낮춰 시작하세요.",
                       "PC audio plays on the DSi. Start at a low volume.");
            third = T("DSi에서 ↑↓ 음량  ·  A 음소거  ·  B 길게 눌러 종료", "On DSi use ↑↓ for volume, A to mute and hold B to exit.");
        }
        else
        {
            first = T("실행 직후 SELECT로 USB 선택 시간 연장", "Hold SELECT at DSi startup for more time");
            second = T("A + X    본체 SD에서 PC로      A + R    카트리지 한 곡을 PC로",
                       "A + X    Internal SD to PC      A + R    One track from DSpico");
            third = T("A + Y    PC 소리를 본체로   ·   Windows에서 DSi Music Speaker 선택",
                      "A + Y    Play PC audio on DSi. Choose DSi Music Speaker in Windows.");
        }
        c.Text(first, R(x, y + 253 * h, w, 26 * h), s.Ink, 14, true);
        c.Text(second, R(x, y + 282 * h, w, 25 * h), s.Subtle, 12.6f);
        c.Text(third, R(x, y + 307 * h, w, 25 * h), s.Subtle, 12.6f);
        c.Key("sound.panel", T("Windows 소리 설정", "Windows sound"), R(x, y + 341 * h, 175, 32 * h),
            () => OpenSettings("ms-settings:sound"));
        c.Right(T("USB-C 이어폰은 PC에 연결하세요.", "Connect USB-C headphones to your PC."),
            R(x + 183, y + 341 * h, w - 183, 32 * h), s.Accent, 12.6f, true);
    }
}
