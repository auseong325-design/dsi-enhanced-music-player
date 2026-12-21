using DsiMusic.Wifi;
using System.Drawing.Drawing2D;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    // A horizontal transport, a source selector and a large working list.
    // The DSi layout and this one share the player, theme bank and hot spots.
    private void DrawLibraryPlayer(Canvas c, string title, string artist, string album, string level,
                                   bool quiet, bool running, bool has, double time, double total, int loop, bool random)
    {
        var s = skin;
        bool usb = source == Source.Usb;
        var rim = Mix(s.Edge, s.Ink, .22);
        float x = deck.X + 10, y = deck.Y, right = deck.Right - 11;
        c.Panel(deck);
        c.Line(x+133, y+9, x+133, deck.Bottom-9, A(s.Edge, 140));
        c.Line(x+134, y+9, x+134, deck.Bottom-9, A(Color.White, s.Dark ? 22 : 175));
        Color selected = Mix(s.Panel, s.Accent, .14);
        string[] controls = [T("이전 곡", "Previous"), running ? T("일시 정지", "Pause") : T("재생", "Play"), T("다음 곡", "Next")];
        for (int i=0; i<3; i++)
        {
            string id = "transport." + i;
            float size = i == 1 ? 46 : 35;
            float cx = x + 62 + (i - 1)*43;
            float cy = y + 32;
            var r = R(cx-size/2, cy-size/2, size, size);
            bool disabled = usb && i != 1;
            bool pressed = c.Held(id);
            c.Dot(r, rim);
            using var shine = new LinearGradientBrush(r, A(Color.White, 238), A(Color.Black, 84), 90f);
            c.G.FillEllipse(shine, In(r, 1));
            Color face = i == 1 ? s.Accent : c.Over(id) ? selected : Mix(s.Panel, s.Background, .65);
            Color light = Mix(face, Color.White, pressed ? .02 : i == 1 ? .25 : s.Dark ? .19 : .58);
            Color dark = Mix(face, Color.Black, pressed ? .3 : .12);
            using var gloss = new LinearGradientBrush(r, pressed ? dark : light, pressed ? light : dark, 90f);
            c.G.FillEllipse(gloss, In(r, 2));
            Color ink = disabled ? Mix(s.Ink, face, .64) : i == 1 ? Legible(face) : s.Ink;
            using var glyph = new SolidBrush(ink);
            if (pressed) cy++;
            if (i == 1 && running)
            {
                c.Fill(R(cx-7, cy-8, 5, 16), ink);
                c.Fill(R(cx+2, cy-8, 5, 16), ink);
            }
            else
            {
                int dir = i == 0 ? -1 : 1;
                float wide = i == 1 ? 9 : 6;
                float pos = i == 1 ? cx + 2 : cx - dir * 1.6f;
                c.G.FillPolygon(glyph, new PointF[] { new(pos+wide*dir,cy), new(pos-wide*.65f*dir,cy-wide), new(pos-wide*.65f*dir,cy+wide) });
                if (i != 1) c.Fill(R(cx+dir*6-1,cy-6,2,12), ink);
            }
            var action = i == 0 ? Transport.Previous : i == 1 ? Transport.Toggle : Transport.Next;
            if (!disabled) c.Hit(id, usb ? T("USB 음소거", "Mute USB") : controls[i], r, () => TransportKey(action));
        }
        if (usb) c.Mid("USB  AUDIO", R(x, y+56, 124, 26), s.Subtle, 11.5f, true, "Tahoma");
        else
        {
            c.Key("skip.back", "−10 s", R(x, y+59, 59, 23), () => TransportKey(Transport.Back10), size: 11.5f);
            c.Key("skip.next", "+10 s", R(x+65, y+59, 59, 23), () => TransportKey(Transport.Ahead10), size: 11.5f);
        }

        // A recessed song window. Reserve the timer width before trimming the title.
        var display = R(x+146, y+7, right-x-356, 74);
        c.Grad(display, Mix(s.Panel, s.Background, .48), s.Panel);
        c.Frame(display, rim);
        c.Line(display.X+1, display.Y+1, display.Right-1, display.Y+1, A(Color.Black, 35));
        c.Line(display.X, display.Bottom, display.Right, display.Bottom, A(Color.White, s.Dark ? 48 : 218));
        var art = R(display.X+7, display.Y+7, 60, 60);
        var bmp = source == Source.Local && has && albumArt != null && page != Sheet.Themes ? albumArt : s.Cover;
        float f = art.Width / Math.Max(bmp.Width,bmp.Height);
        c.Fill(art, Mix(s.Panel,s.Ink,.1));
        c.Image(bmp, R(art.X+(60-bmp.Width*f)/2, art.Y+(60-bmp.Height*f)/2, bmp.Width*f, bmp.Height*f), pixel:s.Id=="arcade");
        c.Frame(art, A(rim, 180));
        c.Hit("go.art", T("테마 보관함", "Skins"), art, () => Go(Sheet.Themes));
        float text = art.Right + 11, textWidth = display.Right - text - 12;
        string timerLabel = usb ? "LIVE" : Duration(time) + " / " + Duration(total);
        float tw = Math.Max(102, c.G.MeasureString(timerLabel, fonts.Get(12, true, "Tahoma")).Width + 3);
        c.Text(title, R(text, y+10, textWidth-tw, 24), s.Ink, 16, true);
        c.Right(timerLabel, R(display.Right-tw-10, y+11, tw, 23), s.Subtle, 12, true, "Tahoma");
        string byline = has ? string.Join("   /   ", new[]{artist,album}.Where(z=>z.Length>0)) :
            source==Source.Wifi ? T("본체에서 곡을 선택하세요", "Choose music on DSi") :
            T("곡이나 폴더를 목록에 끌어 놓으세요", "Drop music or a folder into the list");
        c.Text(byline, R(text,y+34,textWidth-66,18), s.Subtle, 12.5f);
        c.Right(source == Source.Wifi ? "WI-FI" : usb ? "USB" : "PC", R(display.Right-68,y+34,58,18), s.Accent, 11, true, "Tahoma");
        if (!usb) c.Slider("seek", T("재생 위치", "Seek"), R(text+3,y+53,textWidth-7,24),
                           DisplayProgress, SliderSeek, CanSeek);
        else
        {
            PeakBar(c, R(text, y+57, textWidth, 5), audio?.Left ?? 0);
            PeakBar(c, R(text, y+66, textWidth, 5), audio?.Right ?? 0);
        }

        float vx = right-194;
        c.Key("mute", quiet ? T("소리 켜기","Unmute") : T("음소거","Mute"),
              R(vx, y+8, 69, 22), () => TransportKey(Transport.Mute), quiet, size:11.5f);
        c.Right(T("음량  ","Volume  ")+level, R(vx+71, y+8, 122, 22), s.Ink, 12, true);
        c.Key("mode.2", "−", R(vx,y+33,21,21), () => TransportKey(Transport.Quieter), tip:T("음량 줄이기","Quieter"));
        c.Key("mode.3", "+", R(right-21,y+33,21,21), () => TransportKey(Transport.Louder), tip:T("음량 높이기","Louder"));
        c.Slider("volume", T("음량 조절","Volume"), R(vx+31,y+31,132,25), DisplayVolume, SliderVolume, CanVolume);
        c.Key("mode.0", usb ? T("설정","Setup") : loop==1 ? T("전체 반복","Repeat all") :
              loop==2 ? T("한 곡 반복","Repeat one") : T("반복 끔","Repeat off"), R(vx,y+59,95,23),
              () => { if (usb) DevicePage(true); else TransportKey(Transport.Repeat); }, !usb && loop>0, size:12);
        c.Key("mode.1", usb ? T("중지","Stop") : random ? T("셔플 켬","Shuffle on") : T("셔플 끔","Shuffle off"),
              R(vx+100,y+59,94,23), () => { if (usb) StopUsb(); else TransportKey(Transport.Shuffle); },
              !usb && random, size:12);
    }

    // Short, hand-drawn toolbar glyphs. Avoid platform-dependent emoji and font fallback.
    private static void LibraryIcon(Canvas c, int index, float x, float y, Color col)
    {
        if (index==0)
        {
            c.Fill(R(x+4,y+2,2,11),col);
            c.Fill(R(x+14,y,2,10),col);
            c.Line(x+4,y+3,x+15,y+1,col,2);
            c.Dot(R(x,y+10,6,5),col);
            c.Dot(R(x+10,y+8,6,5),col);
        }
        else if (index is 1 or 2)
        {
            int d = index==1 ? 1 : -1;
            float a = x + 8 + 6*d;
            c.Line(x+8-7*d, y+8, a, y+8, col, 2);
            c.Line(a-5*d, y+3, a, y+8, col, 2);
            c.Line(a-5*d, y+13, a, y+8, col, 2);
        }
        else if (index==3)
        {
            c.Frame(R(x,y+1,16,14),col,1.3f);
            for(int i=0;i<3;i++)
            {
                c.Fill(R(x+2,y+3+4*i,2,2),col);
                c.Fill(R(x+12,y+3+4*i,2,2),col);
            }
            c.Line(x+6,y+5,x+10,y+8,col,1.5f);
            c.Line(x+10,y+8,x+6,y+11,col,1.5f);
        }
        else if(index==4)
        {
            c.Frame(R(x+1,y,14,7),col,1.3f);
            c.Frame(R(x,y+8,16,8),col,1.3f);
            c.Fill(R(x+4,y+10,8,3),col);
        }
        else
        {
            c.Frame(R(x,y+2,15,13),col,1.25f);
            c.Line(x+3,y+3,x+3,y+14,col,1);
            c.Dot(R(x+6,y+5,6.5f,6.5f),col);
        }
    }

    // Logical widths are shared by the scrollable native list and its header.
    // Only Music in the library layout shows the expanded tag view.
    private static (float Artist, float Album, float Type) TrackDividers(float width)
    {
        float usable = width - 71 - 153;
        return (71 + usable * .42f, 71 + usable * .69f, width - 153);
    }

    private void DrawTrackHeader(Canvas c, RectangleF head)
    {
        float w = fileList.Visible ? fileList.ClientSize.Width / zoom : head.Width - 4;
        float x = head.X + 2, y = head.Y + 1, h = head.Height - 2;
        var (artist, album, type) = TrackDividers(w);
        var ink = skin.Subtle;
        void Column(int id, string caption, float left, float right, float inset)
        {
            string key = "sort." + id;
            var button = R(x+left, y, right-left, h);
            bool active = id == MusicSort;
            if (c.Over(key) || (active && id != 0))
                c.Fill(button, A(skin.Accent, c.Held(key) ? 80 : 35));
            c.Line(button.Right-1, y+3, button.Right-1, y+h-3, skin.Edge);
            c.Line(button.Right, y+3, button.Right, y+h-3, A(Color.White, 106));
            c.Text(caption, R(button.X+inset,y,button.Width-inset-15,h),ink,12,true);
            if (active && id != 0)
            {
                float arrow = button.Right - 11, cy = y + h/2;
                int k = MusicDescending ? 1 : -1;
                using var pin = new SolidBrush(ink);
                c.G.FillPolygon(pin, new PointF[] { new(arrow-4,cy-2*k), new(arrow+4,cy-2*k), new(arrow,cy+3*k) });
            }
            c.Hit(key, id == 0 ? T("원래 순서", "Original order") :
                T(caption + " 순으로 정렬", "Sort by " + caption), button, () => SortMusic(id));
        }
        Column(0, "#", 0, 42, 15);
        Column(1, T("곡명", "Title"), 42, artist-7, 29);
        Column(2, T("아티스트", "Artist"), artist-7, album-7, 7);
        Column(3, T("앨범", "Album"), album-7, type-7, 7);
        c.Text(T("형식", "Type"),R(x+type,y,59,h),ink,12,true);
        c.Line(x+w-92,y+3,x+w-92,y+h-3,skin.Edge);
        c.Right(T("크기", "Size"),R(x+w-88,y,78,h),ink,12,true);
    }

    private void DrawTrack(Canvas c, Row row, float w, float h, Color ink, Color sub, bool playingNow)
    {
        var (artist, album, type) = TrackDividers(w);
        var (title, by, record) = TrackInfo(row.Path);
        if (string.IsNullOrWhiteSpace(title)) title = Path.GetFileNameWithoutExtension(row.Label);
        c.Text(title, R(71,0,artist-84,h), ink,13,playingNow);
        c.Text(by.Length > 0 ? by : "—", R(artist,0,album-artist-13,h),sub,12.5f);
        c.Text(record.Length > 0 ? record : "—", R(album,0,type-album-13,h),sub,12.5f);
        c.Text(row.Detail, R(type,0,56,h),sub,11.5f,false,StringAlignment.Near,"Tahoma");
    }

    private void DrawSidebar(Canvas c)
    {
        var s = skin;
        var rail = R(10, work.Y, work.X-17, work.Height);
        c.Panel(rail, true);
        c.Grad(In(rail, 2), Mix(s.Background, s.Panel, .49), s.Panel);
        float x=rail.X+2, w=rail.Width-4;
        float itemH = Math.Clamp((rail.Height-110)/9, 25, 38);
        float y = rail.Y+3;
        void Group(string text)
        {
            c.Grad(R(x,y,w,24), Mix(s.Background,s.Panel,.68), Mix(s.Background,s.Edge,.24));
            c.Line(x,y+23,x+w,y+23,s.Edge);
            c.Text(text, R(x+10, y, w-16, 23), s.Subtle, 12, true);
            y += 26;
        }
        Group(T("보관함", "Library"));
        string[] labels = prefs.English ? ["Music", "Send", "Receive", "Convert", "Connect", "Skins"] :
                                         ["내 음악", "보내기", "받기", "미디어 변환", "기기 연결", "테마"];
        for(int i=0;i<labels.Length;i++)
        {
            var dest=(Sheet)i;
            string key = "nav."+dest;
            bool on=page==dest;
            var row=R(x,y,w,itemH);
            if(on) c.Sprite("row_sel20",row);
            else if(c.Over(key)) c.Fill(row,A(s.Accent,32));
            var ink=on ? s.Select : s.Ink;
            LibraryIcon(c,i,x+10,y+(itemH-16)/2,on?s.Select:s.Accent);
            c.Text(labels[i],R(x+34,y,w-66,itemH),ink,13,on);
            c.Right("F"+(i+1),R(rail.Right-36,y,22,itemH),on?s.Select:s.Subtle,10.5f,false,"Tahoma");
            c.Hit(key,labels[i],row,()=>Go(dest));
            y+=itemH;
        }
        y+=8;
        Group(T("재생 기기", "Playback source"));
        string[] names = [T("이 컴퓨터","This PC"), "DSi   /   Wi-Fi", "DSpico   /   USB"];
        for (int i=0;i<3;i++)
        {
            int idx=i;
            bool on=(int)source==idx;
            string key="src."+i;
            var row=R(x,y,w,itemH);
            if(c.Over(key)||on) c.Fill(row,A(s.Accent,on?31:17));
            c.Lamp(x+14,y+itemH/2-4,on?s.Accent:Mix(s.Edge,s.Panel,.65),8);
            c.Text(names[i],R(x+33,y,w-38,itemH),s.Ink,12,on);
            c.Hit(key,names[i],row,()=>ChangeSource((Source)idx));
            y+=itemH;
        }
        // A separate shortcut for the DS tab action and one for the current play list.
        if (rail.Bottom-y>40)
        {
            c.Key("go.list", T("재생 목록","Track list"), R(x+7,rail.Bottom-34,w-43,25),
                  () => { if (source==Source.Usb) DevicePage(true); else Go(source==Source.Wifi?Sheet.Receive:Sheet.Music); },size:12);
            var button=R(rail.Right-32,rail.Bottom-34,25,25);
            c.Image(s.Cover,button);
            c.Frame(button,s.Edge);
            c.Hit("src.3",T("테마 변경","Change skin"),button,()=>Go(Sheet.Themes));
        }
    }
}
