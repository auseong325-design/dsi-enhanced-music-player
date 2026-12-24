using System.Drawing.Drawing2D;
using DsiMusic.Wifi;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private bool Classic => LibraryLayout && skin.Id == "itunes" && page == Sheet.Music;
    private bool flow = true;
    private float ShelfHeight => flow ? Math.Clamp(work.Height * .53f, 214, 370) : 0;
    private RectangleF ClassicTable => R(work.X, work.Y + ShelfHeight + 22, work.Width, work.Height - ShelfHeight - 22);

    private static void Bezel(Canvas c, RectangleF r, float radius, Color a, Color b)
    {
        using var path = Rim(r,radius);
        using var brush = new LinearGradientBrush(r,a,b,90);
        using var border = new Pen(Skin.Hex("848484"),.9f);
        c.G.FillPath(brush,path);
        c.G.DrawPath(border,path);
    }

    private void SilverDeck(Canvas c, string title, string by, string album, string level,
                            bool quiet, bool running, double time, double total)
    {
        c.Grad(deck,Skin.Hex("dcdcdc"),Skin.Hex("a9a9a9"));
        for(float y=deck.Top+1;y<deck.Bottom;y+=2)
            c.Fill(R(deck.X,y,deck.Width,1),A(Color.White,22));
        bool usb = source == Source.Usb;
        panelBox = RectangleF.Empty;
        for (int i=0;i<3;i++)
        {
            string id="transport."+i;
            float x=30+i*40, y=50, r=i==1?19:15;
            bool down=c.Held(id);
            bool disabled=usb && i!=1;
            Bezel(c,R(x-r,y-r,2*r,2*r),r,down?Color.Silver:Color.White,down?Color.White:Skin.Hex("cecece"));
            var ink=disabled ? Color.Gray : c.Over(id) ? skin.Accent : Skin.Hex("393939");
            using var brush=new SolidBrush(ink);
            if(i==1 && running)
                foreach(int dx in new[]{-6,2}) c.Fill(R(x+dx,y-8,4,16),ink);
            else
            {
                float k=i==1?8:5, sign=i==0?-1:1;
                foreach(int offset in i==1 ? new[]{1} : new[]{-4,4})
                    c.G.FillPolygon(brush,new PointF[]{new(x+offset-sign*k*.8f,y-k),
                        new(x+offset+sign*k*.85f,y),new(x+offset-sign*k*.8f,y+k)});
            }
            var action=i==0?Transport.Previous:i==1?Transport.Toggle:Transport.Next;
            if(!disabled) c.Hit(id,i==0?T("이전 곡","Previous"):i==2?T("다음 곡","Next"):
                usb?T("USB 음소거","Mute USB"):running?T("일시 정지","Pause"):T("재생","Play"),
                R(x-r,y-r,2*r,2*r),()=>TransportKey(action));
        }
        var volume=R(164,39,88,22);
        Bezel(c,R(164,48,88,4),2,Color.Gray,Color.WhiteSmoke);
        float vx=164+(float)DisplayVolume*88;
        Bezel(c,R(vx-5,45,10,10),5,Color.White,Color.Gray);
        if(CanVolume) c.Hit("volume",level,volume,()=>{},SliderVolume);
        for(int i=0;i<2;i++)
        {
            float x=i==0?140:261;
            c.Fill(R(x,48,4,5),skin.Subtle);
            using var cone=new SolidBrush(skin.Subtle);
            c.G.FillPolygon(cone,new PointF[]{new(x+2,50),new(x+9,44),new(x+9,56)});
            using var pen=new Pen(skin.Subtle,1.2f);
            if(i==1) for(int j=0;j<2;j++) c.G.DrawArc(pen,x+6-j*3,46-j*3,8+j*6,8+j*6,-53,106);
            else if(quiet) c.Line(x,44,x+12,56,Color.Firebrick,1.6f);
            c.Hit(i==0?"mute":"mode.3",i==0?T("음소거","Mute"):T("음량 높이기","Louder"),
                  R(x-3,40,20,21),i==0?()=>TransportKey(Transport.Mute):()=>TransportKey(Transport.Louder));
        }
        c.Mid(level,R(166,61,84,17),skin.Subtle,10);
        var lcd=R(292,27,width-575,50);
        Bezel(c,In(lcd,-1),7,Skin.Hex("80877c"),Skin.Hex("ffffff"));
        Bezel(c,lcd,6,Skin.Hex("c8caae"),Skin.Hex("f5f6de"));
        c.Line(lcd.X+6,lcd.Y+2,lcd.Right-6,lcd.Y+2,A(Color.Black,27));
        var lcdInk=Skin.Hex("303528");
        if(ShowWords) Words(c,R(lcd.X+6,27,lcd.Width-12,33),time);
        else
        {
            c.Mid(title,R(lcd.X+8,29,lcd.Width-16,17),lcdInk,13,true);
            c.Mid(string.Join("  —  ",new[]{by,album}.Where(v=>v.Length>0)),R(lcd.X+6,45,lcd.Width-12,14),lcdInk,11);
        }
        if(!usb)
        {
            c.Right(ClockLabel(time,total),R(lcd.X+3,59,56,16),lcdInk,10);
            ClockHit(c,R(lcd.X+3,60,56,16));
            c.Text(prefs.Remaining?Duration(total):"−"+Duration(Math.Max(0,total-time)),R(lcd.Right-59,59,55,16),lcdInk,10);
            var track=R(lcd.X+67,60,lcd.Width-134,14);
            Bezel(c,R(track.X,65,track.Width,4),2,Skin.Hex("a4a68d"),Skin.Hex("ecebd2"));
            float x=track.X+(float)DisplayProgress*track.Width;
            using var marker=new SolidBrush(lcdInk);
            c.G.FillPolygon(marker,new PointF[]{new(x-4,67),new(x,63),new(x+4,67),new(x,71)});
            if(CanSeek) c.Hit("seek",T("재생 위치","Seek"),track,()=>{},SliderSeek);
        }
        else
        {
            PeakBar(c,R(lcd.X+12,61,lcd.Width-24,4),audio?.Left??0);
            PeakBar(c,R(lcd.X+12,68,lcd.Width-24,4),audio?.Right??0);
        }
        float left=width-266;
        for(int i=0;i<3;i++)
        {
            var r=R(left+i*26,39,26,19);
            bool active=i==(flow?2:0);
            Bezel(c,r,2,active?Color.DimGray:Color.White,active?Color.Gray:Color.Silver);
            var ink=active?Color.White:Color.FromArgb(60,60,60);
            if(i==0) for(int j=0;j<3;j++) c.Fill(R(r.X+6,44+3*j,14,1.5f),ink);
            if(i==1) {c.Frame(R(r.X+6,43,6,11),ink); c.Frame(R(r.X+14,43,6,11),ink);}
            if(i==2) for(int j=-1;j<=1;j++) c.Fill(R(r.X+10+j*6,43+Math.Abs(j)*2,5,11-Math.Abs(j)*4),ink);
            bool selectFlow=i==2;
            c.Hit(i==1?"layout":i==0?"view.list":"view.flow",i==1?T("DS형 보기","DS view"):
                  i==0?T("곡 목록","Song list"):"Cover Flow",r,i==1?ToggleLayout:()=>{flow=selectFlow;LayoutDesk();});
        }
        c.Mid(T("보기","View"),R(left,59,78,18),skin.Subtle,11);
        var q=R(width-175,37,158,22);
        Bezel(c,q,11,Color.WhiteSmoke,Color.White);
        using var glass=new Pen(skin.Subtle,1.5f);
        c.G.DrawEllipse(glass,q.X+8,43,8,8);
        c.Line(q.X+15,50,q.X+19,54,skin.Subtle,2);
        c.Text(MusicFilter,R(q.X+25,37,109,22),skin.Ink,12);
        c.Hit("search",T("음악 검색","Search"),q,SearchMusic);
        if(MusicFilter.Length>0)
        {
            var clear=R(q.Right-22,37,22,22);
            c.Mid("×",clear,skin.Subtle,14,true);
            c.Hit("clear.filter",T("검색 해제","Clear search"),clear,ClearSearch);
        }
        c.Mid(T("검색","Search"),R(q.X,59,q.Width,18),skin.Subtle,11);
        c.Line(1,83,width-1,83,Color.Gray);
    }

    private void DrawClassic(Canvas c)
    {
        c.Grad(R(0,0,width,24),Skin.Hex("efefef"),Skin.Hex("dcdcdc"));
        float mark=(width-(prefs.Icon?19:0)-Brand.Width(10))/2;
        if(prefs.Icon) Brand.Icon(c,R(mark,4,16,16));
        Brand.Mark(c,mark+(prefs.Icon?22:0),17,10,skin.Ink);
        for(int i=0;i<3;i++)
        {
            var r=R(10+20*i,6,13,13);
            string key=new[]{"x","_","[]"}[i];
            var col=Skin.Hex(new[]{"ed5448","f8b628","63c647"}[i]);
            Bezel(c,r,6.5f,Mix(col,Color.Black,.17),Mix(col,Color.White,.32));
            c.Dot(R(r.X+3,7,7,4),A(Color.White,165));
            c.Dot(R(r.X+4,15,5,2),A(Color.White,110));
            if(c.Over(key)) c.Mid(new[]{"×","−","+"}[i],r,skin.Ink,10,true);
            c.Hit(key,new[]{T("닫기","Close"),T("최소화","Minimize"),T("최대화","Maximize")}[i],In(r,-2),
                  i==0?Close:i==1?()=>WindowState=FormWindowState.Minimized:MaximizeRestore);
        }
        void Link(string key,string label,float x,float w,Action go)
        {
            var r=R(x,3,w,19);
            c.Mid(label,r,c.Over(key)?skin.Accent:skin.Subtle,11);
            c.Hit(key,label,r,go);
        }
        Link("mini",T("미니","Mini"),width-232,50,Mini);
        Link("scale",T("배율","Scale"),width-182,48,ChooseScale);
        Link("lang",T("English","한국어"),width-134,61,()=>{prefs.English=!prefs.English;Remember();ShowFiles();});
        PlayerMenu(c,R(width-73,3,65,19),1);
        DrawDeck(c);
        DrawSources(c);
        if(flow) DrawSleeves(c);
        else if(wanted.Length>0) ClearSleeves();
        var table=ClassicTable;
        var header=R(table.X,table.Y-22,table.Width,22);
        c.Grad(header,Color.White,Color.Silver);
        c.Frame(header,Color.DarkGray);
        DrawTrackHeader(c,header);
        c.Fill(table,Color.White);
        if(fileList.Items.Count==0)
        {
            string prompt=MusicFilter.Length>0?T("검색 결과 없음 · 검색 해제","No matches · Clear search"):
                T("곡이나 폴더를 여기에 끌어 놓으세요","Drop music or a folder here");
            c.Mid(prompt,table,skin.Subtle,14);
            c.Hit("empty",prompt,table,MusicFilter.Length>0?ClearSearch:PickFiles);
        }
        c.Grad(R(0,height-31,width,31),Skin.Hex("dfdfdf"),Skin.Hex("aaa9aa"));
        c.Line(0,height-31,width,height-31,Color.Gray);
        void Button(string id,string text,float x,float w,Action go,bool on=false)
        {
            var r=R(x,height-26,w,21);
            Bezel(c,r,4,on||c.Held(id)?Color.Gray:Color.WhiteSmoke,Color.Silver);
            c.Mid(text,r,c.Over(id)?skin.Accent:skin.Ink,11,true);
            c.Hit(id,text,r,go);
        }
        Button("add",T("+ 파일","+ Files"),8,58,PickFiles);
        Button("import.folder",T("+ 폴더","+ Folder"),69,66,ImportFolder);
        bool usb=source==Source.Usb;
        Button("mode.1",usb?T("중지","Stop"):T("셔플","Shuffle"),140,58,
               ()=>{if(usb) StopUsb(); else TransportKey(Transport.Shuffle);},!usb&&(source==Source.Wifi?remote.Shuffle:shuffle));
        int mode=source==Source.Wifi?remote.Repeat:repeat;
        Button("mode.0",usb?T("설정","Setup"):mode==2?T("한 곡","One"):T("반복","Repeat"),201,60,
               ()=>{if(usb) DevicePage(true); else TransportKey(Transport.Repeat);},!usb&&mode>0);
        int count=fileList.Items.Count;
        string info=remote.Busy || remote.Pending>0 ? TransferLabel() : messageUntil>0?status:
            T($"{count:N0}곡",$"{count:N0} songs");
        c.Mid(info,R(268,height-29,width-536,28),skin.Ink,12);
        Button("remove",T("빼기","Remove"),width-261,63,RemoveSelected);
        Button("music.send",T("보내기에 추가","Add to Send"),width-195,98,()=>QueueForSend(Selected().Select(r=>r.Path)));
        if(remote.Busy || remote.Pending>0) Button("cancel.all",T("취소","Cancel"),width-94,86,link.Cancel);
        else if(remote.Connected && Idle) Button("selection.send",T("바로 전송","Send now"),width-94,86,SendSelection);
        else Button("go.pair",T("기기 연결","Connect"),width-94,86,()=>DevicePage(false));
        c.Frame(R(0,0,width,height),Color.Gray);
    }

    private void DrawSources(Canvas c)
    {
        float y=work.Top, w=work.X-1;
        c.Fill(R(1,y,w,work.Height),Skin.Hex("dce4ee"));
        float row=Math.Clamp((work.Height-159)/12,19,25);
        void Group(string name)
        {
            c.Text(name,R(9,y+1,w-14,20),Skin.Hex("586978"),11,true);
            y+=21;
        }
        void Item(string key,string label,int icon,Action go,bool selected=false)
        {
            var r=R(1,y,w,row);
            if(selected) c.Grad(r,Skin.Hex("7ba4d9"),Skin.Hex("3968aa"));
            else if(c.Over(key)) c.Fill(r,Skin.Hex("c4d4e8"));
            c.Icon(icon,19,y+(row-16)/2,16);
            c.Text(label,R(41,y,w-44,row),selected?Color.White:skin.Ink,12,selected);
            c.Hit(key,label,r,go);
            y+=row;
        }
        Group(T("보관함","LIBRARY"));
        string[] names=prefs.English?["Music","Send","Receive","Convert","Connect","Skins","Drawer"]:
            ["음악","보내기","받기","미디어 변환","기기 연결","테마","서랍"];
        for(int i=0;i<names.Length;i++)
        {
            var dest=(Sheet)i;
            Item("nav."+dest,names[i],dest==Sheet.Drawer?14:i,()=>Go(dest),i==0);
        }
        Group(T("재생 기기","DEVICES"));
        for(int i=0;i<3;i++)
        {
            var input=(Source)i;
            Item("src."+i,new[]{T("이 컴퓨터","This PC"),"DSi   /   Wi-Fi","DSpico   /   USB"}[i],i+6,()=>ChangeSource(input),source==input);
        }
        Group(T("재생 목록","PLAYLISTS"));
        Item("playlist.load",T("목록 불러오기","Open playlist"),2,LoadPlaylist);
        Item("playlist.save",T("목록 저장","Save playlist"),1,SavePlaylist);
        float side=Math.Min(w,work.Bottom-y-21);
        if(side>35)
        {
            var r=R((work.X-side)/2,work.Bottom-side,side,side);
            c.Grad(R(1,r.Y-20,w,20),Color.WhiteSmoke,Color.Silver);
            c.Mid(T("재생 중","Now Playing"),R(1,r.Y-20,w,20),skin.Subtle,11,true);
            c.Fill(R(1,r.Y,w,side),Color.White);
            c.Image(source==Source.Local && albumArt!=null?albumArt:skin.Cover,r);
            c.Hit("go.art",T("테마","Skins"),r,()=>Go(Sheet.Themes));
        }
        c.Line(w,work.Y,w,work.Bottom,Color.Gray);
    }
}
