// Long-file seeks and resume. Use the ordinary engine, including the
// player's unread FIFO and EQ/queue paths. Count actual read() bytes.
#include "audio_out.h"
#include "player.h"
#include "session.h"
#include <assert.h>
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "test_sink.h"

static uint64_t read_bytes;
static long fail_after = -1;
ssize_t __real_read(int,void *,size_t);
ssize_t __wrap_read(int fd, void *p, size_t n)
{
    if (fail_after >= 0 && lseek(fd,0,SEEK_CUR) >= fail_after)
    {
        errno = EIO;
        return -1;
    }
    ssize_t got = __real_read(fd,p,n);
    if (got > 0) read_bytes += got;
    return got;
}

static decoder_t *song(const char *path, track_info_t *info)
{
    char err[128];
    decoder_t *d=decoder_open(path,info,err,sizeof(err));
    assert(d && info->rate==44100 && info->channels==2 && info->gapless);
    return d;
}

static void reject(decoder_t *d, mp3_point_t changed)
{
    assert(!mp3_restore(d,&changed));
    assert(!d->io_failed && !d->approximate);
}

static void test_file(char *name, bool vbr)
{
    track_info_t info;
    char path[256];
    snprintf(path,sizeof(path),"build/long/%s",name);
    enum { N=8192, target=44100*157+12435 };
    static int16_t ref[2*N], got[2*N], jump[2*N];
    decoder_t *d=song(path,&info);
    assert(info.vbr==vbr && info.total_frames==180*44100 && d->file_size>2500000);
    mp3_point_t b,copy;
    assert(!mp3_capture(d,target,&b));
    for (int i=0;i<target;)
    {
        int n=target-i>N ? N : target-i;
        assert(decoder_read16(d,got,n)==n);
        i+=n;
    }
    assert(decoder_read16(d,ref,N)==N);
    for (int i=0;i<7;i++) assert(decoder_read16(d,got,N)==N);
    // 1.49 s of unread data beyond the capture position. Capturing a
    // bookmark must do no I/O and must use the audible sample.
    uint64_t before=read_bytes;
    assert(mp3_capture(d,target,&b) && !b.estimated && b.sample==target && b.offset>2000000);
    assert(before==read_bytes);
    static int16_t tail[2*N];
    uint64_t last=info.total_frames-N;
    for (uint64_t i=target+8*N;i<last;)
    {
        int n=last-i>N ? N : (int)(last-i);
        assert(decoder_read16(d,got,n)==n);
        i+=n;
    }
    assert(decoder_read16(d,tail,N)==N && decoder_read16(d,got,N)==0);
    decoder_close(d);
    d=song(path,&info);
    read_bytes=0;
    assert(decoder_seek(d,last)==last);
    int tail_count=decoder_read16(d,got,N);
    fprintf(stderr,"%s tail: %d/%d frames, estimated=%d, exact PCM=%d, read=%llu B\n",name,
            tail_count,N,d->approximate,tail_count==N && !memcmp(got,tail,sizeof(tail)),(unsigned long long)read_bytes);
    assert(!d->approximate && tail_count==N && !memcmp(got,tail,sizeof(tail)) && read_bytes<200000);
    decoder_close(d);
    d=song(path,&info);
    copy=b; copy.sample++; reject(d,copy);
    copy=b; copy.ordinal+=16; reject(d,copy);
    copy=b; copy.guard++; reject(d,copy);
    copy=b; copy.estimated=1; reject(d,copy);
    copy=b; copy.offset--; reject(d,copy);
    copy=b; copy.offset=UINT32_MAX; reject(d,copy);
    copy=b; copy.sample=UINT64_MAX; reject(d,copy);
    decoder_close(d);

    d=song(path,&info);
    read_bytes=0;
    assert(mp3_restore(d,&b) && !d->approximate);
    assert(decoder_read16(d,got,N)==N && !memcmp(got,ref,sizeof(got)));
    uint64_t saved=read_bytes;
    assert(saved<=65536);
    decoder_close(d);

    d=song(path,&info);
    read_bytes=0;
    d->exact_seek=true;
    assert(decoder_seek(d,target)==target && !d->approximate);
    assert(decoder_read16(d,got,N)==N && !memcmp(got,ref,sizeof(got)));
    uint64_t scanned=read_bytes;
    read_bytes=0;
    assert(decoder_seek(d,target)==target && !d->approximate);
    assert(decoder_read16(d,got,N)==N && !memcmp(got,ref,sizeof(got)));
    assert(read_bytes<=131072);
    // Compare fresh direct jumps across a range of padding phases to a
    // trusted header walk. VBR can only jump directly near either end.
    for (int k=0;k<18;k++)
    {
        uint64_t loc = vbr ? info.total_frames - 15360u*k - N :
                             (uint64_t)44100*(8+k*10) + k*1485;
        assert(decoder_seek(d,loc)==loc && !d->approximate);
        assert(decoder_read16(d,got,N)==N);
        decoder_t *fresh=song(path,&info);
        assert(decoder_seek(fresh,loc)==loc && !fresh->approximate);
        assert(decoder_read16(fresh,jump,N)==N && !memcmp(got,jump,sizeof(got)));
        decoder_close(fresh);
    }
    decoder_close(d);

    d=song(path,&info);
    read_bytes=0;
    assert(decoder_seek(d,target)==target);
    bool estimated=d->approximate;
    assert(decoder_read16(d,jump,N)==N);
    assert(estimated || !memcmp(jump,ref,sizeof(jump)));
    uint64_t jumped=read_bytes;
    assert(jumped<=131072 && estimated==vbr);
    assert(mp3_capture(d,target,&copy) && copy.estimated==estimated);
    decoder_close(d);
    d=song(path,&info);
    d->exact_seek=true;
    if (estimated) reject(d,copy);
    d->exact_seek=false;
    assert(mp3_restore(d,&copy) && d->approximate==estimated);
    assert(decoder_read16(d,got,N)==N && !memcmp(got,jump,sizeof(got)));
    decoder_close(d);

    // An optional index uses a single aligned block per tick. Cancelling
    // or a failing scan cannot invalidate the codec or its aligned cache.
    d=song(path,&info);
    decoder_t *control=song(path,&info);
    assert(mp3_index_begin(d) && !mp3_index_begin(d));
    for (int i=0;i<6;i++) assert(mp3_index_step(d)>=0);
    mp3_index_cancel(d);
    assert(mp3_index_status(d)==SEEK_SCAN_IDLE && mp3_index_begin(d));
    fail_after=0;
    assert(mp3_index_step(d)==SEEK_SCAN_FAILED && !d->io_failed);
    fail_after=-1;
    assert(mp3_index_begin(d));
    int steps=0;
    for (int pct=0;pct<100;)
    {
        uint64_t prev=read_bytes;
        long cursor=dio_tell(d);
        int n=mp3_index_step(d);
        assert(n>=pct && n<=100 && ++steps<600 && cursor==dio_tell(d));
        assert(read_bytes>prev && read_bytes-prev<=16384);
        pct=n;
        if (!(steps%12))
        {
            assert(decoder_read16(d,got,N)==N && decoder_read16(control,jump,N)==N);
            assert(!memcmp(got,jump,sizeof(got)));
        }
    }
    assert(mp3_index_status(d)==SEEK_SCAN_DONE && !mp3_index_begin(d));
    decoder_close(control);
    read_bytes=0;
    assert(decoder_seek(d,target)==target && !d->approximate);
    assert(decoder_read16(d,got,N)==N && !memcmp(got,ref,sizeof(got)));
    assert(read_bytes<=131072);
    fprintf(stderr,"%s index: %d ticks, indexed seek %llu B, cancel + failed read + concurrent PCM OK\n",
            name,steps,(unsigned long long)read_bytes);
    decoder_close(d);

    entry_t e={name,false};
    browser_t br={.cwd="build/long/",.entries=&e,.count=1};
    uint32_t ms=(uint64_t)target*1000/44100;
    assert(player_resume_folder(&br,0,ms,&b));
    now_playing_t np;
    player_now(&np);
    assert(np.valid && np.state==PS_PAUSED && np.source_frame==target && np.pos_ms==ms && !np.approximate);
    player_toggle_pause();
    assert(player_index_begin());
    played=written-1000;
    uint64_t prior=read_bytes;
    assert(player_index_step()==0 && read_bytes==prior);
    fill();
    assert(player_index_step()>=0 && read_bytes>prior);
    player_index_cancel();
    played+=1537;
    player_now(&np);
    mp3_point_t pos;
    player_capture(&np,&pos);
    assert(pos.sample==np.source_frame && pos.sample>target && !pos.estimated);
    unsigned f=flushes;
    // Failure while validating a new start must leave the old stream
    // running, and the original queued PCM intact.
    uint64_t w=written;
    fail_after=0;
    assert(!player_resume_folder(&br,0,np.pos_ms,&pos));
    fail_after=-1;
    assert(flushes==f && written==w && player_playing());
    assert(player_index_begin());
    assert(player_resume_folder(&br,0,np.pos_ms,&pos));
    assert(player_index_status()==SEEK_SCAN_IDLE);
    player_now(&np);
    assert(np.source_frame==pos.sample && np.state==PS_PAUSED);

    printf("%s: exact walk %llu B, bookmark %llu B, jump %llu B (%s), 7 corrupt hints rejected, resume PCM and FIFO OK\n",
           name,(unsigned long long)scanned,(unsigned long long)saved,(unsigned long long)jumped,
           estimated ? "estimated" : "exact");
}

int main(void)
{
    player_init();
    test_file("cbr.mp3",false);
    test_file("vbr.mp3",true);
    puts("Long-file MP3 PASS");
    return 0;
}
