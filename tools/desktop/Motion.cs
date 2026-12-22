using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    // Recreate the small motifs in the 128 x 18 decoration area. Never shift
    // the cover or metadata. The USB monitor overrides these with actual peaks.
    private void Animate(Canvas c, RectangleF box)
    {
        var s = skin;
        var save = c.G.Save();
        c.G.SetClip(box, System.Drawing.Drawing2D.CombineMode.Intersect);
        c.G.TranslateTransform(box.X, box.Y);
        c.G.ScaleTransform(box.Width / 128, box.Height / 18);
        int tick = Phase;
        float t = tick * .36f;
        var ink = s.Accent;
        void Twinkle(float x, float y, float a, Color col)
        {
            c.Line(x - a, y, x + a, y, col);
            c.Line(x, y - a, x, y + a, col);
            c.Dot(R(x - 1, y - 1, 2, 2), col);
        }
        void Ring(float x, float y, float d, Color col)
        {
            using var p = new Pen(col, 1);
            c.G.DrawEllipse(p, x - d / 2, y - d / 2, d, d);
        }
        if (prefs.Panel!=3 && prefs.Motion && source == Source.Usb && audio != null)
        {
            PeakBar(c, R(0, 2, 127, 5), audio.Left);
            PeakBar(c, R(0, 10, 127, 5), audio.Right);
        }
        else switch (s.Id)
            {
                case "folder":
                    for (int i = 0; i < 5; i++)
                        c.Fill(R(2+4*i,15-2*i,3,2+2*i), i < 5 - Math.Abs((tick/2)%8 - 4) ? ink : A(ink, 80));
                    for (int i = 0; i < 4; i++)
                    {
                        int p = (tick + 9*i) % 38;
                        if (p < 9) Twinkle(37 + i*25, 6 + i%2*5, 4-Math.Abs(4-p), i%2 == 0 ? Skin.Hex("e9759c") : ink);
                    }
                    break;
                case "soda":
                    for (int i = 0; i < 40; i++)
                        c.Fill(R(3+i*3,11+MathF.Sin((i*2+tick)*MathF.PI/12)*2,3,1.25f), ink);
                    for (int i = 0; i < 4; i++)
                    {
                        int p = (tick + 4*i) % 17;
                        if (p < 11) Twinkle(11+31*i+MathF.Sin((p+i)*.26f)*6,12-p,1+i%2,i%2 == 1 ? ink : Skin.Hex("f8841e"));
                    }
                    break;
                case "orbit":
                    for (int i = 0; i < 6; i++)
                    {
                        float angle = (tick-i)*MathF.PI/12;
                        c.Fill(R(64+MathF.Sin(angle)*48,8+MathF.Cos(angle)*6,4,2),A(ink,250-i*36));
                    }
                    break;
                case "berry":
                    for (int i = 0; i < 3; i++)
                    {
                        float y = 8 + 3 * MathF.Sin(t + i);
                        c.Mid("♥", R(28 + i * 29, y - 5, 10, 11), Skin.Hex("ee2365"), 9, true, "Segoe UI Symbol");
                        Twinkle(17 + 28 * i, 7, 2 + MathF.Sin(t * 2 + i) * 1.3f, ink);
                    }
                    break;
                case "lagoon":
                    for (int i = 0; i < 7; i++)
                    {
                        float y = 20 - (tick + i * 7) % 23, x = 9 + i * 18 + MathF.Sin(t * .7f + i) * 3;
                        Ring(x, y, 3 + i % 3 * 2, A(ink, 130));
                        c.Dot(R(x - 2, y - 2, 2, 2), Color.White);
                    }
                    break;
                case "arcade":
                    for (int i = 0; i < 4; i++)
                    {
                        float x = (tick * 2 + i * 36) % 145 - 10, y = 4 + MathF.Round(MathF.Sin(t + i * 2) * 3);
                        c.Fill(R(x, y, 2, 7), ink); c.Fill(R(x, y, 5, 2), ink); c.Fill(R(x - 3, y + 6, 5, 3), ink);
                    }
                    break;
                case "tape":
                    foreach (float x in new[] { 34f, 97f })
                        for (int i = 0; i < 3; i++)
                        {
                            float angle = t + 2.0944f * i;
                            c.Dot(R(x - 1 + 3 * MathF.Cos(angle), 8 + 3 * MathF.Sin(angle), 2, 2), ink);
                        }
                    break;
                case "metro":
                    int needle = 64 + (int)(58 * Math.Sin(.21 * t));
                    c.Fill(R(needle, 2, 2, 15), s.Meter); c.Fill(R(needle - 2, 2, 6, 3), s.Peak);
                    break;
                case "pop":
                    for (int i = 0; i < 7; i++)
                        c.Dot(R(5 + 17 * i, 9 - 6 * MathF.Sin(t + i), 5, 5), i % 2 == 0 ? Skin.Hex("ff325b") : ink);
                    break;
                case "prism":
                    float jet = (tick * 3) % 158 - 16;
                    for (int i = 1; i < 16; i++) c.Dot(R(jet - 5 * i, 9 + 4 * MathF.Sin((jet - 5 * i) / 20), 1.5f, 1.5f), ink);
                    float altitude = 8 + 4 * MathF.Sin(jet / 20);
                    using (var b = new SolidBrush(ink))
                        c.G.FillPolygon(b, new PointF[]{new(jet-3,altitude-3),new(jet+8,altitude-5),
                        new(jet,altitude+4),new(jet,altitude)});
                    break;
                case "ion":
                    for (int i = 0; i < 3; i++) Ring(64, 9, (tick * 2 + i * 11) % 33 + 2, A(s.Meter, 178));
                    break;
                case "itunes":
                case "pulse":
                    for (int i = 0; i < 127; i += 2)
                    {
                        float d = 6 * MathF.Sin(t + i / 12f);
                        c.Dot(R(i, 8 + d, 1.6f, 1.6f), ink); c.Dot(R(i, 8 - d, 1.6f, 1.6f), Skin.Hex("b895ff"));
                    }
                    break;
                case "classicamp":
                case "matrix":
                case "studio":
                case "stride":
                    for (int i = 0; i < 19; i++)
                    {
                        float h = 1 + MathF.Round(2 + 2 * MathF.Sin(t + i * .57f));
                        if (s.Id == "studio" && i > 9 + 6 * MathF.Cos(t * .4f)) break;
                        for (int j = 0; j < h; j++)
                            c.Fill(R(3 + i * 6, 13 - j * 2.5f, 4.5f, 1.7f), s.Id == "studio" ? s.Meter : s.Id == "stride" && i % 3 == 0 ? s.Meter : ink);
                    }
                    break;
                case "ipod":
                case "luna":
                case "matte":
                    for (int i = 0; i < 4; i++) c.Fill(R(1 + ((tick + i) % 18) * 7, 7, 5, 5), A(ink, 52 + 56 * i));
                    break;
                default:
                    for (int i = 0; i < 3; i++)
                    {
                        float ph = tick * .08f + i * 2.1f;
                        Twinkle(15 + i * 43 + MathF.Sin(ph) * 11, 9 + MathF.Cos(ph) * 4, 2.5f + 2 * MathF.Sin(t + 2 * i), A(s.Accent, 180));
                    }
                    break;
            }
        c.G.Restore(save);
    }
}
