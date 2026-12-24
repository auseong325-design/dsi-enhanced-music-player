using System.Drawing.Drawing2D;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private static readonly string BuildLabel =
        (System.Reflection.CustomAttributeExtensions.GetCustomAttribute<System.Reflection.AssemblyInformationalVersionAttribute>(
            typeof(StudioForm).Assembly)?.InformationalVersion ?? "").Split('+')[0].Replace("-alpha.", " α");

    private RectangleF Body => LibraryLayout ? In(work, 2) : R(work.X + 2, work.Y + 41, work.Width - 4, work.Height - 43);

    private void DrawFrame(Canvas c)
    {
        var s = skin;
        bool flat = s.Id is "stride" or "ion" or "arcade";
        float bar = mini ? 32 : 36;
        c.Grad(R(0, 0, width, height), Mix(s.Panel, s.Background, .56), Mix(s.Background, s.Edge, .25));
        // Bevels, finely ruled metal and the original title-strip gradient.
        if (s.Id is "matrix" or "studio" or "matte" or "tape")
            for (float y = bar; y < height; y += 3) c.Fill(R(0, y, width, 1), A(s.Ink, 12));
        if (s.Id == "berry")
        {
            for (float x = 0; x < width; x += 13) c.Fill(R(x, 0, 6, height), A(s.Accent, 14));
            for (float y = bar; y < height; y += 13) c.Fill(R(0, y, width, 6), A(s.Accent, 14));
        }
        var xp=Luna.For(s);
        if(xp!=null)
        {
            c.Fill(R(0,0,width,height),Skin.Hex("ece9d8"));
            xp.Bliss(c,R(4,bar,width-8,height-bar-4));
            xp.Caption(c,width,bar);
            DrawBrand(c,bar,Skin.Hex("003399"),Color.White);
        }
        else
        {
            c.Frame(R(0, 0, width, height), Mix(s.Edge, Color.Black, .4));
            c.Frame(R(1, 1, width - 2, height - 2), A(Color.White, s.Dark ? 37 : 195));
            c.Sprite("top_now", R(1, 1, width - 2, bar), R(1, 0, 207, 16));
            if (!flat) c.Grad(R(1, 2, width - 2, bar * .44f), A(Color.White, s.Dark ? 32 : 56), A(Color.White, 5));
            c.Fill(R(1, bar, width - 2, 1), A(Color.Black, 110));
            DrawBrand(c, bar, A(Color.Black, 120), s.Bar);
        }
        if(s.Id=="classicamp") AmpRails(c,bar);
        if(s.Id=="diner") DinerFrame(c,bar);
        if (!mini && width >= 976)
        {
            float x = bar + 123 - (prefs.Icon ? 0 : NoIcon);
            c.Fill(R(x, 9, 1, bar - 16), A(s.Bar, 95));
            c.Text(s.Name, R(x + 14, 1, Math.Min(148, width - 824), bar), s.Bar, 14, true, StringAlignment.Near, "Tahoma");
            c.Hit("go.themes", T("테마 보관함", "Skins"), R(x + 5, 6, Math.Min(145, width - 824), bar - 10), () => Go(Sheet.Themes));
        }
        DrawTitleTools(c, bar);
        if (!mini)
        {
            c.Panel(work, true);
            c.Fill(Body, s.Panel);
        }
    }

    private const float NoIcon = 27;            // the wordmark moves this far to the left without the icon

    private void DrawBrand(Canvas c, float bar, Color shade, Color ink)
    {
        float side = bar < 36 ? 26 : 32;        // the mini player has a lower strip
        if (prefs.Icon) Brand.Icon(c, R(21 - side / 2, bar / 2 + 1 - side / 2, side, side));
        float x = prefs.Icon ? 41 : 41 - NoIcon;
        float foot = MathF.Floor(bar / 2) + 8;
        Brand.Mark(c, x + 1, foot + 1, 14, shade);
        Brand.Mark(c, x, foot, 14, ink);
    }

    private void DrawTabs(Canvas c)
    {
        if (LibraryLayout) { DrawSidebar(c); return; }
        string[] labels = prefs.English ? ["PC Music", "Send", "Receive", "Convert", "Connect", "Skins", "Drawer"]
                                     : ["PC 음악", "보내기", "받기", "변환", "연결", "테마", "서랍"];
        for (int i = 0; i < labels.Length; i++)
        {
            var dest = (Sheet)i;
            string key = "nav." + dest;
            float size = (work.Width - 4) / labels.Length;
            var box = R(work.X + 2 + i * size, work.Y + 2, size, 38);
            bool on = page == dest;
            if(Luna.For(skin) is {} xp)
            {
                xp.Tab(c,box,on,c.Over(key));
                c.Mid(labels[i],box,Color.Black,13,on);
            }
            else
            {
                if(!PeriodTab(c,box,on,c.Over(key))) c.Image(skin.TabFace(on,!on && c.Over(key)),box,pixel:skin.Id=="arcade");
                c.Mid(labels[i], box, on ? skin.ActiveTab : skin.Tab, 14, on);
            }
            c.Hit(key, labels[i] + $"   F{i + 1}", box, () => Go(dest));
        }
    }

    private void DrawFooter(Canvas c)
    {
        var s = skin;
        float y = height - 29;
        c.Grad(R(2, y, width - 4, 27), Mix(s.Background, s.Panel, .63), Mix(s.Background, s.Edge, .32));
        c.Line(1, y, width - 1, y, s.Edge);
        c.Line(2, y + 1, width - 2, y + 1, A(Color.White, s.Dark ? 45 : 210));
        foreach(float x in new[]{width-221,width-107})
        {
            c.Fill(R(x,y+5,1,17),s.Edge);
            c.Fill(R(x+1,y+5,1,17),A(Color.White,92));
        }
        bool active = remote.Busy || remote.Pending > 0;
        c.Lamp(13, y + 9, active ? Skin.Hex("f5ab24") : remote.Connected || USB ? Skin.Hex("4cb44f") : s.Glow);
        string info = active ? TransferLabel() : messageUntil > 0 ? status :
            converting != null ? conversionText :
            page == Sheet.Music && TagsPending ? T("곡 정보 읽는 중…", "Reading track details…") :
            remote.Connected ? T("DSi 연결됨", "Connected") + "   " + remote.Peer :
            remote.Listening ? T("DSi 연결 대기 중", "Waiting for DSi") :
            USB ? UsbStatus() : remote.Paired ? T("PC 모드   ·   연결에서 Wi-Fi 대기를 시작하거나 USB 입력을 선택하세요.",
                                 "PC mode   ·   Open Connect for Wi-Fi or USB audio.") :
            T("PC 모드   ·   파일을 끌어 놓거나 연결 탭에서 DSi를 등록하세요.",
              "PC mode   ·   Drop files here or pair your DSi under Connect.");
        float cutoff = active ? width - 372 : width - 224;
        c.Text(info, R(28, y + 1, cutoff - 30, 25), s.Ink, 12);
        if (active)
        {
            c.Progress(R(cutoff + 6, y + 9, 144, 9), remote.Total > 0 ? (double)remote.Completed / remote.Total : 0);
            c.Key("cancel.all", T("전송 취소", "Cancel"), R(width - 208, y + 2, 91, 23), link.Cancel, false, true, size: 12);
        }
        else
        {
            c.Right(remote.Paired ? T("SD 등록됨", "SD paired") : T("SD 미등록", "Pair SD"),
                    R(width - 217, y + 1, 100, 25), s.Ink, 12, true);
            c.Hit("go.pair", T("연결 설정", "Connection setup"), R(width - 217, y + 1, 100, 25), () => DevicePage(false));
        }
        c.Right(BuildLabel, R(width - 111, y + 1, 91, 25), s.Subtle, 11, true, "Tahoma");
        for (int i = 0; i < 3; i++) c.Line(width - 6 - i * 4, height - 4, width - 4, height - 6 - i * 4, s.Edge);
    }
}
