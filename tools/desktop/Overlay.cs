using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private sealed class Overlay : Form
    {
        private readonly StudioForm app;
        private readonly float scale;
        private readonly bool line;
        private readonly Bitmap surface;
        private Point grip;
        private (string,int,string,bool) previous;
        private Bitmap? lastCover;
        private (string,string,bool) lastTitle;
        private readonly Rectangle area;
        protected override bool ShowWithoutActivation=>true;
        protected override CreateParams CreateParams
        {
            get
            {
                var p=base.CreateParams;
                p.ExStyle|=0x08080080; // WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TOOLWINDOW
                return p;
            }
        }
        protected override void WndProc(ref Message m)
        {
            if(m.Msg==0x21) { m.Result=3; return; }
            base.WndProc(ref m);
        }
        internal Overlay(StudioForm owner,bool lyric)
        {
            app=owner; line=lyric;
            area=Screen.FromControl(app).WorkingArea;
            scale=Math.Min(app.DeviceDpi/96f,(area.Width-20)/(line?620f:286f));
            FormBorderStyle=FormBorderStyle.None;
            ShowInTaskbar=false;
            StartPosition=FormStartPosition.Manual;
            AutoScaleMode=AutoScaleMode.None;
            TopMost=true;
            ClientSize=new((int)((line?620:286)*scale),(int)((line?48:80)*scale));
            surface=new Bitmap(Width,Height,PixelFormat.Format32bppPArgb);
            if(line)
            {
                Location=new(app.prefs.LyricX??area.Left+(area.Width-Width)/2,app.prefs.LyricY??area.Bottom-Height-60);
                if(!Screen.AllScreens.Any(s=>s.WorkingArea.Contains(Bounds)))
                    Location=new(area.Left+(area.Width-Width)/2,area.Bottom-Height-60);
            }
            Cursor=line?Cursors.SizeAll:Cursors.Hand;
        }
        protected override void OnMouseDown(MouseEventArgs e)
        {
            if(e.Button!=MouseButtons.Left) return;
            if(!line)
            {
                Hide();
                if(app.WindowState==FormWindowState.Minimized) app.WindowState=FormWindowState.Normal;
                app.Activate();
            }
            else if(e.X>=Width-26*scale) app.ToggleDesktop();
            else { grip=e.Location; Capture=true; }
        }
        protected override void OnMouseMove(MouseEventArgs e)
        {
            if(!line || !Capture || e.Button!=MouseButtons.Left) return;
            var p=Cursor.Position;
            var work=Screen.FromPoint(p).WorkingArea;
            Location=new(Math.Clamp(p.X-grip.X,work.X,Math.Max(work.X,work.Right-Width)),
                         Math.Clamp(p.Y-grip.Y,work.Y,Math.Max(work.Y,work.Bottom-Height)));
        }
        protected override void OnMouseUp(MouseEventArgs e)
        {
            Capture=false;
            if(!line || !Visible) return;
            app.prefs.LyricX=Left; app.prefs.LyricY=Top;
            app.Remember();
        }
        internal void Lyric(SongLyrics song,double time)
        {
            int index=song.Timed?Math.Max(0,song.Index(time)):app.lyricScroll;
            string text=app.fonts.Trim(song.Lines[index].Text,24,true,576);
            float w=app.fonts.Measure(text,24,true);
            int fill=(int)(w*song.Progress(index,time));
            var key=(text,fill,app.skin.Id,app.skin.Blur);
            if(Visible && previous==key) return;
            previous=key;
            using(var g=Graphics.FromImage(surface))
            {
                g.Clear(Color.Transparent);
                var c=new Canvas(g,app.skin,app.fonts,scale,null,null,null);
                var r=R(6,0,584,48);
                for(int i=-2;i<=2;i++)
                for(int j=-2;j<=2;j++)
                    if(i*i+j*j<=5) c.Mid(text,R(r.X+i,j,r.Width,48),Color.Black,24,true);
                c.Mid(text,r,Color.White,24,true);
                var saved=g.Save();
                g.SetClip(R(298-w/2,0,fill,48),CombineMode.Intersect);
                c.Mid(text,r,Mix(app.skin.Peak,Color.Gold,.6),24,true);
                g.Restore(saved);
                c.Dot(R(596,14,20,20),A(Color.Black,165));
                c.Mid("×",R(596,14,20,20),Color.White,14,true);
            }
            Publish();
        }
        internal void Notice(long ms)
        {
            double enter=app.prefs.Motion?1-Math.Pow(1-Math.Clamp(ms/240d,0,1),3):1;
            Location=new(area.Right-Width-10,area.Bottom-(int)((Height+10)*enter));
            var key=(app.localTitle,app.skin.Id,app.skin.Blur);
            if(Visible && lastCover==app.albumArt && lastTitle==key) return;
            lastCover=app.albumArt; lastTitle=key;
            using(var g=Graphics.FromImage(surface))
            {
                var s=app.skin;
                g.Clear(s.Panel);
                var c=new Canvas(g,s,app.fonts,scale,null,null,null);
                c.Header(R(0,0,286,19));
                if(app.prefs.Icon) Brand.Icon(c,R(8,2,16,16));
                Brand.Mark(c,app.prefs.Icon?30:9,14,9,s.Tab);
                c.Image(app.albumArt??s.Cover,R(8,25,48,48));
                c.Text(app.localTitle,R(64,26,213,22),s.Ink,14,true);
                c.Text(app.localArtist,R(64,49,213,18),s.Subtle,12);
                c.Frame(R(0,0,286,80),s.Edge);
            }
            Publish();
        }

        [DllImport("user32.dll")] private static extern bool UpdateLayeredWindow(nint hwnd,nint screen,
            ref Point at,ref Size size,nint dc,ref Point origin,uint key,ref uint blend,uint flags);
        [DllImport("gdi32.dll")] private static extern nint CreateCompatibleDC(nint dc);
        [DllImport("gdi32.dll")] private static extern bool DeleteDC(nint dc);
        [DllImport("gdi32.dll")] private static extern nint SelectObject(nint dc,nint obj);
        [DllImport("gdi32.dll")] private static extern bool DeleteObject(nint obj);
        private void Publish()
        {
            nint bitmap=surface.GetHbitmap(Color.FromArgb(0));
            nint dc=CreateCompatibleDC(0), old=SelectObject(dc,bitmap);
            try
            {
                Point at=Location, origin=Point.Empty;
                Size size=surface.Size;
                uint blend=0x01ff0000;
                bool drawn=UpdateLayeredWindow(Handle,0,ref at,ref size,dc,ref origin,0,ref blend,2);
                if(app.testing && !drawn) throw new InvalidOperationException("Layered window");
                if(drawn && !Visible && !app.testing) Show();
            }
            finally { SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc); }
        }
        protected override void Dispose(bool disposing)
        {
            if(disposing) surface.Dispose();
            base.Dispose(disposing);
        }
    }
}
