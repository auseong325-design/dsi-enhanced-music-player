using System.Drawing.Drawing2D;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private string ThemeLine() => skin.Id switch
    {
        "lagoon" => T("물방울이 맺힌 투명 CD 플레이어", "Clear shell, rainbow disc and bubbles"),
        "matrix" => T("헤드폰과 녹색 미니디스크 액정", "Pocket MiniDisc with a green LCD"),
        "berry" => T("체크무늬 폴더폰과 하트 장식", "Checked flip phone and a heart charm"),
        "arcade" => T("파란 키캡과 8비트 멜로디", "Blue keycaps and an 8-bit melody"),
        "metro" => T("도시의 저녁을 담은 라디오", "Sunset skyline on an FM dial"),
        "ion" => T("어둠 속을 지나는 푸른 전자음", "An electric blue pulse in the dark"),
        "pop" => T("사탕색 헤드폰과 통통 튀는 음표", "Candy headphones and bouncing dots"),
        "prism" => T("얇은 빛 사이를 나는 종이비행기", "Paper plane in translucent light"),
        "stride" => T("청록색 건반과 주홍색 레코드", "Teal keys and a vermilion record"),
        "studio" => T("나무 스피커와 황금빛 아날로그 계기판", "Wood cabinets and amber VU meters"),
        "tape" => T("크림색 버튼과 돌아가는 두 개의 릴", "Ivory keys and twin cassette reels"),
        "pulse" => T("남색 레코드와 민트색 파형", "Midnight vinyl, mint waveforms"),
        "matte" => T("무광 검정과 주황색 표시등", "Soft black with an amber glow"),
        _ => T("하늘빛 유리와 하얀 음표", "Sky-blue glass and a white note")
    };

    private void DrawSkins(Canvas c)
    {
        var s = skin;
        var b = Body;
        float l = b.X + 14, r = b.Right - 14, w = r - l;
        float header = 54, baseHeight = 125;
        c.Sprite("bot_flow", R(b.X, b.Y, b.Width, b.Height - baseHeight), R(0, 68, 256, 55));
        c.Grad(R(b.X, b.Y, b.Width, header), A(s.Panel, s.Dark ? 164 : 190), A(s.Panel, 32));
        c.Text(T("테마 보관함", "Skin collection"), R(l, b.Y + 2, w - 290, header - 3), s.Ink, 19, true);
        c.Key("sound", T("효과음 ", "Cues ") + (prefs.Sound ? "ON" : "OFF"), R(r - 232, b.Y + 12, 106, 29),
            () => { prefs.Sound = !prefs.Sound; Cue("open"); Remember(); }, prefs.Sound, true, T("테마별 버튼 소리", "Theme sounds"));
        c.Key("motion", T("움직임 ", "Motion ") + (prefs.Motion ? "ON" : "OFF"), R(r - 117, b.Y + 12, 117, 29),
            () => { prefs.Motion = !prefs.Motion; Remember(); }, prefs.Motion, true, T("재생 화면 애니메이션", "Player animations"));
        float rowH = (b.Height - header - baseHeight) / 2;
        float pitch = w / 7;
        float side = Math.Min(Math.Min(rowH - 42, pitch - 11), 143);
        for (int row = 0; row < 2; row++)
        {
            float y = b.Y + header + row * rowH;
            float rack = y + rowH * .5f + side * .5f - 12;
            c.Grad(R(b.X, y, b.Width, rowH), A(s.Background, 12), A(s.Panel, 140));
            c.Grad(R(b.X, rack - 9, b.Width, 9), A(Color.Black, 0), A(Color.Black, s.Dark ? 100 : 51));
            c.Grad(R(b.X, rack, b.Width, 8), Mix(s.Edge, s.Panel, .90), Mix(s.Edge, s.Background, .28));
            c.Line(b.X, rack, b.Right, rack, A(Color.White, 195));
            c.Line(b.X, rack + 8, b.Right, rack + 8, A(Color.Black, 92));
            for (int col = 0; col < 7; col++)
            {
                var item = bank.Skins[row * 7 + col];
                string id = "skin." + item.Id;
                bool on = item == s;
                float x = l + pitch * col;
                float offset = on ? -4 : c.Over(id) ? -2 : 0;
                var sleeve = R(x + (pitch - side) / 2, rack - side + offset, side, side);
                if (on || c.Over(id))
                {
                    var glow = In(sleeve, -6);
                    c.Grad(glow, A(s.Glow, 8), A(s.Glow, on ? 198 : 82));
                    c.Frame(In(sleeve, -3), on ? s.Accent : A(s.Accent, 140), on ? 2 : 1);
                }
                // Polycarbonate CD case: dark spine, white lip and an angled glint.
                c.Fill(R(sleeve.X + 2, sleeve.Y + 3, side, side), A(Color.Black, 55));
                c.Image(item.Cover, sleeve, pixel: item.Id is "arcade" or "matrix");
                c.Frame(sleeve, A(Color.Black, 168));
                c.Frame(In(sleeve, 1), A(Color.White, 114));
                c.Grad(R(sleeve.X + 1, sleeve.Y + 1, side * .065f, side - 2), A(Color.Black, 145), A(Color.Black, 50), true);
                c.Line(sleeve.X + side * .071f, sleeve.Y + 1, sleeve.X + side * .071f, sleeve.Bottom - 1, A(Color.White, 143));
                using (var glass = new SolidBrush(A(Color.White, 35)))
                    c.G.FillPolygon(glass, new PointF[] {new(sleeve.X+2,sleeve.Y+1),
                        new(sleeve.Right-1,sleeve.Y+1),new(sleeve.Right-1,sleeve.Y+side*.21f),
                        new(sleeve.X+1,sleeve.Y+side*.64f)});
                if (prefs.Theme == item.Id)
                {
                    var check = R(sleeve.Right - 19, sleeve.Bottom - 18, 18, 17);
                    c.Fill(check, A(Color.Black, 180));
                    c.Line(check.Left + 4, check.Top + 8, check.Left + 8, check.Top + 12, Color.White, 2);
                    c.Line(check.Left + 8, check.Top + 12, check.Right - 3, check.Top + 5, Color.White, 2);
                }
                var label = R(x, rack + 10, pitch, 22);
                if (on) c.Patch("seg82_on", label);
                c.Mid(item.Name, label, on ? s.Pressed : s.Ink, Math.Min(12.6f, (pitch - 4) / 6.75f), true, "Tahoma");
                c.Hit(id, item.Name + T("   ·   두 번 눌러 PC에 적용", "   ·   Double-click to apply"), R(x, y, pitch, rowH),
                    () => SelectSkin(item), twice: () => SelectSkin(item, true));
            }
        }
        float bottom = b.Bottom - baseHeight;
        c.Line(b.X, bottom, b.Right, bottom, s.Edge);
        c.Grad(R(b.X, bottom + 1, b.Width, baseHeight - 1), Mix(s.Background, s.Panel, .8), Mix(s.Panel, s.Background, .73));
        c.Text(s.Name, R(l, bottom + 4, w - 180, 30), s.Ink, 18, true, StringAlignment.Near, "Tahoma");
        c.Text(ThemeLine(), R(l, bottom + 31, w - 128, 22), s.Subtle, 13);
        c.Right(Preview ? T("미리보기", "Preview") : T("현재 PC 테마", "Active on PC"), R(r - 128, bottom + 8, 128, 24), s.Accent, 13, true);
        c.Key("undo.skin", T("되돌리기", "Revert"), R(l, bottom + 59, 86, 32),
            () => { bank.Set(prefs.Theme); Cue("back"); RecolorList(); }, false, Preview);
        c.Key("save.skin", T("PC에 적용", "Apply to PC"), R(l + 92, bottom + 59, 110, 32),
            () => SelectSkin(s, true), true, true, T("PC에 저장", "Save to PC") + "   Enter");
        bool linked = remote.Connected && remote.ThemeId != null && !remote.Busy && remote.Pending == 0;
        var other = bank.Skins.FirstOrDefault(v => v.Id == remote.ThemeId);
        float mw = Math.Min(146, (w - 217) / 2);
        c.Key("read.skin", T("DSi에서 가져오기", "Use DSi skin"), R(r - 2 * mw - 6, bottom + 59, mw, 32),
            () => SelectSkin(other!, true), false, linked && other != null);
        c.Key("write.skin", T("DSi에 적용", "Apply to DSi"), R(r - mw, bottom + 59, mw, 32),
            () => link.ApplyTheme(s.Id), false, linked && remote.ThemeId != s.Id);
        string hint = remote.Connected ? remote.ThemeId == null ? T("본체 통합판에서 테마 동기화 가능", "Theme sync needs the unified player") :
            "DSi   ·   " + (other?.Name ?? T("기본 화면 또는 별도 테마", "Built-in or custom skin")) :
            T("Wi-Fi로 연결하면 본체 테마도 바꿀 수 있습니다.", "Connect over Wi-Fi to change the DSi skin.");
        c.Text(hint, R(l, bottom + 94, w - 5, 25), s.Subtle, 12);
    }
}
