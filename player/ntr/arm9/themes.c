#include <nds.h>
#include <stdio.h>
#include "pocket.h"
#include <dirent.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "ui.h"
#include "settings.h"

#define SKIN_DIR SETTINGS_DIR "/skins/"
extern const uint16_t *const builtin_skins[];
static char names[32][48];
static int count;
static char title[32];
static uint16_t palette[14];
const char *theme_title(void) { return title; }
int theme_count(void) { return 4+count; }
const uint16_t *theme_colors(void) { return palette; }

void themes_init(bool card)
{
    vramSetBankB(VRAM_B_LCD);
    vramSetBankD(VRAM_D_LCD);
    DIR *dir=card ? opendir(SKIN_DIR) : NULL;
    if (!dir) return;
    struct dirent *e;
    while (count<32 && (e=readdir(dir)))
    {
        size_t n=strlen(e->d_name);
        if (n<5 || n>=sizeof(names[0]) || e->d_name[0]=='.' ||
            strcasecmp(e->d_name+n-4,".dsk")) continue;
        int pos=count++;
        while (pos && strcasecmp(names[pos-1],e->d_name)>0)
        {
            strcpy(names[pos],names[pos-1]);
            pos--;
        }
        strcpy(names[pos],e->d_name);
    }
    closedir(dir);
}

static bool unpack(const uint16_t **src,const uint16_t *end,uint16_t *out,unsigned total,void (*pump)(void))
{
    unsigned written=0,checkpoint=8192;
    const uint16_t *p=*src;
    while (written<total && p<end)
    {
        unsigned code=*p++;
        if (code&0x8000) out[written++]=code;
        else
        {
            unsigned back=1+(code&1023), n=3+(code>>10);
            if (n==34)
            {
                if (p==end) return false;
                n=*p++;
            }
            if (back>written || !n || n>total-written) return false;
            while (n--) { out[written]=out[written-back]; written++; }
        }
        if (written>=checkpoint) { pump(); checkpoint=written+8192; }
    }
    *src=p;
    return written==total;
}

static bool apply(const uint16_t *src,const uint16_t *end,void (*pump)(void))
{
    if (end-src<32 || memcmp(src,"DSK1",4) || !memchr(src+2,0,32)) return false;
    const uint16_t *p=src+32;
    if (!unpack(&p,end,VRAM_B,256*192,pump) ||
        !unpack(&p,end,VRAM_B+256*192,96*96,pump) ||
        !unpack(&p,end,VRAM_D,256*192,pump) || p!=end) return false;
    memcpy(title,src+2,32);
    for (int i=0;i<14;i++) palette[i]=src[18+i]|0x8000;
    return true;
}

static bool external(int index,void (*pump)(void))
{
    char path[96];
    snprintf(path,sizeof(path),SKIN_DIR "%s",names[index]);
    int fd=open(path,O_RDONLY);
    if (fd<0) return false;
    long length=lseek(fd,0,SEEK_END);
    bool ok=false;
    if (length>=64 && !(length&1) && length<=224*1024 && lseek(fd,0,SEEK_SET)==0)
    {
        uint16_t *buf=aligned_alloc(32,(length+511)&~511);
        if (buf)
        {
            long n=0;
            while (n<length)
            {
                pump();
                int part=read(fd,buf+n/2,4096<length-n ? 4096 : (length-n+511)&~511);
                if (part<=0 || part>length-n) break;
                n+=part;
                if (part%512) break;
            }
            ok=n==length && apply(buf,buf+length/2,pump);
            free(buf);
        }
    }
    close(fd);
    return ok;
}

void theme_select(void (*pump)(void))
{
    int index=settings.palette;
    for (int tries=0;tries<theme_count();tries++)
    {
        if (index>=theme_count()) index=0;
        bool ok=index<4 ? apply(builtin_skins[index],builtin_skins[index+1],pump) :
                         external(index-4,pump);
        if (ok) { settings.palette=index; return; }
        index++;
    }
}
