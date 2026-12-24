using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private sealed class DialogKey(StudioForm desk) : Button
    {
        protected override void OnPaint(PaintEventArgs e)
        {
            var c=new Canvas(e.Graphics,desk.skin,desk.fonts,desk.zoom,null,
                Capture?"button":null,Focused?"button":null);
            var box=R(0,0,Width/desk.zoom,Height/desk.zoom);
            c.Fill(box,desk.skin.Panel);
            c.Key("button",Text,box,PerformClick,DialogResult==DialogResult.OK);
        }
    }

    // Keep the EDIT window for Korean composition, clipboard and accessibility.
    // Its native caret and candidate window stay visible during composition.
    private sealed class Query(StudioForm desk,string hint) : TextBox
    {
        private bool composing;
        private float left;
        private int anchor;
        private int Position(int x)=>desk.fonts.Fit(Text,12,false,x/desk.zoom-left);
        protected override void OnMouseDown(MouseEventArgs e)
        {
            base.OnMouseDown(e);
            if(e.Button==MouseButtons.Left && e.Clicks==1 && !composing)
            {
                anchor=Position(e.X);
                Select(anchor,0);
                Invalidate();
            }
        }
        protected override void OnMouseMove(MouseEventArgs e)
        {
            base.OnMouseMove(e);
            if(e.Button!=MouseButtons.Left || composing) return;
            int end=Position(e.X);
            Select(Math.Min(end,anchor),Math.Abs(end-anchor));
            Invalidate();
        }
        protected override void WndProc(ref Message m)
        {
            if(m.Msg==0x10d) composing=true;
            base.WndProc(ref m);
            if(m.Msg==0x10e) { composing=false; Invalidate(); }
            if(m.Msg!=0xf || composing || !IsHandleCreated) return;
            using var g=CreateGraphics();
            var c=new Canvas(g,desk.skin,desk.fonts,desk.zoom,null,null,null);
            var box=R(0,0,Width/desk.zoom,Height/desk.zoom);
            var s=desk.skin;
            c.Fill(box,s.Panel);
            if(TextLength==0) { left=0; c.Text(hint,box,s.Subtle,12); return; }
            float start=desk.fonts.Measure(Text[..SelectionStart],12,false);
            float w=desk.fonts.Measure(SelectedText,12,false);
            left=Math.Min(0,box.Width-start-3);
            if(w>0) c.Fill(R(left+start,0,w,box.Height),Mix(s.Accent,s.Panel,.62));
            c.Text(Text,R(left,0,desk.fonts.Measure(Text,12,false)+2,box.Height),s.Ink,12);
            if(Focused && w==0) c.Fill(R(left+start,2,1,box.Height-4),s.Ink);
        }
        protected override void OnKeyUp(KeyEventArgs e) { base.OnKeyUp(e); Invalidate(); }
        protected override void OnMouseUp(MouseEventArgs e) { base.OnMouseUp(e); Invalidate(); }
    }

    // Tests answer without a window.
    internal Func<string,bool>? Answer;
    private bool ShowNotice(string message,bool confirm)
    {
        if(testing && Answer!=null) return Answer(message);
        float k=zoom;
        var lines=new List<string>();
        foreach(var paragraph in message.Replace("\r","").Split('\n'))
        {
            string rest=paragraph;
            do
            {
                int n=fonts.Fit(rest,12,false,430);
                lines.Add(rest[..n]);
                rest=rest[n..];
            } while(rest.Length>0);
        }
        int visible=Math.Min(14,lines.Count),height=visible*20+96,top=0;
        using var dialog=new Form { Text=Text,AccessibleName=message,FormBorderStyle=FormBorderStyle.None,
            StartPosition=FormStartPosition.CenterParent,ShowInTaskbar=false,AutoScaleMode=AutoScaleMode.None,
            ClientSize=new Size((int)(470*k),(int)(height*k)),BackColor=skin.Panel,KeyPreview=true };
        DialogKey Add(string label,int x,DialogResult result)
        {
            var key=new DialogKey(this){Text=label,DialogResult=result,
                Bounds=Rectangle.Round(R(x*k,(height-40)*k,96*k,28*k))};
            dialog.Controls.Add(key);
            return key;
        }
        var close=Add(confirm?T("아니요","No"):T("확인","OK"),360,DialogResult.Cancel);
        dialog.CancelButton=close;
        dialog.AcceptButton=close;
        if(confirm) Add(T("예","Yes"),256,DialogResult.OK);
        void Scroll(int direction)
        {
            top=Math.Clamp(top+direction,0,lines.Count-visible);
            dialog.Invalidate();
        }
        if(lines.Count>visible)
        {
            Add("▲",12,DialogResult.None).Click+=(_,_)=>Scroll(-visible);
            Add("▼",112,DialogResult.None).Click+=(_,_)=>Scroll(visible);
            dialog.MouseWheel+=(_,e)=>Scroll(-Math.Sign(e.Delta)*3);
        }
        dialog.KeyDown+=(_,e)=>
        {
            if(e.Control && e.KeyCode==Keys.C && message.Length>0) Clipboard.SetText(message);
            if(e.KeyCode==Keys.PageDown) Scroll(visible);
            if(e.KeyCode==Keys.PageUp) Scroll(-visible);
        };
        dialog.Paint+=(_,e)=>
        {
            var c=new Canvas(e.Graphics,skin,fonts,k,null,null,null);
            c.Frame(R(0,0,470,height),skin.Edge);
            c.Sprite("top_now",R(1,1,468,28),R(1,0,207,16));
            c.Text(Text,R(12,1,440,28),skin.Bar,14,true);
            for(int i=0;i<visible;i++) c.Text(lines[top+i],R(16,38+20*i,438,20),skin.Ink,12);
        };
        return dialog.ShowDialog(this)==DialogResult.OK;
    }

    private sealed class SearchBox : Form
    {
        public event Action<string>? Changed;
        public SearchBox(string title,string hint,string ok,string cancel,string text,StudioForm desk)
        {
            Text=title;
            var s=desk.skin;
            float k=desk.zoom;
            FormBorderStyle=FormBorderStyle.None;
            StartPosition=FormStartPosition.CenterParent;
            ShowInTaskbar=false;
            AutoScaleMode=AutoScaleMode.None;
            BackColor=s.Panel;
            Rectangle Place(int x,int y,int w,int h)=>Rectangle.Round(R(x*k,y*k,w*k,h*k));
            ClientSize=Place(0,0,420,116).Size;
            var input=new Query(desk,hint) { Text=text,Bounds=Place(16,43,388,23),MaxLength=200,
                Font=desk.fonts.Get(12*k),AccessibleName=title,BorderStyle=BorderStyle.None,
                AutoSize=false,ForeColor=s.Ink,BackColor=s.Panel };
            var accept=new DialogKey(desk){Text=ok,DialogResult=DialogResult.OK,Bounds=Place(220,78,90,28)};
            var close=new DialogKey(desk){Text=cancel,DialogResult=DialogResult.Cancel,Bounds=Place(316,78,90,28)};
            Controls.AddRange([input,accept,close]);
            AcceptButton=accept;
            CancelButton=close;
            Paint+=(_,e)=>
            {
                var c=new Canvas(e.Graphics,s,desk.fonts,k,null,null,null);
                c.Frame(R(0,0,420,116),s.Edge);
                c.Sprite("top_now",R(1,1,418,28),R(1,0,207,16));
                c.Text(title,R(12,1,398,28),s.Bar,14,true);
                c.Frame(R(12,39,396,31),s.Edge);
            };
            input.TextChanged+=(_,_)=>Changed?.Invoke(input.Text);
            Shown+=(_,_)=> { input.Focus(); input.SelectAll(); };
        }
    }
}
