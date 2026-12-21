// Fixed-point WebM / Matroska Vorbis. One decoder, foreground only.
// The C library allocates while parsing codebooks. Keep a list for unwinding
// an interrupted setup, cap it, and forbid further allocations during audio.
#include "movie_vorbis.h"
#include "ivorbiscodec.h"
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>

typedef struct node {
    struct node *prev,*next;
    size_t size;
} node_t;

enum { MAX_HEAP=2*1024*1024, MAX_FRAME=1024, MAX_WORK=128*1024 };
static struct {
    vorbis_info info;
    vorbis_dsp_state dsp;
    vorbis_block block;
    node_t *head;
    int **columns;
    unsigned total, number;
    bool active;
    jmp_buf failure;
} sound;

void *tremor_alloc(size_t n)
{
    if (sound.active || n>MAX_HEAP-sizeof(node_t) ||
        n+sizeof(node_t)>MAX_HEAP-sound.total) longjmp(sound.failure,1);
    node_t *p=malloc(n+sizeof(node_t));
    if (!p) longjmp(sound.failure,1);
    *p=(node_t){NULL,sound.head,n};
    if (p->next) p->next->prev=p;
    sound.head=p;
    sound.total+=n+sizeof(*p);
    return p+1;
}

void tremor_free(void *ptr)
{
    if (!ptr) return;
    node_t *p=(node_t *)ptr-1;
    if (p->next) p->next->prev=p->prev;
    if (p->prev) p->prev->next=p->next;
    else sound.head=p->next;
    sound.total-=p->size+sizeof(*p);
    free(p);
}

void *tremor_calloc(size_t n,size_t width)
{
    if (width && n>MAX_HEAP/width) longjmp(sound.failure,1);
    return memset(tremor_alloc(n*width),0,n*width);
}

void *tremor_resize(void *ptr,size_t n)
{
    void *out=tremor_alloc(n);
    if (ptr)
    {
        size_t old=((node_t *)ptr)[-1].size;
        memcpy(out,ptr,old<n ? old : n);
        tremor_free(ptr);
    }
    return out;
}

int **tremor_columns(size_t count)
{
    if (count>MAX_FRAME || !sound.columns) longjmp(sound.failure,1);
    return sound.columns;
}

void movie_vorbis_close(void)
{
    while (sound.head) tremor_free(sound.head+1);
    memset(&sound,0,sizeof(sound));
}

static bool headers(uint8_t *p,unsigned n,const iso_info_t *i)
{
    if (n<3 || p[0]!=2 || p[1]!=30) return false;
    unsigned at=2,comment=0;
    do
    {
        if (at>=n) return false;
        comment+=p[at++];
    } while (p[at-1]==255);
    if (at+30+comment+7>n) return false;
    // No comment or album-art allocation is needed to decode a movie.
    static unsigned char empty[16]={3,'v','o','r','b','i','s',[15]=1};
    unsigned setup=at+30+comment;
    ogg_packet packet[3]={
        {.packet=p+at,.bytes=30,.b_o_s=1},
        {.packet=empty,.bytes=sizeof(empty),.packetno=1},
        {.packet=p+setup,.bytes=n-setup,.packetno=2}
    };
    vorbis_comment text;
    vorbis_info_init(&sound.info);
    vorbis_comment_init(&text);
    for (unsigned k=0;k<3;k++)
    {
        if (vorbis_synthesis_headerin(&sound.info,&text,packet+k)) return false;
        if (!k && (sound.info.channels!=i->channels || sound.info.rate!=i->frequency ||
                   vorbis_info_blocksize(&sound.info,1)>2*MAX_FRAME)) return false;
    }
    vorbis_comment_clear(&text);
    return !vorbis_synthesis_init(&sound.dsp,&sound.info) &&
           !vorbis_block_init(&sound.dsp,&sound.block);
}

bool movie_vorbis_open(view_stream_t *input,iso_movie_t *movie)
{
    const iso_info_t *i=&movie->info;
    if (sound.head || i->packets<2 || !i->vorbis_bytes || i->vorbis_bytes>65536 ||
        !i->channels || i->channels>2 || i->frequency<8000 || i->frequency>48000) return false;
    if (setjmp(sound.failure)) return false;
    uint8_t *private=tremor_alloc(i->vorbis_bytes);
    if (!view_read(input,i->vorbis_header,private,i->vorbis_bytes) ||
        !headers(private,i->vorbis_bytes,i)) return false;
    tremor_free(private);
    // The packet mode and type occupy at most seven bits. Resolve the
    // overlap sizes from the first bytes saved during the single file scan.
    unsigned prev=0, elapsed=0, sum=0;
    for (unsigned k=0;k<i->packets;k++)
    {
        iso_packet_t *item=&movie->audio[k];
        unsigned char first=item->size>>24;
        ogg_packet packet={.packet=&first,.bytes=1};
        long block=vorbis_packet_blocksize(&sound.info,&packet);
        if (block<64 || block>MAX_FRAME*2) return false;
        if (k>1)
        {
            elapsed+=(item->size>>16)&255;
            int expected=(uint64_t)sum*1000/i->frequency;
            if (abs((int)elapsed-expected)>4) return false;
        }
        unsigned frames=k ? (prev+block)/4 : 0;
        item->size=(item->size&65535)|(frames<<16);
        sum+=frames;
        prev=block;
    }
    sound.block.localstore=tremor_alloc(MAX_WORK);
    sound.block.localalloc=MAX_WORK;
    sound.columns=tremor_alloc(MAX_FRAME*sizeof(*sound.columns));
    sound.active=true;
    return true;
}

bool movie_vorbis_reset(void)
{
    if (!sound.active) return false;
    if (setjmp(sound.failure)) return false;
    sound.number=3;
    return !vorbis_synthesis_restart(&sound.dsp);
}

bool movie_vorbis_frame(uint8_t *data,unsigned bytes,int16_t *dst,unsigned frames)
{
    if (!sound.active || !bytes || bytes>VORBIS_PACKET || frames>MAX_FRAME) return false;
    if (setjmp(sound.failure)) return false;
    ogg_packet packet={.packet=data,.bytes=bytes,.packetno=sound.number++,.granulepos=-1};
    if (vorbis_synthesis(&sound.block,&packet) ||
        vorbis_synthesis_blockin(&sound.dsp,&sound.block)) return false;
    ogg_int32_t **pcm;
    if (vorbis_synthesis_pcmout(&sound.dsp,&pcm)!=(int)frames) return false;
    if (!frames) return true;
    for (unsigned ch=0; ch<(unsigned)sound.info.channels; ch++)
    {
        int16_t *out=dst+ch;
        for (unsigned k=0;k<frames;k++)
        {
            int sample=pcm[ch][k]>>9;
            *out=sample>32767 ? 32767 : sample< -32768 ? -32768 : sample;
            out+=sound.info.channels;
        }
    }
    return !vorbis_synthesis_read(&sound.dsp,frames);
}
