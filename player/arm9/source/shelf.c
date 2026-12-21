// Read-only media. A small recoverable record belongs to the application,
// never to the file or its directory. Keep at most 48 reading histories.
#include "shelf.h"
#include "config.h"
#include "storage.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KEPT 48
typedef struct {
    uint32_t version;
    shelf_entry_t items[KEPT];
} history_t;

_Static_assert(sizeof(shelf_entry_t)==92,"reading record ABI");

static history_t *history(char path[64])
{
    snprintf(path,64,"%s_dsimusic/reading.dat",config_root());
    history_t *h=malloc(sizeof(*h));
    if (h && (store_load(path,h,sizeof(*h),false)!=sizeof(*h) || h->version!=1))
    {
        memset(h,0,sizeof(*h));
        h->version=1;
    }
    return h;
}

static bool same(const shelf_entry_t *a,const shelf_entry_t *b)
{
    return a->size==b->size && a->content==b->content && a->path==b->path;
}

bool shelf_open(shelf_entry_t *item, const char *path, view_stream_t *file)
{
    char name[64];
    uint8_t sample[192];
    uint32_t n=file->size<sizeof(sample) ? file->size : sizeof(sample);
    if (!n || !view_read(file,0,sample,n)) return false;
    uint32_t crc=store_crc(0,sample,n);
    if (file->size>n)
    {
        if (!view_read(file,file->size-n,sample,n)) return false;
        crc=store_crc(crc,sample,n);
    }
    *item=(shelf_entry_t){.path=store_crc(0,path,strlen(path)),.size=file->size,.content=crc};
    history_t *h=history(name);
    if (!h) return false;
    for (unsigned i=0;i<KEPT;i++)
    {
        const shelf_entry_t *v=&h->items[i];
        if (same(item,v) && v->count<=SHELF_MARKS && v->turn<=2 && v->tone<=2 &&
            v->large<=1 && v->wide<=1 && v->span<=1 && v->rotation<=3)
        { *item=*v; break; }
    }
    free(h);
    return true;
}

bool shelf_save(const shelf_entry_t *item)
{
    if (!item->size) return false;
    char path[64];
    history_t *h=history(path);
    if (!h) return false;
    unsigned i=0;
    while (i<KEPT-1 && !same(item,&h->items[i]) && h->items[i].size) ++i;
    memmove(&h->items[1],h->items,i*sizeof(*item));
    h->items[0]=*item;
    bool ok=store_save(path,h,sizeof(*h));
    free(h);
    return ok;
}
