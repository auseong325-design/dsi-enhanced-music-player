#include "picture.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static int calls, stop;
static void pump(void)
{
    if (++calls==stop) view_set_cancelled(true);
}
static int matches(uint16_t c, unsigned rgb)
{
    for (int k=0;k<3;++k)
        if (abs((int)((c>>(5*k))&31) - (int)((rgb>>k)&1)*31)>6) return 0;
    return !!(c & 0x8000);
}

// Display probe: the viewer mirrors horizontally, then turns clockwise.
static uint16_t shown(const picture_t *p, unsigned X, unsigned Y)
{
    unsigned sw=p->pixels.w, sh=p->pixels.h;
    // A clockwise turn maps source (x,y) to (sh-1-y,x); undo the turns last first.
    for (unsigned t=p->turn&3; t>0; t--)
    {
        unsigned cw=(t&1) ? sh : sw, x=Y;
        Y=cw-1-X;
        X=x;
    }
    if (p->mirror) X=sw-1-X;
    return p->pixels.px[Y*sw+X];
}
// Quadrant colours as RGB bit masks (1 red, 2 green, 4 blue), probed one
// eighth in from each corner of the displayed picture.
static bool quads(const picture_t *p, bool oriented, const unsigned want[4])
{
    unsigned w=p->pixels.w, h=p->pixels.h;
    if (oriented && (p->turn&1)) { w=p->pixels.h; h=p->pixels.w; }
    for (int q=0;q<4;q++)
    {
        unsigned x=(q&1) ? w-1-w/8 : w/8;
        unsigned y=(q&2) ? h-1-h/8 : h/8;
        uint16_t c=oriented ? shown(p,x,y) : p->pixels.px[y*w+x];
        if (!matches(c,want[q])) return false;
    }
    return true;
}
static const unsigned colours[4]={1,2,4,3};
static bool grey(const picture_t *p)
{
    static const unsigned level[4]={76,149,29,225};
    unsigned w=p->pixels.w, h=p->pixels.h;
    for (int q=0;q<4;q++)
    {
        uint16_t c=p->pixels.px[((q&2) ? h-1-h/8 : h/8)*w+((q&1) ? w-1-w/8 : w/8)];
        int r=c&31, g=(c>>5)&31, b=(c>>10)&31;
        if (r!=g || g!=b || abs(r-(int)(level[q]>>3))>1 || !(c&0x8000)) return false;
    }
    return true;
}
static bool ends(const char *s, const char *tail)
{
    size_t a=strlen(s), b=strlen(tail);
    return a>=b && !strcmp(s+a-b,tail);
}
static const char *expected_codec(const char *name)
{
    static const char *const map[][2]={{".tga","TGA"},{".dds","DDS"},{".wbmp","WBMP"},{".xpm","XPM"},
                                       {".tif","TIFF"},{".jpg","JPEG"},
                                       {".sgi","SGI"},{".rgb","SGI"},{".rgba","SGI"},{".bw","SGI"},
                                       {".ras","SUN"},{".sun","SUN"},{".dib","DIB"}};
    if (!strncmp(name,"camera.",7)) return "RAW / JPEG";
    if (!strcmp(name,"bmfile.dib")) return "BMP";  // a BMP file named .dib keeps the BMP path
    for (unsigned i=0;i<sizeof map/sizeof *map;i++)
        if (ends(name,map[i][0]) && strcmp(name,"progressive.jpg")) return map[i][1];
    return NULL;
}

// A preview opened at 1/8 scale is refined to 1/4. Cancelling at any pump
// must leave the preview buffer, its size and its pixels untouched.
static bool refine(view_stream_t *s, const char *name)
{
    picture_t p={0};
    bool ok=picture_load(&p,s,name,true) && p.preview && p.pixels.w==p.width/8 && quads(&p,false,colours);
    if (!ok) { picture_dispose(&p); printf("     refine: preview load failed\n"); return false; }
    view_image_t before=p.pixels;
    size_t bytes=2u*before.w*before.h;
    uint16_t *copy=malloc(bytes);
    assert(copy);
    memcpy(copy,before.px,bytes);
    static const unsigned at[]={1,2,3,5,8,13,21,34,55,89,144,233,377,610,987,1u<<30};
    unsigned cancelled=0, used=0;
    bool done=false;
    for (unsigned k=0;k<sizeof at/sizeof *at && !done;k++)
    {
        s->fill=0;
        int start=calls;
        stop=calls+(int)at[k];
        bool r=picture_refine(&p,s);
        bool hit=view_cancelled();
        view_set_cancelled(false);
        if (r==hit) { ok=false; printf("     refine: result %d with cancel %d at pump %u\n",r,hit,at[k]); break; }
        if (!r)
        {
            cancelled++;
            if (!p.preview || p.pixels.px!=before.px || p.pixels.w!=before.w || p.pixels.h!=before.h ||
                p.pixels.capacity!=before.capacity || memcmp(p.pixels.px,copy,bytes))
            { ok=false; printf("     refine: preview changed after cancel at pump %u\n",at[k]); break; }
        }
        else { done=true; used=calls-start; }
    }
    stop=0;  // ++calls never reaches 0 again
    free(copy);
    ok=ok && done && cancelled>=3 && !p.preview && !p.pixels.work &&
       p.pixels.w==p.width/4 && p.pixels.h==p.height/4 && p.pixels.capacity>=p.pixels.w*p.pixels.h &&
       quads(&p,false,colours) && !picture_refine(&p,s);
    printf("     refine: %u cancelled, then %ux%u after %u pumps\n",cancelled,p.pixels.w,p.pixels.h,used);
    picture_dispose(&p);
    // Without animation the 1/4 scale is decoded at once and nothing remains to refine.
    s->fill=0;
    ok=ok && picture_load(&p,s,name,false) && !p.preview && p.pixels.w==p.width/4 && !picture_refine(&p,s) &&
       p.pixels.px && quads(&p,false,colours);
    picture_dispose(&p);
    return ok;
}
int main(int argc,char **argv)
{
    int fails=0;
    for (int i=1;i<argc;i++) {
        view_stream_t s;
        picture_t p={0};
        const char *name=strrchr(argv[i],'/');
        name=name ? name+1 : argv[i];
        assert(view_open(&s,argv[i],pump));
        bool ok=picture_load(&p,&s,name,true);
        bool want=strncmp(name,"broken.",7)!=0;
        bool valid=ok==want;
        if (ok) {
            assert(p.pixels.px && p.pixels.w && p.pixels.h && p.pixels.w*p.pixels.h<=1572864);
            assert(p.pixels.capacity>=p.pixels.w*p.pixels.h && p.width && p.height && p.codec);
            if (!strcmp(name,"exif.jpg")) valid=valid && p.turn==1 && !p.mirror;
            else if (!strncmp(name,"orient",6))
            {
                // EXIF and TIFF orientation 1..8 as mirror + clockwise quarter turns.
                static const unsigned turn[8]={0,0,2,2,3,1,1,3};
                unsigned o=name[6]-'0';
                valid=valid && o>=1 && o<=8 && p.turn==turn[o-1] &&
                      p.mirror==(o==2 || o==4 || o==5 || o==7) && quads(&p,true,colours);
            }
            else if (!strncmp(name,"rows",4))
            {
                // 16x5, only the top row red: SGI and bottom-up DIB rows must not stay flipped.
                valid=valid && p.width==16 && p.height==5 && p.pixels.w==16 && p.pixels.h==5;
                for (unsigned y=0;valid && y<5;y++)
                    for (unsigned x=0;x<16;x++)
                        if (!matches(p.pixels.px[y*16+x],y ? 4 : 1)) valid=false;
            }
            else if (!strncmp(name,"mono",4)) valid=valid && quads(&p,false,(const unsigned[4]){0,7,0,7});
            else if (!strncmp(name,"gray",4)) valid=valid && grey(&p);
            else if (!strncmp(name,"band",4)) valid=valid && quads(&p,false,(const unsigned[4]){1,1,4,4});
            else if (ends(name,".wbmp")) valid=valid && quads(&p,false,(const unsigned[4]){0,7,0,7});
            else if (!strcmp(name,"alpha.png")) valid=valid && p.pixels.px[0]==0xffff;
            else if (!strcmp(name,"tiny.png")) valid=valid && p.width==1 && p.height==1;
            else if (!strstr(name,".pgm") && !strstr(name,".pbm") && !strstr(name,".xbm")) {
                unsigned w=p.pixels.w,h=p.pixels.h;
                for (int q=0;q<4;q++) {
                    unsigned x=(q&1) ? w-1-w/8 : w/8;
                    unsigned y=(q&2) ? h-1-h/8 : h/8;
                    if (!matches(p.pixels.px[y*w+x],q==3?3:1u<<q)) valid=false;
                }
            }
            if (!strcmp(name,"sample.gif") || !strcmp(name,"sample.apng")) {
                for (int f=0;f<6;f++)
                    assert(p.animation && p.delay_ms && picture_advance(&p) && matches(p.pixels.px[0],(f&1)?1:3));
            }
            if (!strncmp(name,"large.",6)) assert(p.pixels.w<p.width && p.pixels.h<p.height);
            const char *codec=expected_codec(name);
            if (codec && strcmp(p.codec,codec)) valid=false;
            if (!strcmp(name,"wide.jpg")) valid=valid && !p.preview && p.pixels.w==p.width/4 && p.pixels.h==p.height/4;
            if (!strcmp(name,"large.jpg"))
            {
                s.fill=0;
                valid=valid && refine(&s,name);
            }
        }
        printf("%s %-18s %-7s %4ux%-4u -> %4ux%-4u %04x\n",valid?"OK  ":"FAIL",name,p.codec?p.codec:"-",
               p.width,p.height,p.pixels.w,p.pixels.h,p.pixels.px?p.pixels.px[0]:0);
        fails+=!valid;
        picture_dispose(&p);
        if (want) {
            s.fill=0; stop=calls+1;
            assert(!picture_load(&p,&s,name,true) && !p.pixels.px && !p.animation);
            view_set_cancelled(false);
        }
        view_close(&s);
    }
    assert(argc>1);
    return fails!=0;
}
