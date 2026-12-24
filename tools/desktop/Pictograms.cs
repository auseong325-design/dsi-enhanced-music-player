namespace DsiMusic.Desktop;

internal sealed partial class Skin
{
    // 16-dot toolbar originals. The same cache and lifetime as the DPAK sprites.
    internal Bitmap Pictogram(int id, bool? tile = null)
    {
        string key=(tile switch { true=>"selected",false=>"hover",null=>"pic" })+id;
        if(art.TryGetValue(key,out var cached)) return cached;
        // The selected key can be much darker than the rest of a light skin.
        // Sample only the icon well, excluding the rim and the lower indicator.
        bool dark=Dark;
        if(tile is bool selected)
        {
            var face=Navigation(selected);
            int light=0;
            for(int y=2;y<=4;y++)
                for(int x=3;x<=5;x++)
                {
                    var p=face.GetPixel(face.Width*x/8,face.Height*y/8);
                    light+=299*p.R+587*p.G+114*p.B;
                }
            dark=light<165*9000;
        }
        int scale = Blur || Id=="arcade" ? 1 : 4;
        var bmp=new Bitmap(16*scale,16*scale);
        using var g=Graphics.FromImage(bmp);
        if (scale > 1)
        {
            g.ScaleTransform(scale,scale);
            g.SmoothingMode=System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
        }
        var outline=Blend(Color.FromArgb(22,31,54),Accent,.16);
        var edge=dark?Blend(Color.White,Accent,tile.HasValue?.04:.22):outline;
        var blue=Blend(Color.DeepSkyBlue,Accent,.42);
        var gold=Blend(Color.Orange,Accent,.18);
        var paper=Blend(Color.White,Accent,.09);
        var green=Blend(Color.LimeGreen,Accent,.16);
        void Box(int x,int y,int w,int h,Color c,bool round=false)
        {
            using var b=new SolidBrush(c);
            if(round) g.FillEllipse(b,x,y,w,h);
            else g.FillRectangle(b,x,y,w,h);
        }
        void Tile(int x,int y,int w,int h,Color c,bool round=false)
        {
            Box(x,y,w,h,edge,round);
            Box(x+1,y+1,w-2,h-2,c,round);
            Box(x+1,y+1,w-2,(h-2)/2,Blend(c,Color.White,.48),round);
        }
        switch(id)
        {
            case 0:
                // A beamed pair of eighth notes with a stepped top edge.
                var note=dark ? tile.HasValue ? Color.FromArgb(255,223,117) : gold : blue;
                for(int i=0;i<11;i++)
                {
                    int top=3-i/4;
                    Box(4+i,top,1,5,edge);
                    Box(4+i,top+1,1,3,note);
                }
                Box(4,4,3,9,edge); Box(12,2,3,9,edge);
                Tile(0,10,7,6,note,true); Tile(8,8,7,6,note,true);
                Box(5,4,1,9,note); Box(13,2,1,9,note);
                break;
            case 1: case 2: case 13:
                Tile(0,3,8,6,gold); Tile(0,5,16,10,gold);
                Box(2,6,12,4,paper); Tile(1,8,15,7,gold); Box(2,8,13,1,outline);
                if(id==13) break;
                int sign=id==1?-1:1;
                int y=id==1?6:4;
                Box(8,2,5,9,edge);
                for(int i=0;i<6;i++) Box(5+i,y+i*sign,11-2*i,1,edge);
                var arrow=id==1?green:blue;
                Box(9,3,3,7,arrow);
                for(int i=0;i<4;i++) Box(7+i,y+i*sign,7-2*i,1,arrow);
                break;
            case 3:
                Tile(0,1,16,14,outline); Box(1,2,14,12,outline); Tile(3,2,10,12,blue);
                for(int i=0;i<4;i++)
                {
                    Box(1,3+i*3,1,2,paper); Box(14,3+i*3,1,2,paper);
                    Box(6+i,5+i,1,7-i*2,paper);
                }
                break;
            case 4: case 7:
                Box(1,0,14,8,edge); Box(0,8,16,8,edge);
                Box(2,1,12,6,paper); Box(1,9,14,6,paper);
                Box(3,1,10,6,outline); Box(3,9,10,6,outline);
                Box(4,2,8,4,blue); Box(4,10,8,4,green);
                Box(2,7,12,2,outline);
                Box(12,10,1,1,Accent);
                break;
            case 5:
                Tile(0,1,16,14,Color.BurlyWood,true);
                Box(2,7,4,4,outline,true); Box(3,8,2,2,paper,true);
                Box(4,4,3,2,Color.Crimson); Box(8,3,3,3,blue);
                Box(11,7,3,3,green); Box(7,10,3,3,Color.Gold);
                break;
            case 6:
                Tile(0,1,16,11,paper); Box(1,2,14,9,outline); Box(2,3,12,7,blue); Box(2,3,12,3,Blend(blue,paper,.45));
                Box(6,12,4,2,edge); Tile(3,13,10,3,paper);
                break;
            case 8:
                Tile(4,0,8,8,paper); Box(6,2,1,2,outline); Box(9,2,1,2,outline);
                Tile(2,5,12,8,blue); Box(6,13,4,3,edge);
                break;
            case 9: case 10:
                Tile(2,0,11,15,paper);
                for(int i=3;i<10;i+=3) Box(4,i,6,1,blue);
                Tile(6,6,10,10,id==9?green:Color.Firebrick,true);
                Box(8,10,6,2,paper);
                if(id==9) Box(10,8,2,6,paper);
                break;
            case 11:
                Tile(1,1,14,14,blue);
                Box(4,2,8,5,outline); Box(5,2,6,4,paper);
                Box(9,2,1,4,outline); Box(3,8,10,6,outline); Box(4,9,8,5,paper);
                Box(5,10,6,1,Accent);
                break;
            case 14:
                // A chest of two drawers.
                Tile(1,0,14,15,Color.BurlyWood); Box(2,7,12,1,edge); Box(2,8,12,3,Blend(Color.BurlyWood,Color.White,.48));
                Box(6,3,4,2,outline); Box(6,11,4,2,outline);
                Box(2,15,2,1,edge); Box(12,15,2,1,edge);
                break;
            case 15:
                Tile(2,0,12,16,paper);
                for(int i=3;i<12;i+=3) Box(4,i,8,1,blue);
                Box(4,12,5,1,blue);
                break;
            case 16:
                Box(1,1,14,10,edge); Box(1,11,10,4,edge);
                for(int i=0;i<4;i++) Box(11,11+i,4-i,1,edge);
                Box(2,2,12,8,Color.FromArgb(255,232,120)); Box(2,10,8,4,Color.FromArgb(255,232,120));
                Box(11,11,2,1,paper); Box(11,12,1,1,paper);
                Box(4,5,8,1,outline); Box(4,8,5,1,outline);
                break;
            case 17:
                Tile(0,2,14,14,paper); Box(2,11,10,3,green); Box(3,5,3,3,Color.Gold,true);
                for(int i=0;i<9;i++) Box(6+i,9-i,2,2,i==0?outline:edge);
                for(int i=1;i<8;i++) Box(7+i,8-i,1,2,gold);
                break;
            case 18:
                Tile(2,0,12,16,blue); Box(4,1,1,14,outline);
                Tile(6,2,7,7,paper); Box(8,3,3,3,Color.Gold,true); Box(7,7,5,1,green);
                Box(6,11,7,1,paper); Box(6,13,5,1,paper);
                break;
            case 19:
                Tile(5,0,11,11,paper); Tile(3,2,11,11,paper); Tile(0,4,12,12,paper);
                for(int i=0;i<4;i++) Box(4+i,7+i,1,7-2*i,blue);
                break;
            case 20:
                Tile(5,0,6,10,gold,true); Box(6,3,4,1,edge); Box(6,5,4,1,edge);
                Box(3,6,1,4,edge); Box(12,6,1,4,edge); Box(4,10,1,1,edge); Box(11,10,1,1,edge); Box(5,11,6,1,edge);
                Box(7,12,2,3,edge); Box(4,15,8,1,edge);
                break;
            case 21:
                Box(4,1,8,3,edge); Box(5,2,6,2,paper); Tile(0,3,16,12,blue);
                Tile(4,4,8,9,paper,true); Box(6,6,4,5,outline,true); Box(7,7,1,1,paper); Box(13,5,1,2,Color.Gold);
                break;
            case 22:
                Tile(2,0,12,16,paper); Box(9,1,4,4,outline); Box(10,1,3,3,blue);
                Box(4,8,8,1,outline); Box(4,11,8,1,outline);
                break;
            case 23:
                Tile(0,2,16,12,blue); Box(2,4,12,6,paper); Box(3,5,10,1,Color.Crimson);
                Box(4,7,3,3,outline,true); Box(9,7,3,3,outline,true); Box(5,8,1,1,paper); Box(10,8,1,1,paper);
                Box(4,11,8,2,outline);
                break;
            case 24:
                Tile(5,0,6,6,gold,true); Box(6,5,4,4,edge); Box(7,5,2,4,gold);
                Tile(1,8,14,5,Color.Crimson); Box(3,14,10,1,edge);
                break;
            case 25:
                Box(6,0,4,2,edge); Tile(1,1,14,4,blue);
                Box(2,5,12,11,edge); Box(3,5,10,10,paper);
                for(int i=5;i<12;i+=3) Box(i,6,1,8,outline);
                break;
            default:
                Tile(1,1,14,14,green,true); Tile(4,4,8,8,paper,true);
                Box(10,0,5,6,Panel); Box(10,4,6,3,edge);
                break;
        }
        if(tile.HasValue && dark)
        {
            // A one-dot cast shadow separates the pale rim from glass highlights.
            g.Flush();
            for(int y=bmp.Height-1;y>=scale;y--)
                for(int x=bmp.Width-1;x>=scale;x--)
                    if(bmp.GetPixel(x,y).A==0 && bmp.GetPixel(x-scale,y-scale).A!=0)
                        bmp.SetPixel(x,y,outline);
        }
        return art[key]=bmp;
    }
}
