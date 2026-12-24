// The requests of match.twl.c that belong to the player and the drawer. Runs
// on the main thread, like everything that writes in _dsimusic.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include "link.h"
#include "match_card.h"
#include "heard_now.h"
#include "storage.h"
#include "studio/shell.h"

// "Music/a.mp3" of "sd:/Music/a.mp3", without the mark of a part of a file.
static size_t below(char *out, size_t size, const char *path)
{
    const char *s=strchr(path,':');
    s=s && s[1]=='/' ? s+2 : path;
    const char *part=strrchr(s,'*');
    size_t n=part?(size_t)(part-s):strlen(s);
    if (n>=size) n=0;
    memcpy(out,s,n);
    out[n]=0;
    return n;
}

static enum link_result hello(link_client *c, size_t *out)
{
    memset(c->data,0,LINK_HELLO_SIZE);
    c->data[0]=LINK_VERSION;
    c->data[1]=heard_on();
    link_put32(c->data+4,heard_me());
    link_put32(c->data+8,clock_minutes());
    struct statvfs v;
    uint64_t room=0;
    if (!statvfs(c->root,&v)) room=(uint64_t)(v.f_frsize?v.f_frsize:v.f_bsize)*v.f_bfree>>10;
    link_put32(c->data+12,room>UINT32_MAX?UINT32_MAX:(uint32_t)room);
    *out=LINK_HELLO_SIZE;
    return LINK_OK;
}

static enum link_result resume(link_client *c, size_t n, size_t *out)
{
    static now_playing_t np;
    if (n)
    {
        static resume_t r;
        if (n>RESUME_BYTES || !resume_parse((const char *)c->data,n,&r)) return LINK_REJECTED;
        if (!resume_save(c->root,&r)) return LINK_DISK;
        resume_arrived(&r);
        return LINK_OK;
    }
    player_now(&np);
    if (!np.valid || !np.path) return LINK_EMPTY;
    char *p=(char *)c->data+8;
    link_put32(c->data,np.first_cd?np.source_ms:np.pos_ms);
    link_put32(c->data+4,np.len_ms/1000);
    if (!below(p,512,np.path)) return LINK_EMPTY;
    p+=strlen(p)+1;
    clip_text(p,HEARD_TITLE,np.info.tags.title);
    p+=strlen(p)+1;
    clip_text(p,HEARD_ARTIST,np.info.tags.artist);
    *out=(size_t)(p+strlen(p)-(char *)c->data);
    return LINK_OK;
}

static enum link_result heard(link_client *c, size_t n)
{
    const char *s=(const char *)c->data;
    // "#heard 1 2026-12"
    if (n<16 || memcmp(s,"#heard 1 ",9) || s[13]!='-') return LINK_REJECTED;
    int year=atoi(s+9), month=atoi(s+14);
    if (year<2000 || year>2099 || month<1 || month>12) return LINK_REJECTED;
    heard_flush();
    heard_month_t *m=big_alloc(sizeof(*m));
    if (!m) return LINK_DISK;
    enum link_result result=LINK_REJECTED;
    if (heard_load(c->root,m,year,month,pump)!=HEARD_FOREIGN && heard_merge(m,s,n,pump))
        result=!m->changed || heard_save(c->root,m,pump) ? LINK_OK : LINK_DISK;
    free(m);
    return result;
}

static bool next(const char **p, const char *end, char *out, size_t size)
{
    size_t n=(size_t)(end-*p), len=strnlen(*p,n);
    if (len==n || len>=size) return false;
    memcpy(out,*p,len+1);
    *p+=len+1;
    return true;
}

// kind, pin, colour, weather, date, at, length, then file, song, title and
// artist, each with a zero. Returns the end of it, NULL if it is no good.
static const char *entry(const char *p, const char *end, note_t *it)
{
    const uint8_t *b=(const uint8_t *)p;
    if (end-p<16) return NULL;
    memset(it,0,sizeof(*it));
    it->kind=b[0];
    it->pin=b[1];
    it->color=b[2];
    it->weather=b[3];
    it->date=link_u32(b+4);
    it->at=link_u32(b+8);
    it->len=link_u32(b+12);
    p+=16;
    if (it->kind>=NOTE_KINDS || it->pin>=PIN_KINDS || !next(&p,end,it->file,sizeof(it->file)) || !next(&p,end,it->song,sizeof(it->song)) ||
        !next(&p,end,it->title,sizeof(it->title)) || !next(&p,end,it->artist,sizeof(it->artist))) return NULL;
    for (const char *s=it->song;*s;s++) if ((unsigned char)*s<32) return NULL;
    for (const char *s=it->title;*s;s++) if ((unsigned char)*s<32) return NULL;
    for (const char *s=it->artist;*s;s++) if ((unsigned char)*s<32) return NULL;
    return p;
}

// Only the months have a list, and only one of them is written at a time.
static enum link_result notes(link_client *c, size_t n)
{
    static note_t it;
    char path[8+NOTE_PATH], month[8]="";
    const char *const from=(const char *)c->data, *const end=from+n;
    for (const char *p=from;p!=end;pump())
    {
        if (!(p=entry(p,end,&it))) return LINK_REJECTED;
        int len=snprintf(path,sizeof(path),DRAWER "%s",it.file);
        if (strcspn(it.file,"/")!=7 || (*month && strncasecmp(month,it.file,7)) ||
            !link_allowed(path,(size_t)len,LINK_MATCHED) || !file_there(path)) return LINK_REJECTED;
        snprintf(month,sizeof(month),"%.7s",it.file);
    }
    if (!notes_begin(month)) return LINK_DISK;
    bool ok=true;
    for (const char *p=from;ok && p!=end;pump())
    {
        p=entry(p,end,&it);
        ok=notes_save(&it);
    }
    if (!notes_end(ok)) return LINK_DISK;
    // An open page of the drawer may stand in the list: then only the card
    // gets them, and the list when the panel closes.
    if (studio_active()) c->dirty=true;
    else for (const char *p=from;p!=end;) { p=entry(p,end,&it); notes_show(&it); }
    return LINK_OK;
}

// "Drawer" or "Drawer/2026-12"
static enum link_result recover(const char *folder)
{
    const char *month=strchr(folder,'/');
    if (!month || !strchr(month+1,'/')) notes_recover(month?month+1:"");
    return LINK_OK;
}

// Nothing is left at c->final, a file of the drawer. With LINK_REPLACE what was
// there is in the drawer's trash now.
static enum link_result away(link_client *c)
{
    // "/Drawer/2026-12/1223-2114.png"
    const char *path=c->final+strlen(c->root)-1, *file=path+1+strlen(DRAWER);
    store_recover(c->final);
    if (!link_exists(c->final)) return LINK_OK;
    if (!(c->flags&LINK_REPLACE)) return LINK_EXISTS;
    c->dirty=true;
    return notes_put_away(strcspn(file,"/")==7?file:path,clock_minutes())?LINK_OK:LINK_DISK;
}

static enum link_result book(link_client *c, size_t n, size_t *out)
{
    static const char mark[]="#sync 1\n";
    char path[96];
    snprintf(path,sizeof(path),"%s_dsimusic/sync.dat",c->root);
    if (!n) { *out=store_load(path,c->data,LINK_CHUNK,false); return LINK_OK; }
    if (n<sizeof(mark)-1 || memcmp(c->data,mark,sizeof(mark)-1) || memchr(c->data,0,n)) return LINK_REJECTED;
    return store_save(path,c->data,n)?LINK_OK:LINK_DISK;
}

enum link_result match_card(link_client *c, unsigned op, size_t n, size_t *out)
{
    *out=0;
    c->data[n]=0;
    if ((op==LINK_NOTE || op==LINK_FOLDER || op==LINK_TRASH) && !*notes_root()) notes_open(c->root);
    switch (op)
    {
        case LINK_HELLO: return hello(c,out);
        case LINK_RESUME: return resume(c,n,out);
        case LINK_HEARD: return heard(c,n);
        case LINK_NOTE: return notes(c,n);
        case LINK_FOLDER: return recover((const char *)c->data);
        case LINK_TRASH: return away(c);
        case LINK_BOOK: return book(c,n,out);
        default: return LINK_INVALID;
    }
}

bool match_playing(const link_client *c)
{
    static now_playing_t np;
    static char path[512];
    player_now(&np);
    return np.valid && np.path && below(path,sizeof(path),np.path) && !strcasecmp(path,c->final+strlen(c->root));
}
