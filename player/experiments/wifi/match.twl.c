// Keeping the card the same as a list on the PC: files that go on after a cut,
// a trash folder for what leaves, and short fingerprints. The PC decides, one
// request at a time. link.h has the limits, tools/wifi/Wire.cs the other end.
//
// LINK_HELLO   version of the PC -> version, flags, 0, 0, name of the card (u32,
//              heard.h), clock in minutes since 2000, free KiB
// LINK_FOLDER  as LINK_LIST, each entry with its date: folder, size, seconds
//              since 1970 in local time, length of the name (u16), name
// LINK_OPEN    size, flags, SHA-256, path -> bytes that are there already.
//              LINK_AGAIN while those are read again, continued by LINK_MORE.
//              Then LINK_SEND as for LINK_PUT and an empty LINK_FINISH -> date
// LINK_TRASH   path; moves the file to _dsimusic/trash/path. One of the drawer
//              goes to the trash of the drawer, with its second file and entry
// LINK_SUM     path -> size, SHA-256 over the size and the first, the middle
//              and the last 64 KiB; a file of up to 192 KiB whole
// LINK_RESUME  empty -> position in ms, length in s, path, title, artist of the
//              song here. With a text (resume.dat, heard.h): the song of the PC
// LINK_HEARD   a part of a month (heard.h), merged into the one on the card
// LINK_NOTE    the entries in month.ini of files already in the drawer, one or
//              several of the same month
// LINK_BOOK    empty -> _dsimusic/sync.dat, which PC sends which folder of the
//              music. With a text: the new one
#include "link.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

// At most this many unfinished uploads stay on the card.
enum { PARTS=8, SLICE=16 };

static bool part_name(const char *name)
{
    if (strlen(name)!=21 || strcasecmp(name+16,".part")) return false;
    for (int i=0;i<16;i++)
        if (!strchr("0123456789abcdef",name[i]|32)) return false;
    return true;
}

// The oldest unfinished upload makes room for a new one.
static void limit_parts(link_client *c)
{
    for (int round=0;round<PARTS;round++)
    {
        DIR *d;
        snprintf(c->listing,sizeof(c->listing),"%s_dsimusic/wifi",c->root);
        if (!(d=opendir(c->listing))) return;
        const size_t folder=strlen(c->listing);
        char oldest[24]="";
        uint32_t first=0;
        int count=0;
        for (struct dirent *e;(e=readdir(d));)
        {
            uint32_t time;
            if (!part_name(e->d_name)) continue;
            snprintf(c->listing+folder,sizeof(c->listing)-folder,"/%s",e->d_name);
            if (!link_file(c->listing,NULL,&time)) continue;
            if (!count++ || time<first) { first=time; strcpy(oldest,e->d_name); }
        }
        closedir(d);
        if (count<PARTS) return;
        snprintf(c->listing+folder,sizeof(c->listing)-folder,"/%s",oldest);
        if (unlink(c->listing)) return;
    }
}

// Reads what is there once more: the sum has to cover it, and the card may
// have lost some of it.
static enum link_result reread(link_client *c, size_t *out)
{
    for (int i=0;i<SLICE && c->done<c->have;i++)
    {
        size_t n=c->have-c->done>LINK_CHUNK?LINK_CHUNK:c->have-c->done;
        if (read(c->fd,c->data,n)!=(ssize_t)n || mbedtls_sha256_update(&c->sha,c->data,n)) return LINK_DISK;
        c->done+=(uint32_t)n;
        if (c->listing_slice && !c->listing_slice()) return LINK_STOP;
    }
    link_put32(c->data,c->done);
    *out=4;
    return c->done<c->have?LINK_AGAIN:LINK_OK;
}

static enum link_result open_part(link_client *c, size_t n, size_t *out)
{
    if (n<38) return LINK_INVALID;
    const char *relative=(const char *)c->data+37;
    const uint32_t total=link_u32(c->data);
    const uint8_t flags=c->data[4];
    if (total>INT32_MAX || flags>(LINK_REPLACE|LINK_KEEP) ||
        !link_allowed(relative,n-37,LINK_MATCHED)) return LINK_REJECTED;
    if (snprintf(c->final,sizeof(c->final),"%s%s",c->root,relative)>=(int)sizeof(c->final)) return LINK_REJECTED;
    memcpy(c->expect,c->data+5,32);
    if (!link_folders(c,c->final)) return LINK_DISK;
    // Only a file makes way for a file.
    if (link_exists(c->final) && (!(flags&LINK_REPLACE) || !link_file(c->final,NULL,NULL))) return LINK_EXISTS;
    int at=snprintf(c->temp,sizeof(c->temp),"%s_dsimusic/wifi/",c->root);
    for (int i=0;i<8;i++) at+=snprintf(c->temp+at,sizeof(c->temp)-(size_t)at,"%02x",c->expect[i]);
    snprintf(c->temp+at,sizeof(c->temp)-(size_t)at,".part");
    uint32_t have=0;
    const bool there=link_file(c->temp,&have,NULL) && have<=total;
    if (!there) have=0;
    if (!link_room(c,total-have)) return LINK_SPACE;
    if (there) c->fd=open(c->temp,O_RDWR);
    else
    {
        if (link_exists(c->temp) && unlink(c->temp)) return LINK_DISK;
        limit_parts(c);
        c->fd=open(c->temp,O_RDWR|O_CREAT|O_EXCL|O_TRUNC,0600);
    }
    if (c->fd<0) return LINK_DISK;
    c->total=total;
    c->have=have;
    c->flags=flags;
    c->done=0;
    c->cancel=false;
    c->writing=c->keep=true;
    mbedtls_sha256_init(&c->sha);
    c->transfer(c,true,LINK_OK);
    if (mbedtls_sha256_starts(&c->sha,0)) return LINK_DISK;
    return reread(c,out);
}

// A free name for c->final below _dsimusic/trash, in c->listing.
static bool trash_name(link_client *c)
{
    const char *relative=c->final+strlen(c->root), *name=strrchr(relative,'/'), *dot=strrchr(relative,'.');
    if (!dot || dot<=name) dot=relative+strlen(relative);
    for (int i=1;i<100;i++)
    {
        char tail[8]="";
        if (i>1) snprintf(tail,sizeof(tail)," (%d)",i);
        if (snprintf(c->listing,sizeof(c->listing),"%s_dsimusic/trash/%.*s%s%s",c->root,
                     (int)(dot-relative),relative,tail,dot)>=(int)sizeof(c->listing)) return false;
        if (i==1 && !link_folders(c,c->listing)) return false;
        if (!link_exists(c->listing)) return true;
    }
    return false;
}

static bool in_drawer(const char *relative) { return !strncasecmp(relative,"drawer/",7); }
// A page goes to the trash of the drawer whole, with all its list knows.
static enum link_result make_way(link_client *c, uint8_t flags)
{
    size_t none=0;
    c->flags=flags;
    return c->record?c->record(c,LINK_TRASH,0,&none):LINK_DISK;
}

// The old file leaves first. After a cut in between the PC finds no file of
// that name, and the new one complete but unnamed: the next try only renames.
static enum link_result place(link_client *c, size_t *out)
{
    uint8_t sum[32];
    uint32_t size, time=0;
    if (c->done!=c->total) return LINK_INVALID;
    if (mbedtls_sha256_finish(&c->sha,sum) || memcmp(sum,c->expect,32)) return LINK_MISMATCH;
    enum link_result result=close(c->fd)?LINK_DISK:LINK_OK;
    c->fd=-1;
    bool old=false;
    if (result==LINK_OK && (!link_file(c->temp,&size,NULL) || size!=c->total)) result=LINK_DISK;
    if (result==LINK_OK && in_drawer(c->final+strlen(c->root))) result=make_way(c,c->flags);
    else if (result==LINK_OK && link_exists(c->final))
    {
        if (!(c->flags&LINK_REPLACE)) result=LINK_EXISTS;
        else if (!trash_name(c) || rename(c->final,c->listing)) result=LINK_DISK;
        else old=true;
    }
    if (result==LINK_OK && rename(c->temp,c->final))
    {
        if (old) rename(c->listing,c->final);
        result=LINK_DISK;
        old=false;
    }
    // A song that is playing is still being read.
    if (old && !(c->flags&LINK_KEEP) && !(c->playing && c->playing(c))) unlink(c->listing);
    if (result==LINK_OK)
    {
        c->dirty=true;
        link_file(c->final,NULL,&time);
        link_put32(c->data,time);
        *out=4;
    }
    mbedtls_sha256_free(&c->sha);
    c->transfer(c,false,result);
    c->writing=c->keep=false;
    return result;
}

static enum link_result trash(link_client *c, size_t n)
{
    const char *relative=(const char *)c->data;
    if (!link_allowed(relative,n,LINK_MATCHED)) return LINK_REJECTED;
    if (snprintf(c->final,sizeof(c->final),"%s%s",c->root,relative)>=(int)sizeof(c->final)) return LINK_REJECTED;
    if (!link_file(c->final,NULL,NULL)) return LINK_DISK;
    if (in_drawer(relative)) return make_way(c,LINK_REPLACE);
    if (!trash_name(c) || rename(c->final,c->listing)) return LINK_DISK;
    c->dirty=true;
    return LINK_OK;
}

static enum link_result sum(link_client *c, size_t n, size_t *out)
{
    if (!link_allowed((const char *)c->data,n,LINK_READABLE)) return LINK_REJECTED;
    uint32_t size;
    if (snprintf(c->final,sizeof(c->final),"%s%s",c->root,(const char *)c->data)>=(int)sizeof(c->final)) return LINK_REJECTED;
    if (!link_file(c->final,&size,NULL)) return LINK_DISK;
    int fd=open(c->final,O_RDONLY);
    if (fd<0) return LINK_DISK;
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    link_put32(c->data,size);
    bool ok=!mbedtls_sha256_starts(&sha,0) && !mbedtls_sha256_update(&sha,c->data,4), whole=size<=3*LINK_SAMPLE;
    // Even offsets: a read that starts on a sector needs no copy.
    const uint32_t from[3]={0,(size/2-LINK_SAMPLE/2)&~511u,size-LINK_SAMPLE};
    for (int part=0;ok && part<(whole?1:3);part++)
    {
        uint32_t left=whole?size:LINK_SAMPLE;
        if (part && lseek(fd,(off_t)from[part],SEEK_SET)<0) ok=false;
        while (ok && left)
        {
            size_t k=left>LINK_CHUNK?LINK_CHUNK:left;
            ok=read(fd,c->data,k)==(ssize_t)k && !mbedtls_sha256_update(&sha,c->data,k) &&
               (!c->listing_slice || c->listing_slice());
            left-=(uint32_t)k;
        }
    }
    ok=ok && !mbedtls_sha256_finish(&sha,c->data+4);
    mbedtls_sha256_free(&sha);
    if (close(fd) || !ok) return LINK_DISK;
    link_put32(c->data,size);
    *out=36;
    return LINK_OK;
}

enum link_result link_match(link_client *c, unsigned op, size_t n, size_t *out)
{
    if (c->fd>=0)
    {
        if (n) return LINK_INVALID;
        if (op==LINK_MORE) return c->done<c->have?reread(c,out):LINK_INVALID;
        return op==LINK_FINISH?place(c,out):LINK_INVALID;
    }
    switch (op)
    {
        case LINK_HELLO:
        case LINK_RESUME:
        case LINK_HEARD:
        case LINK_NOTE:
        case LINK_BOOK:
        {
            if (!c->record || (op==LINK_HELLO ? n!=1 || !c->data[0] : op!=LINK_RESUME && op!=LINK_BOOK && !n)) return LINK_INVALID;
            enum link_result result=c->record(c,op,n,out);
            return *out<=LINK_CHUNK?result:LINK_INVALID;
        }
        case LINK_FOLDER:
            // A page whose save was cut off has no name before that.
            if (c->record && n>=6 && !strncasecmp((const char *)c->data,"drawer",6) && link_allowed((const char *)c->data,n,LINK_LISTED))
            {
                size_t none=0;
                c->record(c,op,n,&none);
            }
            return link_list(c,n,true,out);
        case LINK_OPEN: return open_part(c,n,out);
        case LINK_TRASH: return trash(c,n);
        case LINK_SUM: return sum(c,n,out);
        default: return LINK_INVALID;
    }
}
