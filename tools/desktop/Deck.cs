using DsiMusic.Wifi;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private RectangleF Decoration => R(deck.X + deck.Width * 117 / 256, deck.Y + deck.Width * 99 / 256,
                                      deck.Width * 128 / 256, deck.Width * 18 / 256);
    private void DrawDeck(Canvas c)
    {
        var s = skin;
        float k = deck.Width / 256;
        RectangleF Top(float x, float y, float w, float h) => R(deck.X + k * x, deck.Y + k * y, w * k, h * k);
        RectangleF Low(float x, float y, float w, float h) => R(deck.X + k * x, deck.Y + 6 + k * (192 + y), w * k, h * k);
        bool wifi = source == Source.Wifi, usb = source == Source.Usb;
        bool running = wifi ? remote.PlayState == 1 : usb ? audio?.Playing == true && !usbMuted : playing;
        bool has = wifi ? remote.Track.Length != 0 : usb ? USB : currentSong != null;
        double time = wifi ? remote.PositionMs / 1000d : usb ? 0 : player?.Position.TotalSeconds ?? 0;
        double total = wifi ? remote.DurationMs / 1000d : usb ? 0 : length.TotalSeconds;
        double progress = DisplayProgress;
        if (total > 0) time = total * progress;
        string target = wifi ? "DSi   /   Wi-Fi" : usb ? "DSpico   /   USB" : "PC   /   LOCAL";
        string song = wifi ? remote.Track : usb ? T("USB 오디오", "USB Audio") : localTitle;
        string by = wifi ? remote.Artist : usb ? "DSpico" : localArtist;
        string album = wifi ? T("DSi 원격 재생", "Playing on DSi") : usb ? "48 kHz   /   16 bit" : localAlbum;
        // Use the same live value as the thumb, including while a Wi-Fi
        // acknowledgement is on the way.
        bool quiet = wifi ? RemoteDecibels(DisplayVolume) <= LinkView.Mute : DisplayMuted;
        string level = quiet ? T("음소거", "Mute") : wifi ? $"{RemoteDecibels(DisplayVolume)} dB" :
            $"{Math.Round(DisplayVolume * 100)}%";
        int loop = wifi ? remote.Repeat : repeat;
        bool random = wifi ? remote.Shuffle : shuffle;
        string title = has ? song : s.Name;
        string caption = has ? by : wifi ? T("본체에서 곡 선택", "Choose a DSi song") : "DSi Music";
        string sub = has ? album : T("재생 대기", "Ready");
        string format = wifi ? "DSi   /   WPA2   /   TLS 1.2" : usb ? "PCM     48 kHz     16 bit     Stereo" :
            has ? Path.GetExtension(currentSong)!.TrimStart('.').ToUpperInvariant() + "     /     " + T("내 PC에서 재생", "PC playback") :
            T("MP3   +   FLAC     /     내 PC", "MP3   +   FLAC     /     My PC");
        string instruction = has ? wifi ? remote.Peer : usb ? UsbStatus() : Path.GetFileName(currentSong)! :
            wifi ? T("받기에서 곡을 선택하세요.", "Select a track under Receive.") :
            T("음악을 끌어 놓거나 ▶를 누르세요.", "Drop music or press play.");

        if (Classic)
        {
            SilverDeck(c, title, caption, sub, level, quiet, running, time, total);
            return;
        }
        if (LibraryLayout)
        {
            DrawLibraryPlayer(c, title, caption, sub, level, quiet, running, has, time, total, loop, random);
            return;
        }
        c.Fill(In(deck, -5), Mix(s.Edge, Color.Black, .40));
        c.Frame(In(deck, -5), s.Edge);
        c.Frame(In(deck, -4), A(Color.White, s.Dark ? 60 : 110));
        foreach (var face in new[] { Top(0, 0, 256, 192), Low(0, 0, 256, 192) })
            c.Frame(In(face, -1), A(Color.Black, 205));
        if (Browsing) DrawPodBrowser(c);
        else
        {
            c.Sprite("top_now", Top(0, 0, 256, 192));
            if(Luna.For(s) is {} wallpaper)
            {
                wallpaper.Bliss(c,Top(0,16,256,176));
                Bezel(c,Top(111,22,140,99),5,Color.White,Skin.Hex("edf2fb"));
                Bezel(c,Top(4,125,248,63),5,Color.White,Skin.Hex("ece9d8"));
                c.Fill(Top(8,128,240,6),Skin.Hex("c3cbd5"));
            }
            // Reuse the blank portion of the title strip over the DSi battery outline.
            c.Sprite("top_now", Top(206, 0, 50, 16), R(155, 0, 50, 16));
            c.Text(target, Top(5, 0, 118, 16), s.Bar, 10.6f * k, true, StringAlignment.Near, "Tahoma");
            int index = currentSong == null ? 0 : music.IndexOf(currentSong) + 1;
            string current = wifi ? remote.Busy ? T("전송 중", "Transfer") : "LINK" : usb ? "USB" : $"{index:00} / {music.Count:00}";
            c.Right((running ? "▶  " : "") + current, Top(124, 0, 126, 16), s.Bar, 10.8f * k, true, "Tahoma");
            if(s.Id=="classicamp" && !usb)
                AmpDisplay(c,Top(8,24,96,96),time,running,has && !wifi ? albumArt : null);
            else if (source == Source.Local && has && albumArt != null && (mini || page != Sheet.Themes))
            {
                Medium(c,Top(8,24,96,96),albumArt);
            }
            else if(Luna.For(s) is {} photo) photo.Bliss(c,Top(8,24,96,96));
            else c.Sprite("art_note", Top(8, 24, 96, 96));
            if(s.Id!="classicamp") c.Sprite("art_gloss", Top(8, 24, 96, 96));
            c.Hit("go.art", T("테마 보관함", "Skins"), Top(8, 24, 96, 96), () => Go(Sheet.Themes));
            if(ShowWords) Words(c,Top(114,23,134,74),time);
            else
            {
                DrawTitle(c, title, Top(116, 25, 131, 36), k);
                c.Text(caption, Top(116, 64, 130, 16), s.Ink, 11.6f * k);
                c.Text(sub, Top(116, 80, 130, 16), s.Subtle, 11.1f * k);
            }
            Display(c, Decoration);
            var full = (int)(240 * progress);
            if (full > 0) c.Sprite("prog_fill", Top(8, 128, full, 6), R(0, 0, full, 6));
            if (CanSeek)
            {
                c.Hit("seek.top", T("재생 위치", "Seek"), Top(8, 122, 240, 15), () => {}, SliderSeek);
                if (c.Over("seek.top") || c.Held("seek.top"))
                    c.Sprite("seek_knob", Top(2 + full, 123, 12, 16));
            }
            c.Text(usb ? "L  /  R" : ClockLabel(time,total), Top(7, 136, 80, 16), s.Subtle, 11.2f * k, false, StringAlignment.Near, "Tahoma");
            string end = PodLayout && !prefs.Remaining && total > 0 ? "−"+Duration(Math.Max(0,total-time)) : Duration(total);
            c.Right(usb ? "LIVE" : end, Top(159, 136, 90, 16), s.Subtle, 11.2f * k, false, "Tahoma");
            if(!usb) ClockHit(c,Top(7,138,80,15));
            PlayerMenu(c,Top(88,138,70,15),k);
            c.Text(format, Top(12, 156, 232, 15), s.Ink, 10.8f * k, true);
            c.Text(instruction, Top(12, 171, 232, 15), s.Subtle, 10.4f * k);

        }
        c.Sprite("bot_play", Low(0, 0, 256, 192));
        PeriodPanel(c,Low(0,0,256,192));
        string[] tabs = prefs.English ? ["PC", "Wi-Fi", "USB", "Skins"] : ["내 PC", "Wi-Fi", "USB", "테마"];
        for (int i = 0; i < 4; i++)
        {
            int tab = i;
            var rect = Low(64 * i, 0, 63, 22);
            bool on = tab == (int)source;
            bool hot=c.Over("src."+i);
            if(Luna.For(s) is {} xp)
            {
                xp.Tab(c,rect,on,hot);
                c.Mid(tabs[i],rect,Color.Black,11*k,on);
            }
            else
            {
                if(!PeriodTab(c,rect,on,hot) && (on || hot)) c.Image(s.TabFace(on,hot),rect,pixel:s.Id=="arcade");
                c.Mid(tabs[i], rect, on ? s.ActiveTab : s.Tab, 11.4f * k, on);
            }
            c.Hit("src." + i, tabs[i], rect, () =>
            {
                if (tab == 3) Go(Sheet.Themes);
                else
                {
                    ChangeSource((Source)tab);
                    if (tab == 0 && !mini) Go(Sheet.Music);
                    if (tab == 1 && remote.Connected && !mini) Go(Sheet.Receive);
                }
            });
        }
        if (PodLayout)
        {
            DrawPod(c,level,quiet,loop,random);
            return;
        }
        c.Text(usb ? "USB  /  WASAPI" : has ? title : T("재생할 곡 선택", "Choose a song"), Low(8, 23, 183, 17), s.Ink, 11.1f * k);
        if(Luna.For(s) is {} list) list.Button(c,Low(202,23,48,16),c.Held("go.list"),c.Over("go.list"));
        else c.Sprite("pill48_off", Low(202, 24, 48, 14));
        c.Mid(usb ? T("설정", "Setup") : T("목록", "List"), Low(202, 23, 48, 15), s.Button, 10 * k);
        c.Hit("go.list", T("음악 목록", "Tracks"), Low(199, 22, 55, 17), () =>
        {
            if (usb) DevicePage(true);
            else Go(wifi ? Sheet.Receive : Sheet.Music);
        });
        double ratio = usb ? DisplayVolume : progress;
        int filled = (int)(232 * ratio);
        if (filled > 0) c.Sprite("seek_fill", Low(12, 44, filled, 8), R(0, 0, filled, 8));
        c.Sprite("seek_knob", Low(6 + filled, 39, 13, 18));
        if (usb && CanVolume) c.Hit("seek", "USB " + T("음량", "Volume"), Low(12, 39, 232, 17), () => { }, SliderVolume);
        else if (CanSeek) c.Hit("seek", T("재생 위치", "Seek"), Low(12, 39, 232, 17), () => { }, SliderSeek);
        if (!usb)
        {
            c.Text("−10 s", Low(13, 56, 53, 16), s.Ink, 11 * k, true, StringAlignment.Near, "Tahoma");
            c.Right("+10 s", Low(190, 56, 53, 16), s.Ink, 11 * k, true, "Tahoma");
            c.Hit("skip.back", "−10 s", Low(8, 56, 65, 17), () => TransportKey(Transport.Back10));
            c.Hit("skip.next", "+10 s", Low(183, 56, 65, 17), () => TransportKey(Transport.Ahead10));
        }
        if(Luna.For(s) is {} mute) mute.Button(c,Low(90,56,76,16),quiet,c.Over("mute"));
        else c.Sprite(quiet ? "pill76_on" : "pill76_off", Low(90, 57, 76, 14));
        c.Mid(quiet ? T("소리 켜기", "Unmute") : T("음소거", "Mute"), Low(90, 56, 76, 16), quiet && Luna.For(s)==null ? s.Pressed : s.Button, 10 * k);
        c.Hit("mute", T("음소거 전환", "Toggle mute"), Low(89, 56, 78, 17), () => TransportKey(Transport.Mute));

        string[] controls = [T("이전 곡", "Previous"), running ? T("일시 정지", "Pause") : T("재생", "Play"), T("다음 곡", "Next")];
        for (int i = 0; i < 3; i++)
        {
            string id = "transport." + i;
            var r = i == 1 ? Low(97, 75, 62, 62) : Low(i == 0 ? 12 : 180, 78, 64, 56);
            bool disabled=usb && i!=1;
            if(!PeriodTransport(c,r,i,running,disabled))
            {
                c.Image(s.TransportFace(i,c.Held(id),disabled,!c.Held(id) && c.Over(id)),r,pixel:s.Id=="arcade");
                if (i == 1) c.Sprite(running ? "icon_pause" : "icon_play", Low(116, c.Held(id) ? 95 : 94, 24, 24));
            }
            if (disabled) continue;
            var action = i == 0 ? Transport.Previous : i == 1 ? Transport.Toggle : Transport.Next;
            c.Hit(id, usb ? T("USB 음소거", "Mute USB") : controls[i], r, () => TransportKey(action));
        }
        c.Text(T("음량", "Vol"), Low(11, 137, 31, 16), s.Ink, 10.4f * k);
        c.Slider("volume", T("음량 조절", "Volume"), Low(43, 137, 148, 16), DisplayVolume,
                 SliderVolume, CanVolume, compact: true);
        c.Right(level, Low(196, 137, 51, 16), s.Ink, 10.1f * k, true);
        string[] titles = usb ? [T("설정", "Setup"), T("중지", "Stop"), T("음량 −", "Vol −"), T("음량 +", "Vol +")] :
            [loop==1?T("전체 반복","All"):loop==2?T("한 곡","One"):T("반복 끔","Repeat"),
             random?T("셔플 켬","Mix on"):T("셔플 끔","Shuffle"),T("음량 −","Vol −"),T("음량 +","Vol +")];
        for (int i = 0; i < 4; i++)
        {
            int button = i;
            bool lit = !usb && (i == 0 && loop > 0 || i == 1 && random) || c.Held("mode." + i);
            var r = Low(8 + 61 * i, 154, 58, 32);
            if(Luna.For(s) is {} xp)
            {
                xp.Button(c,r,lit,c.Over("mode."+i));
                c.Mid(titles[i],r,Color.Black,10.5f*k,lit);
            }
            else
            {
                if(!PeriodButton(c,r,lit)) c.Sprite(lit ? "btn4_on" : "btn4_off", r);
                c.Mid(titles[i], r, lit ? s.Pressed : s.Button, 10.5f * k, lit);
            }
            c.Hit("mode." + i, titles[i], r, () =>
            {
                if (usb && button == 0) DevicePage(true);
                else if (usb && button == 1) StopUsb();
                else TransportKey(button switch { 0 => Transport.Repeat, 1 => Transport.Shuffle, 2 => Transport.Quieter, _ => Transport.Louder });
            });
        }
    }

    private void DrawTitle(Canvas c, string label, RectangleF r, float k)
    {
        float font = 15 * k;
        if (fonts.Measure(label,font,true) <= r.Width)
        {
            c.Text(label, R(r.X, r.Y, r.Width, r.Height * .65f), skin.Ink, font, true);
            return;
        }
        int split = fonts.Fit(label,12*k,true,r.Width);
        var line = r with { Height = r.Height / 2 };
        c.Text(label[..split],line,skin.Ink,12*k,true);
        c.Text(label[split..],line with { Y=line.Bottom },skin.Ink,12*k,true);
    }
}
