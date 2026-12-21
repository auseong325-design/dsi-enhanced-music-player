// Simulator-only mailbox. Receives/sends unmodified TLS bytes over pipes.
// Test builds define TEST_WIFI_ADDRESS from the test ELF's symbol table.
#include "../wifi/test_bus.h"
#include <csignal>
#include <fcntl.h>
#include <unistd.h>

class WifiBridge
{
    int output;
    bool stop=false;
    bool cancel=access("manual",F_OK)==0;
    int tap=0;
    int countdown=0,received=0,sent=0;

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
    }

    bool tick(melonDS::DSi& console, int& pad,int frame,int& capture)
    {
        auto *b=reinterpret_cast<test_bus*>(console.MainRAM+TEST_WIFI_ADDRESS-0x02000000u);
        if (b->magic==BUS_MAGIC)
        {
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
        if (stop && ++countdown>=90 && countdown<96) pad=2; // B
        if (!(frame%45) || countdown==70 || countdown==160) capture=1;
        return countdown>=180 || frame>=4200;
    }

    ~WifiBridge()
    {
        close(output);
        std::fprintf(stderr,"TLS bytes DSi->PC=%d PC->DSi=%d\n",sent,received);
    }
};
