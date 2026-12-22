using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private enum PodPage { Playing, Home, Songs, Artists, Albums, Tracks }
    private PodPage podPage, podParent;
    private int podRow, podGroup;
    private string podName="";
    private IReadOnlyList<string>? podSongs;
    private string[] podGroups=[], podTracks=[];
    internal bool Browsing => PodLayout && source==Source.Local && podPage!=PodPage.Playing;

    private string GroupName(string path, PodPage kind)
    {
        var (_,artist,album)=TrackInfo(path);
        return kind==PodPage.Albums ? album : artist;
    }

    private void PodIndex()
    {
        if(podSongs==VisibleMusic) return;
        podSongs=VisibleMusic;
        var kind=podPage==PodPage.Tracks?podParent:podPage;
        if(kind is PodPage.Artists or PodPage.Albums)
            podGroups=podSongs.Select(p=>GroupName(p,kind)).Distinct(StringComparer.OrdinalIgnoreCase)
                .OrderBy(s=>s,StringComparer.CurrentCultureIgnoreCase).ToArray();
        if(podPage==PodPage.Tracks)
            podTracks=podSongs.Where(p=>string.Equals(GroupName(p,kind),podName,StringComparison.OrdinalIgnoreCase)).ToArray();
        podRow=Math.Clamp(podRow,0,Math.Max(0,PodCount-1));
    }

    private int PodCount => podPage switch
    {
        PodPage.Home=>5, PodPage.Songs=>VisibleMusic.Count, PodPage.Tracks=>podTracks.Length,
        _=>podGroups.Length
    };

    private void PodScroll(int steps)
    {
        int row=Math.Clamp(podRow+steps,0,Math.Max(0,PodCount-1));
        if(row!=podRow) { podRow=row; Cue("move"); InvalidateDeck(); }
    }

    private void PodShow(PodPage page,int row=0)
    {
        podPage=page;
        podSeek=false;
        podSongs=null;
        podRow=row;
        panelBox=RectangleF.Empty;
        hits.Clear();
        Invalidate();
    }

    private void PodMenu()
    {
        if(source!=Source.Local) { Go(source==Source.Usb?Sheet.Devices:Sheet.Receive); return; }
        switch(podPage)
        {
            case PodPage.Playing: PodShow(PodPage.Home); break;
            case PodPage.Home: PodShow(PodPage.Playing); break;
            case PodPage.Tracks: PodShow(podParent,podGroup); break;
            default: PodShow(PodPage.Home,(int)podPage-(int)PodPage.Songs); break;
        }
    }

    private void PodSelect()
    {
        if(!Browsing) { podSeek=!podSeek && source!=Source.Usb; return; }
        PodIndex();
        if(PodCount==0) { if(music.Count==0) PickFiles(); return; }
        if(podPage==PodPage.Home)
        {
            if(podRow==3) { PodShow(PodPage.Playing); Go(Sheet.Themes); }
            else PodShow(podRow switch {0=>PodPage.Songs,1=>PodPage.Artists,2=>PodPage.Albums,_=>PodPage.Playing});
        }
        else if(podPage is PodPage.Artists or PodPage.Albums)
        {
            podParent=podPage;
            podName=podGroups[podGroup=podRow];
            PodShow(PodPage.Tracks);
        }
        else
        {
            string path=podPage==PodPage.Songs ? VisibleMusic[podRow] : podTracks[podRow];
            PlayLocal(path);
            if(page==Sheet.Music) { fileList.ClearSelected(); SelectPath(path); }
            PodShow(PodPage.Playing);
        }
    }

    private void DrawPodBrowser(Canvas c)
    {
        PodIndex();
        float k=deck.Width/256;
        RectangleF Box(float x,float y,float w,float h)=>R(deck.X+x*k,deck.Y+y*k,w*k,h*k);
        string[] names=[T("노래","Songs"),T("아티스트","Artists"),T("앨범","Albums"),T("테마","Skins"),T("지금 재생 중","Now Playing")];
        string heading=podPage switch { PodPage.Home=>"Wheel",PodPage.Tracks=>podName,_=>names[(int)podPage-2] };
        string unknown=T("알 수 없음","Unknown");
        c.Fill(Box(0,0,256,192),Color.White);
        c.Grad(Box(0,0,256,21),Color.White,Skin.Hex("bac3ce"));
        c.Fill(Box(0,20,256,1),Skin.Hex("7c8493"));
        c.Mid(heading==""?unknown:heading,Box(38,0,180,20),Color.Black,12*k,true);
        if(playing) c.Mid("▶",Box(4,0,24,20),Skin.Hex("2485d6"),11*k);
        c.Right(PodCount==0?"":(podRow+1)+"/"+PodCount,Box(214,0,39,20),skin.Subtle,9*k);
        if(PodCount==0) c.Mid(T("노래가 없습니다","No songs"),Box(0,80,256,23),skin.Subtle,13*k);
        int first=Math.Clamp(podRow-4,0,Math.Max(0,PodCount-8));
        for(int i=first;i<Math.Min(PodCount,first+8);i++)
        {
            float y=22+(i-first)*21;
            bool selected=i==podRow;
            string caption=podPage switch
            {
                PodPage.Home=>names[i], PodPage.Songs=>TrackInfo(VisibleMusic[i]).Title,
                PodPage.Tracks=>TrackInfo(podTracks[i]).Title, _=>podGroups[i]
            };
            if(selected) c.Grad(Box(0,y,252,21),Skin.Hex("59b9fa"),Skin.Hex("0873cd"));
            Color ink=selected?Color.White:Color.Black;
            c.Text(caption==""?unknown:caption,Box(8,y,222,21),ink,12*k,true);
            if(podPage is not (PodPage.Songs or PodPage.Tracks))
                c.Mid(">",Box(232,y,16,21),ink,14*k,true);
        }
        if(PodCount>8)
        {
            float thumb=Math.Max(9,168f*8/PodCount);
            c.Fill(Box(251,22,5,168),Skin.Hex("dce3ea"));
            c.Fill(Box(251,22+(168-thumb)*first/(PodCount-8),5,thumb),Skin.Hex("7996b9"));
        }
    }
}
