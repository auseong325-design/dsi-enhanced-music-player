// Simulator-only mailbox. Receives/sends unmodified TLS bytes over pipes.
// Test builds define TEST_WIFI_ADDRESS from the test ELF's symbol table.
#include "../wifi/test_bus.h"
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

class WifiBridge
{
    int output;
    bool stop=false;
    bool cancel=access("manual",F_OK)==0;
    int tap=0;
    int countdown=0,received=0,sent=0,limit=4200;
    unsigned used=0,most=0,block=0,idle=0;

    // The PC's side of a test asks for a key at its own time: a file "cue"
    // with the pad and a name. The name and the frame go to the log.
    // "cut" takes the network away, "say:KIND:VALUE" is a key for the song of the PC.
    void cue(int& pad,int frame,test_bus *b)
    {
        static int held=0,left=0;
        if (left) { pad=held; --left; return; }
        if (frame%8 || access("cue",F_OK)) return;
        char name[64]="";
        FILE *f=std::fopen("cue","r");
        if (!f) return;
        int got=std::fscanf(f,"%d %63s",&held,name);
        std::fclose(f);
        if (got!=2) return;
        unsigned kind,value;
        if (!std::strcmp(name,"cut"))
        {
            b->eof=1;
            while (read(STDIN_FILENO,b->rx,sizeof(b->rx))>0) {}
            b->incoming=0;
            b->outgoing=0;
        }
        else if (std::sscanf(name,"say:%u:%u",&kind,&value)==2) { b->value=value; b->say=kind; }
        std::fprintf(stderr,"cue %s frame=%d used=%u most=%u block=%u known=%u picture=%u lines=%u place=%u turn=%u turns=%u before=%u page=%u\n",
                     name,frame,used,most,block,b->known,b->picture,b->lines,b->place,b->turn,b->turns,b->before,b->page);
        b->turn=0;
        unlink("cue");
        if (held) left=5;
    }

public:
    WifiBridge()
    {
        static_assert(TEST_WIFI_ADDRESS>=0x02000000u &&
                      TEST_WIFI_ADDRESS+sizeof(test_bus)<0x02ff0000u &&
                      !(TEST_WIFI_ADDRESS&31u));
        // After redirection stdout and stderr share a pipe. Flush whole lines,
        // so the core's sector diagnostics never interleave with stop messages.
        std::setvbuf(stdout,nullptr,_IOLBF,0);
        output=dup(STDOUT_FILENO);
        if (output<0 || dup2(STDERR_FILENO,STDOUT_FILENO)<0 ||
            fcntl(STDIN_FILENO,F_SETFL,O_NONBLOCK)<0)
            throw std::runtime_error("fixture pipe");
        signal(SIGPIPE,SIG_IGN);
        if (FILE *f=std::fopen("limit","r"))
        {
            if (std::fscanf(f,"%d",&limit)!=1) limit=4200;
            std::fclose(f);
        }
        if (FILE *f=std::fopen("idle","r"))
        {
            if (std::fscanf(f,"%u",&idle)!=1) idle=0;
            std::fclose(f);
        }
    }

    bool tick(melonDS::DSi& console, int& pad,int frame,int& capture)
    {
        auto *b=reinterpret_cast<test_bus*>(console.MainRAM+TEST_WIFI_ADDRESS-0x02000000u);
        if (b->magic==BUS_MAGIC)
        {
            used=b->used; most=b->most; block=b->block; b->idle=idle;
            if (b->outgoing)
            {
                size_t n=b->outgoing;
                if (n>sizeof(b->tx)) throw std::runtime_error("mailbox");
                size_t offset=0;
                while (!stop && offset<n)
                {
                    ssize_t r=write(output,b->tx+offset,n-offset);
                    if (r<=0) stop=true;
                    else { offset+=r; sent+=r; }
                }
                b->outgoing=0;
            }
            if (!b->incoming && !stop)
            {
                ssize_t r=read(STDIN_FILENO,b->rx,sizeof(b->rx));
                if (r==0) stop=true;
                else if (r>0) { b->incoming=r; received+=r; }
                else if (errno!=EAGAIN && errno!=EINTR) throw std::runtime_error("read from listener");
            }
            if (stop) b->eof=1;
        }
        // Only the manual case starts with a large upload. Use ordinary
        // emulated key input to stop it after several TLS records.
        if (cancel && received>50000) { cancel=false; tap=4; }
        if (tap) { pad=1; --tap; }
        cue(pad,frame,b);
        if (stop && ++countdown>=90 && countdown<96) pad=2; // B
        if (!(frame%45) || countdown==70 || countdown==160) capture=1;
        return countdown>=180 || frame>=limit;
    }

    ~WifiBridge()
    {
        close(output);
        std::fprintf(stderr,"TLS bytes DSi->PC=%d PC->DSi=%d\n",sent,received);
        std::fprintf(stderr,"memory most=%u block=%u\n",most,block);
    }
};
