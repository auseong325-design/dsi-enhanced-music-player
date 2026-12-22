using System.Drawing.Drawing2D;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    // Album order follows the visible, sorted track list. The player owns
    // its own artwork. The shelf keeps only the seven visible thumbnails.
    private readonly Dictionary<string,Bitmap?> sleeves = new(StringComparer.OrdinalIgnoreCase);
    private CancellationTokenSource? sleeveJob;
    private string[] wanted = [];
    private IReadOnlyList<string>? indexedSongs;
    private readonly List<int> albums = [];
    private int[] albumForRow = [];
    private void ClearSleeves()
    {
        sleeveJob?.Cancel();
        sleeveJob = null;
        wanted = [];
        foreach(var art in sleeves.Values) art?.Dispose();
        sleeves.Clear();
        indexedSongs = null;
    }

    private async void RequestSleeves(string[] paths)
    {
        if(paths.SequenceEqual(wanted)) return;
        bool sharp = !prefs.Blur;
        wanted = paths;
        sleeveJob?.Cancel();
        foreach(string key in sleeves.Keys.Except(paths,StringComparer.OrdinalIgnoreCase).ToArray())
        {
            sleeves[key]?.Dispose();
            sleeves.Remove(key);
        }
        using var job = sleeveJob = new CancellationTokenSource();
        try
        {
            foreach(string path in paths)
            {
                if(sleeves.ContainsKey(path)) continue;
                var thumb = await Task.Run(() =>
                {
                    string title="", artist="", album="";
                    var part=FileTags.Read(path,ref title,ref artist,ref album);
                    return AlbumCover.Load(path,part,job.Token,sharp);
                },job.Token);
                if(closing || IsDisposed || job!=sleeveJob) { thumb?.Dispose(); return; }
                sleeves[path]=thumb;
                if(Classic && flow) Invalidate(Rect(work));
            }
        }
        catch(OperationCanceledException) when(job.IsCancellationRequested) {}
        finally { if(sleeveJob==job) sleeveJob=null; }
    }

    private int CurrentAlbum()
    {
        var songs=VisibleMusic;
        if(indexedSongs!=songs)
        {
            albums.Clear();
            var seen=new Dictionary<(string,string),int>();
            albumForRow=new int[songs.Count];
            for(int i=0;i<songs.Count;i++)
            {
                var (_,artist,record)=TrackInfo(songs[i]);
                var key=(artist,record.Length==0?songs[i]:record);
                if(!seen.TryGetValue(key,out int index))
                {
                    seen[key]=index=albums.Count;
                    albums.Add(i);
                }
                albumForRow[i]=index;
            }
            indexedSongs=songs;
        }
        int row=fileList.SelectedIndex;
        if(row<0 && currentSong!=null) row=Array.IndexOf(visibleMusic!,currentSong);
        return row>=0 && row<albumForRow.Length?albumForRow[row]:0;
    }

    private void SelectAlbum(int index)
    {
        if(!Classic || !flow || index<0 || index>=albums.Count || albums[index]>=fileList.Items.Count) return;
        fileList.ClearSelected();
        fileList.SelectedIndex=albums[index];
        fileList.TopIndex=albums[index];
        Invalidate();
    }

    private void DrawSleeves(Canvas c)
    {
        var box=R(work.X,work.Y,work.Width,ShelfHeight);
        c.Fill(box,Color.Black);
        float cx=box.X+box.Width/2, side=box.Height*.69f, y=box.Y+10;
        int current=CurrentAlbum();
        var paths=new List<string>();
        for(int i=0;i<7;i++)
        {
            int at=current+(i%2==0?1:-1)*((i+1)/2);
            if(at>=0 && at<albums.Count) paths.Add(VisibleMusic[albums[at]]);
        }
        RequestSleeves(paths.ToArray());
        var state=c.G.Save();
        c.G.SetClip(box,CombineMode.Intersect);
        string line=T("파일 또는 폴더 추가","Add files or a folder");
        for(int distance=3;distance>=0;distance--)
        for(int sign=-1;sign<=1;sign+=2)
        {
            if(distance==0 && sign==1) break;
            int index=current+distance*sign;
            if(index<0 || index>=albums.Count) continue;
            string path=VisibleMusic[albums[index]];
            var (title,artist,record)=TrackInfo(path);
            string name=string.Join("   —   ",new[]{artist,record.Length>0?record:title}.Where(s=>s.Length>0));
            float w=distance==0?side:side*.56f;
            float x=cx-w/2;
            if(distance!=0) x+=sign*(side*.81f+(distance-1)*Math.Min(side*.27f,(box.Width/2-side)/2));
            float top=y+(distance==0?0:side*.08f);
            float h=distance==0?side:side*.84f;
            float incline=distance==0?0:sign*side*.095f;
            var image=sleeves.GetValueOrDefault(path)??skin.Cover;
            float crop=Math.Min(image.Width,image.Height);
            var src=R((image.Width-crop)/2,(image.Height-crop)/2,crop,crop);
            // Mirror around the lower edge, then fade into the black stage.
            void Paint(bool mirror)
            {
                float ay=top+(mirror?2*h:0);
                float by=top+h;
                c.G.DrawImage(image,new PointF[]{new(x,ay+incline/2),new(x+w,ay-incline/2),new(x,by+incline/2)},src,GraphicsUnit.Pixel);
            }
            c.G.InterpolationMode = c.Filter;
            Paint(true);
            c.Grad(R(x-1,top+h-Math.Abs(incline)/2,w+2,h*.4f),A(Color.Black,155),Color.Black);
            c.Fill(R(x-1,top+h*1.32f,w+2,h),Color.Black);
            Paint(false);
            using var rim=new Pen(A(Color.White,distance==0?115:72),.85f);
            c.G.DrawPolygon(rim,new PointF[]{new(x,top+incline/2),new(x+w,top-incline/2),
                new(x+w,top+h-incline/2),new(x,top+h+incline/2)});
            if(distance>0)
            {
                using var shade=new SolidBrush(A(Color.Black,Math.Min(175,distance*43)));
                c.G.FillPolygon(shade,new PointF[]{new(x,top+incline/2),new(x+w,top-incline/2),
                    new(x+w,top+h-incline/2),new(x,top+h+incline/2)});
            }
            else line=name;
            int target=index;
            c.Hit("album."+distance+"."+sign,name,R(x,top,w,h),()=>
            {
                if(target==current) { if(fileList.SelectedIndex<0) SelectAlbum(target); OpenSelected(); }
                else SelectAlbum(target);
            },focusInk:Color.White);
        }
        if(albums.Count==0)
        {
            var placeholder=R(cx-side/2,y,side,side);
            c.Image(skin.Cover,placeholder);
            c.Hit("album.empty",line,placeholder,PickFiles);
        }
        c.G.Restore(state);
        c.Mid(line,R(box.X+12,box.Bottom-50,box.Width-24,23),Color.White,13,true);
        float l=box.X+box.Width*.1f, wbar=box.Width*.8f;
        var track=R(l,box.Bottom-20,wbar,11);
        Bezel(c,track,5,Skin.Hex("161616"),Skin.Hex("383838"));
        float thumb=Math.Clamp(wbar/Math.Max(1,albums.Count),32,wbar*.26f);
        float offset=albums.Count<=1?.5f:(float)current/(albums.Count-1);
        Bezel(c,R(l+offset*(wbar-thumb),track.Y,thumb,11),5,Color.LightGray,Color.DimGray);
        if(albums.Count>1) c.Hit("albums",T("앨범 넘기기","Browse albums"),In(track,-4),()=>{},
             ratio=>SelectAlbum((int)Math.Round(ratio*(albums.Count-1))),focusInk:Color.White);
    }
}
