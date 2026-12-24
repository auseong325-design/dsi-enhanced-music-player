// The peer can only read below six media roots and the drawer, and what was
// heard in each month. Uploads create a new file directly under one of those
// roots, or in one of the folders of the drawer. Only match.twl.c replaces or
// removes a file, into a trash folder. No remote execute.
#include "link.h"
#include "formats.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

static const char *const roots[] = { "music", "photo", "video", "books", "documents", "inbox", "drawer" };

static bool media_root(const char *s, size_t n)
{
    for (size_t i=0; i<sizeof(roots)/sizeof(roots[0]); ++i)
        if (n == strlen(roots[i]) && strncasecmp(s,roots[i],n)==0) return true;
    return false;
}

static bool valid_segment(const char *name, size_t n)
{
    const unsigned char *s = (const unsigned char *)name;
    if (!n || n>LINK_NAME || s[0]==' ' || s[0]=='.' || s[n-1]==' ' || s[n-1]=='.') return false;
    size_t stem=0;
    while (stem<n && s[stem]!='.') ++stem;
    while (stem && s[stem-1]==' ') --stem;
    if (stem==3 && (!strncasecmp(name,"prn",3) || !strncasecmp(name,"con",3) ||
                    !strncasecmp(name,"nul",3) || !strncasecmp(name,"aux",3))) return false;
    if ((stem==4 || stem==5) && (!strncasecmp(name,"com",3) || !strncasecmp(name,"lpt",3)) &&
        ((stem==4 && s[3]>='0' && s[3]<='9') ||
         (stem==5 && s[3]==0xc2 && (s[4]==0xb9 || s[4]==0xb2 || s[4]==0xb3)))) return false;
    if ((stem==6 && (!strncasecmp(name,"conin$",6) || !strncasecmp(name,"clock$",6))) ||
        (stem==7 && !strncasecmp(name,"conout$",7))) return false;
    // Reject malformed UTF-8, including overlong separators, bidi overrides,
    // surrogates and embedded NULs before converting names to FAT Unicode.
    for (size_t i=0; i<n;)
    {
        unsigned ch=s[i++];
        if (ch<0x80)
        {
            if (ch<32 || ch==127 || strchr(":<>\"|?*/\\",(int)ch)) return false;
            continue;
        }
        if (ch<0xc2 || ch>0xf4) return false;
        unsigned tail=ch<0xe0?1:ch<0xf0?2:3;
        if (i+tail>n) return false;
        ch &= 0x7f >> (tail+1);
        for (unsigned j=0;j<tail;j++)
        {
            unsigned b=s[i++];
            if ((b&0xc0)!=0x80) return false;
            ch=(ch<<6)|(b&63);
        }
        if (ch<0xa0 || (tail==2 && ch<0x800) || (tail==3 && ch<0x10000) ||
            (ch>=0xd800 && ch<=0xdfff) || ch>0x10ffff ||
            (ch>=0x202a && ch<=0x202e) || (ch>=0x2066 && ch<=0x2069)) return false;
    }
    return true;
}

bool link_name(const char *name)
{
    return valid_segment(name,strlen(name));
}

static bool is(const char *s, size_t n, const char *name)
{
    return n==strlen(name) && !strncasecmp(s,name,n);
}

// Drawer/YYYY-MM/name, the same in the folders beside the months, and the two
// lists of the desk. The bin and the names of an unfinished save stay closed.
static bool drawer_file(const char *s, size_t n)
{
    if (n>6 && (is(s+n-6,6,".dsnew") || is(s+n-6,6,".dsold"))) return false;
    const char *slash=memchr(s,'/',n);
    if (!slash) return is(s,n,"Todo.txt") || is(s,n,"Days.txt");
    size_t folder=(size_t)(slash-s);
    if (memchr(slash+1,'/',n-folder-1)) return false;
    if (is(s,folder,"undated") || is(s,folder,"Stickers") || is(s,folder,"Mixtapes") || is(s,folder,"GIF")) return true;
    if (folder!=7 || s[4]!='-') return false;
    for (int i=0;i<7;i++)
        if (i!=4 && (s[i]<'0' || s[i]>'9')) return false;
    return true;
}

// "_dsimusic/heard" and the months in it, also the copies of an unfinished save
static bool heard_file(const char *s, size_t n, bool listing)
{
    static const char folder[]="_dsimusic/heard";
    const size_t f=sizeof(folder)-1;
    if (n<f || memcmp(s,folder,f)) return false;
    if (n==f) return listing;
    if (listing || (n!=f+12 && n!=f+16) || s[f]!='/' || memcmp(s+f+8,".dat",4)) return false;
    for (size_t i=0;i<7;i++)
        if (i==4 ? s[f+1+i]!='-' : s[f+1+i]<'0' || s[f+1+i]>'9') return false;
    return n==f+12 || !memcmp(s+f+12,".tmp",4) || !memcmp(s+f+12,".bak",4);
}

bool link_allowed(const char *s, size_t n, enum link_access access)
{
    const bool listing=access==LINK_LISTED;
    if (!n) return listing;
    if (n>LINK_PATH) return false;
    if (access<=LINK_READABLE && heard_file(s,n,listing)) return true;
    size_t start=0;
    unsigned count=0;
    for (size_t i=0;i<=n;i++)
    {
        if (i<n && s[i]!='/') continue;
        if (!valid_segment(s+start,i-start)) return false;
        if (!count && !media_root(s,i)) return false;
        count++;
        start=i+1;
    }
    if (listing || count<2) return listing;
    if (access==LINK_READABLE) return true;
    // The list of a month is only changed entry by entry, with LINK_NOTE.
    if (n>7 && is(s,7,"drawer/")) return drawer_file(s+7,n-7) && (access!=LINK_MATCHED || n<10 || !is(s+n-10,10,"/month.ini"));
    // Folders of folders only for a list that is kept the same.
    return access==LINK_MATCHED ? count<=8 : count==2;
}

// FAT has no symbolic links or pipes. On the POSIX test backend never
// resolve those as names of regular files or parent directories.
#ifdef ARM9
#define file_status stat
static bool regular_parents(const char *path) { (void)path; return true; }
#else
#define file_status lstat
static bool regular_parents(const char *path)
{
    char copy[LINK_FULL];
    if (strlen(path)>=sizeof(copy)) return false;
    strcpy(copy,path);
    struct stat st;
    for (char *slash=copy+1;*slash;slash++)
    {
        if (*slash!='/') continue;
        *slash=0;
        if (lstat(copy,&st) || !S_ISDIR(st.st_mode)) return false;
        *slash='/';
    }
    return true;
}
#endif

bool link_exists(const char *path)
{
    struct stat st;
    return !file_status(path,&st) || errno!=ENOENT;
}

bool link_file(const char *path, uint32_t *size, uint32_t *time)
{
    struct stat st;
    if (!regular_parents(path) || file_status(path,&st) || !S_ISREG(st.st_mode) ||
        st.st_size<0 || st.st_size>INT32_MAX) return false;
    if (size) *size=(uint32_t)st.st_size;
    if (time) *time=(uint32_t)st.st_mtime;
    return true;
}

bool link_room(const link_client *c, uint32_t bytes)
{
    struct statvfs v;
    if (statvfs(c->root,&v)) return true;
    uint64_t unit=v.f_frsize?v.f_frsize:v.f_bsize;
    return !unit || unit*v.f_bfree>=(uint64_t)bytes+65536u;
}

bool link_folders(const link_client *c, char *path)
{
    for (char *slash=strchr(path+strlen(c->root),'/');slash;slash=strchr(slash+1,'/'))
    {
        struct stat st;
        *slash=0;
        bool ok=!mkdir(path,0777) || (!file_status(path,&st) && S_ISDIR(st.st_mode));
        *slash='/';
        if (!ok) return false;
    }
    return true;
}

static void close_dir(link_client *c)
{
    if (c->dir) closedir(c->dir);
    c->dir=NULL;
}

void link_clear(link_client *c, enum link_result reason)
{
    close_dir(c);
    if (c->fd>=0)
    {
        close(c->fd);
        c->fd=-1;
        // What arrived so far stays for the next try, unless it is wrong.
        if (c->writing && (!c->keep || reason==LINK_MISMATCH)) unlink(c->temp);
        mbedtls_sha256_free(&c->sha);
        c->transfer(c,false,reason);
    }
    c->cancel=c->writing=c->keep=false;
}

static enum link_result listing(link_client *c, size_t *out)
{
    if (!c->dir) return LINK_INVALID;
    size_t used=0, prefix=strlen(c->listing), relative=prefix-strlen(c->root), fixed=c->timed?11:7;
    for (int scanned=0;scanned<160 && used+fixed+LINK_NAME<=LINK_CHUNK;scanned++)
    {
        // A card with many entries may need a separate FAT read per stat.
        // Let the main stack refill audio and handle B between small groups.
        if (scanned && !(scanned%12) && c->listing_slice && !c->listing_slice()) return LINK_STOP;
        errno=0;
        struct dirent *e=readdir(c->dir);
        if (!e)
        {
            int err=errno;
            close_dir(c);
            if (err) return LINK_DISK;
            *out=used;
            return LINK_OK;
        }
        const char *name=e->d_name;
        size_t len=strlen(name);
        if (!link_name(name) || (!relative && !media_root(name,len)) ||
            relative+len+(relative!=0)>LINK_PATH) continue;
        char path[LINK_FULL];
        int n=snprintf(path,sizeof(path),"%s%s%s",c->listing,relative?"/":"",name);
        if (n<0 || n>=(int)sizeof(path)) continue;
        struct stat st;
        if (file_status(path,&st)) continue;
        bool dir=S_ISDIR(st.st_mode);
        if (!dir && (!relative || !S_ISREG(st.st_mode) || st.st_size<0 || st.st_size>INT32_MAX)) continue;
        uint8_t *p=c->data+used;
        p[0]=dir;
        link_put32(p+1,dir?0:(uint32_t)st.st_size);
        if (c->timed) link_put32(p+5,(uint32_t)st.st_mtime);
        p[fixed-2]=(uint8_t)len;
        p[fixed-1]=0;
        memcpy(p+fixed,name,len);
        used+=fixed+len;
    }
    *out=used;
    return LINK_AGAIN;
}

static enum link_result begin_file(link_client *c, bool write_file, size_t n)
{
    if (write_file && n<4) return LINK_INVALID;
    const char *relative=(const char *)c->data+(write_file?4:0);
    if (!link_allowed(relative,n-(write_file?4:0),write_file?LINK_WRITABLE:LINK_READABLE)) return LINK_REJECTED;
    if (snprintf(c->final,sizeof(c->final),"%s%s",c->root,relative)>=(int)sizeof(c->final))
        return LINK_REJECTED;
    if (write_file)
    {
        c->total=link_u32(c->data);
        if (c->total>INT32_MAX) return LINK_REJECTED;
        if (!link_room(c,c->total)) return LINK_SPACE;
        // The folder, and in the drawer the one around it first.
        if (!link_folders(c,c->final)) return LINK_DISK;
        if (link_exists(c->final)) return LINK_EXISTS;
        // Unique, exclusive scratch. An old partial or foreign file is never replaced.
        // libnds honours O_EXCL only with O_TRUNC (FatFs FA_CREATE_NEW): without it
        // a taken slot opened and was written over. Look the name up first as well.
        for (unsigned i=0;i<64;i++)
        {
            snprintf(c->temp,sizeof(c->temp),"%s_dsimusic/wifi/rx%02u.part",c->root,i);
            if (!regular_parents(c->temp)) return LINK_DISK;
            if (link_exists(c->temp)) continue;
            c->fd=open(c->temp,O_WRONLY|O_CREAT|O_EXCL|O_TRUNC,0600);
            if (c->fd>=0 || errno!=EEXIST) break;
        }
        if (c->fd<0) return LINK_DISK;
    }
    else
    {
        struct stat st;
        if (!regular_parents(c->final) || file_status(c->final,&st) || !S_ISREG(st.st_mode)) return LINK_DISK;
        c->fd=open(c->final,O_RDONLY);
        if (c->fd<0) return LINK_DISK;
        if (fstat(c->fd,&st) || !S_ISREG(st.st_mode) || st.st_size<0 || st.st_size>INT32_MAX)
        {
            close(c->fd);
            c->fd=-1;
            return LINK_DISK;
        }
        c->total=(uint32_t)st.st_size;
        link_put32(c->data,c->total);
    }
    c->done=0;
    c->cancel=false;
    c->writing=write_file;
    c->keep=false;
    mbedtls_sha256_init(&c->sha);
    c->transfer(c,true,LINK_OK);
    return mbedtls_sha256_starts(&c->sha,0) ? LINK_DISK : LINK_OK;
}

static enum link_result finish(link_client *c, bool writing)
{
    uint8_t sum[32];
    if (c->done!=c->total || mbedtls_sha256_finish(&c->sha,sum)) return LINK_MISMATCH;
    if (writing && memcmp(sum,c->data,32)) return LINK_MISMATCH;
    if (!writing) memcpy(c->data,sum,32);
    enum link_result result=close(c->fd)?LINK_DISK:LINK_OK;
    c->fd=-1;
    if (writing)
    {
        struct stat st;
        if (result==LINK_OK && (stat(c->temp,&st) || st.st_size!=(off_t)c->total)) result=LINK_DISK;
        if (result==LINK_OK && link_exists(c->final)) result=LINK_EXISTS;
        if (result==LINK_OK && rename(c->temp,c->final)) result=LINK_DISK;
        if (result!=LINK_OK) unlink(c->temp);
        else c->dirty=true;
    }
    mbedtls_sha256_free(&c->sha);
    c->transfer(c,false,result);
    c->writing=false;
    return result;
}

enum link_result link_list(link_client *c, size_t n, bool timed, size_t *out)
{
    if (!link_allowed((const char *)c->data,n,LINK_LISTED)) return LINK_REJECTED;
    snprintf(c->listing,sizeof(c->listing),"%s%.*s",c->root,(int)n,c->data);
    struct stat dir;
    if (!regular_parents(c->listing) || file_status(c->listing,&dir) || !S_ISDIR(dir.st_mode))
        return LINK_DISK;
    c->dir=opendir(c->listing);
    if (!c->dir) return LINK_DISK;
    c->timed=timed;
    return listing(c,out);
}

static enum link_result process(link_client *c, unsigned op, size_t n, size_t *out)
{
    if (op==LINK_CANCEL && !n) { link_clear(c,LINK_STOP); return LINK_OK; }
    if (c->fd>=0)
    {
        if (c->cancel) return LINK_STOP;
        size_t left=c->total-c->done;
        if (c->keep && (op==LINK_MORE || op==LINK_FINISH || c->done<c->have)) return link_match(c,op,n,out);
        if (c->writing)
        {
            if (op==LINK_FINISH && n==32) return finish(c,true);
            if (op!=LINK_SEND || !n || n>left) return LINK_INVALID;
            if (write(c->fd,c->data,n)!=(ssize_t)n) return LINK_DISK;
        }
        else
        {
            if (op==LINK_DIGEST && !n) { *out=32; return finish(c,false); }
            if (op!=LINK_READ || n || !left) return LINK_INVALID;
            n=left>LINK_CHUNK?LINK_CHUNK:left;
            if (read(c->fd,c->data,n)!=(ssize_t)n) return LINK_DISK;
            *out=n;
        }
        if (mbedtls_sha256_update(&c->sha,c->data,n)) return LINK_DISK;
        c->done+=(uint32_t)n;
        // The size in the folder is all that is left after a cut.
        if (c->keep && c->done>>20!=(c->done-(uint32_t)n)>>20 && fsync(c->fd)) return LINK_DISK;
        return LINK_OK;
    }
    if (op!=LINK_MORE) close_dir(c);
    switch (op)
    {
        case LINK_INFO:
            if (n) return LINK_INVALID;
            *out=c->info(c);
            return *out<=LINK_CHUNK ? LINK_OK : LINK_INVALID;
        case LINK_CONTROL:
            // One byte: a relative command 1..10. Five bytes: an absolute
            // command and a little-endian value (seek ms, or volume dB).
            if (n==5 && c->data[0]==LINK_SEEK_TO) { if (link_u32(c->data+1)>LINK_SEEK_MAX) return LINK_INVALID; }
            else if (n==5 && c->data[0]==LINK_VOLUME_TO)
            {
                int32_t db=(int32_t)link_u32(c->data+1);
                if (db<LINK_VOLUME_MUTE || db>0) return LINK_INVALID;
            }
            else if (n!=1 || c->data[0]<1 || c->data[0]>10) return LINK_INVALID;
            return c->control(c,c->data[0]) ? LINK_OK : LINK_EMPTY;
        case LINK_THEME:
            if (!c->theme || n>31) return LINK_INVALID;
            for (size_t i=0;i<n;i++)
            {
                unsigned ch=c->data[i];
                if ((ch<'a'||ch>'z') && (!i || ((ch<'0'||ch>'9') && ch!='_'))) return LINK_REJECTED;
            }
            *out=c->theme(c);
            return *out<=31 ? LINK_OK : LINK_REJECTED;
        case LINK_LIST: return link_list(c,n,false,out);
        case LINK_MORE: return n ? LINK_INVALID : listing(c,out);
        case LINK_PLAY:
        case LINK_ENQUEUE:
        {
            const char *name=(const char *)c->data;
            if (!c->track || !link_allowed(name,n,LINK_READABLE)) return LINK_REJECTED;
            if (!format_known(name)) return LINK_REJECTED;
            int len=snprintf(c->final,sizeof(c->final),"%s%.*s",c->root,(int)n,name);
            struct stat st;
            if (len<0 || len>=512 || !regular_parents(c->final) ||
                file_status(c->final,&st) || !S_ISREG(st.st_mode)) return LINK_DISK;
            return c->track(c,op==LINK_PLAY)?LINK_OK:LINK_EMPTY;
        }
        case LINK_PUT: return begin_file(c,true,n);
        case LINK_GET: *out=4; return begin_file(c,false,n);
        case LINK_SONG: return c->song ? c->song(c,n,out) : LINK_INVALID;
        default: return link_match(c,op,n,out);
    }
}

enum link_result link_request(link_client *c, unsigned op, size_t n, size_t *out)
{
    *out=0;
    enum link_result status=LINK_INVALID;
    if (n<=LINK_CHUNK)
    {
        c->data[n]=0;
        status=process(c,op,n,out);
    }
    if (status>=LINK_INVALID)
    {
        link_clear(c,status);
        *out=0;
    }
    return status;
}
