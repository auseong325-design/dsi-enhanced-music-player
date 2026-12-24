// Headless test adapter for the upstream melonDS core. All storage is local
// to the fixture directory. No network or firmware saves. The microphone hears
// a steady tone and the cameras see a drawn scene, or the outer one the picture
// camera0.pgm and the inner one camera1.pgm of the fixture directory.
#include "Platform.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <mutex>
#include <semaphore>
#include <thread>
#include <unistd.h>
#include <vector>

namespace melonDS::Platform {
namespace fs = std::filesystem;
void SignalStop(StopReason why,void*) { std::fprintf(stderr,"stopped %d\n",why); }
void Log(LogLevel level,const char *fmt,...)
{
    if (level < Warn) return;
    static std::atomic<unsigned> count{0};
    if (++count > 100) return;
    va_list args;
    va_start(args,fmt);
    std::vfprintf(stderr,fmt,args);
    va_end(args);
}
struct FileHandle { std::FILE *file; };
static bool local(const std::string& path)
{
    const auto p = fs::path(path);
    if (p.is_absolute() || path.empty()) return false;
    for (const auto& e : p) if (e=="..") return false;
    return true;
}
std::string GetLocalFilePath(const std::string& name) { return name; }
FileHandle *OpenFile(const std::string& path, FileMode mode)
{
    if (!local(path)) return nullptr;
    bool exists=fs::exists(path);
    if (!exists && (mode & NoCreate)) return nullptr;
    const char *flags = !(mode & Write) ? "rb" : mode & Append ? "a+b" :
                        exists && (mode & Preserve) ? "r+b" : "w+b";
    std::FILE *f=std::fopen(path.c_str(),flags);
    return f ? new FileHandle{f} : nullptr;
}
FileHandle *OpenLocalFile(const std::string& name,FileMode mode) { return OpenFile(name,mode); }
bool FileExists(const std::string& name) { return local(name) && fs::exists(name); }
bool LocalFileExists(const std::string& name) { return FileExists(name); }
bool CheckFileWritable(const std::string& name) { return local(name) && (!fs::exists(name) || access(name.c_str(),W_OK)==0); }
bool CheckLocalFileWritable(const std::string& name) { return CheckFileWritable(name); }
bool CloseFile(FileHandle *f) { if (!f) return false; bool ok=!std::fclose(f->file); delete f; return ok; }
bool IsEndOfFile(FileHandle *f) { return std::feof(f->file); }
bool FileReadLine(char *p,int n,FileHandle *f) { return std::fgets(p,n,f->file)!=nullptr; }
u64 FilePosition(FileHandle *f) { return std::ftell(f->file); }
bool FileSeek(FileHandle *f,s64 off,FileSeekOrigin origin)
{
    int whence=origin==FileSeekOrigin::Start ? SEEK_SET : origin==FileSeekOrigin::Current ? SEEK_CUR : SEEK_END;
    return std::fseek(f->file,off,whence)==0;
}
void FileRewind(FileHandle *f) { std::rewind(f->file); }
u64 FileRead(void *p,u64 size,u64 n,FileHandle *f) { return std::fread(p,size,n,f->file); }
bool FileFlush(FileHandle *f) { return !std::fflush(f->file); }
u64 FileWrite(const void *p,u64 size,u64 n,FileHandle *f) { return std::fwrite(p,size,n,f->file); }
u64 FileWriteFormatted(FileHandle *f,const char *fmt,...)
{
    va_list args;
    va_start(args,fmt);
    int n=std::vfprintf(f->file,fmt,args);
    va_end(args);
    return n;
}
u64 FileLength(FileHandle *f)
{
    long pos=std::ftell(f->file);
    std::fseek(f->file,0,SEEK_END);
    long len=std::ftell(f->file);
    std::fseek(f->file,pos,SEEK_SET);
    return len;
}
struct Thread { std::thread t; };
Thread *Thread_Create(std::function<void()> task) { return new Thread{std::thread(std::move(task))}; }
void Thread_Wait(Thread *t) { if (t->t.joinable()) t->t.join(); }
void Thread_Free(Thread *t) { if (t) Thread_Wait(t); delete t; }
struct Semaphore { std::counting_semaphore<> s{0}; };
Semaphore *Semaphore_Create() { return new Semaphore; }
void Semaphore_Free(Semaphore *s) { delete s; }
void Semaphore_Reset(Semaphore *s) { while (s->s.try_acquire()) {} }
void Semaphore_Wait(Semaphore *s) { s->s.acquire(); }
bool Semaphore_TryWait(Semaphore *s,int ms) { return s->s.try_acquire_for(std::chrono::milliseconds(ms)); }
void Semaphore_Post(Semaphore *s,int n) { s->s.release(n); }
struct Mutex { std::mutex m; };
Mutex *Mutex_Create() { return new Mutex; }
void Mutex_Free(Mutex *m) { delete m; }
void Mutex_Lock(Mutex *m) { m->m.lock(); }
void Mutex_Unlock(Mutex *m) { m->m.unlock(); }
bool Mutex_TryLock(Mutex *m) { return m->m.try_lock(); }
void Sleep(u64 us) { std::this_thread::sleep_for(std::chrono::microseconds(us)); }
u64 GetUSCount()
{
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}
u64 GetMSCount() { return GetUSCount()/1000; }
void WriteNDSSave(const u8*,u32,u32,u32,void*) {}
void WriteGBASave(const u8*,u32,u32,u32,void*) {}
void WriteFirmware(const Firmware&,u32,u32,void*) {}
void WriteDateTime(int,int,int,int,int,int,void*) {}
void MP_Begin(void*) {}
void MP_End(void*) {}
int MP_SendPacket(u8*,int,u64,void*) { return 0; }
int MP_RecvPacket(u8*,u64*,void*) { return 0; }
int MP_SendCmd(u8*,int,u64,void*) { return 0; }
int MP_SendReply(u8*,int,u64,u16,void*) { return 0; }
int MP_SendAck(u8*,int,u64,void*) { return 0; }
int MP_RecvHostPacket(u8*,u64*,void*) { return 0; }
u16 MP_RecvReplies(u8*,u64,u16,void*) { return 0; }
int Net_SendPacket(u8*,int,void*) { return 0; }
int Net_RecvPacket(u8*,void*) { return 0; }
void Camera_Start(int,void*) {}
void Camera_Stop(int,void*) {}
// A grey picture of 640 x 480, or nothing.
static std::vector<u8> photo(const char *name)
{
    std::vector<u8> grey(640 * 480);
    std::FILE *f = std::fopen(name, "rb");
    int w = 0, h = 0, top = 0;
    const bool good = f && std::fscanf(f, "P5 %d %d %d", &w, &h, &top) == 3 && w == 640 && h == 480 && top == 255
        && std::fgetc(f) == '\n' && std::fread(grey.data(), 1, grey.size(), f) == grey.size();
    if (f) std::fclose(f);
    if (!good) grey.clear();
    return grey;
}
// A soft gradient with stripes below and a red disc that moves on with every
// frame. The inner camera has another sky.
static int scene(int num, int x, int y, int w, int h, int tick, int c)
{
    static const std::vector<u8> photos[2] = {photo("camera0.pgm"), photo("camera1.pgm")};
    if (const std::vector<u8> &p = photos[num & 1]; !p.empty()) return p[y * 480 / h * 640 + x * 640 / w];
    static const int disc[3] = {230, 80, 60};
    const int dx = x - w / 2 - tick % 40, dy = y - h / 2;
    if (dx * dx + dy * dy < w * w / 36) return disc[c];
    if (y > h * 3 / 4 && ((x >> 2) & 1)) return 40;
    return c == 0 ? 80 + x * 120 / w : c == 1 ? 120 + y * 100 / h : num ? 90 : 200;
}
void Camera_CaptureFrame(int num,u32 *frame,int w,int h,bool yuv,void*)
{
    static int tick;
    tick++;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x += yuv ? 2 : 1)
        {
            int p[2][3], l[2];
            for (int k = 0; k < 2; k++)
            {
                for (int c = 0; c < 3; c++) p[k][c] = scene(num, x + k, y, w, h, tick, c);
                l[k] = (77 * p[k][0] + 150 * p[k][1] + 29 * p[k][2]) >> 8;
            }
            const int *q = p[0];
            if (!yuv) { frame[y * w + x] = 0xff000000u | q[0] << 16 | q[1] << 8 | q[2]; continue; }
            const int u = ((-43 * q[0] - 85 * q[1] + 128 * q[2]) >> 8) + 128;
            const int v = ((128 * q[0] - 107 * q[1] - 21 * q[2]) >> 8) + 128;
            frame[(y * w + x) / 2] = u32(l[0]) | u32(u & 255) << 8 | u32(l[1]) << 16 | u32(v & 255) << 24;
        }
}
void Mic_Start(void*) {}
void Mic_Stop(void*) {}
// mic.raw beside the card, over and over; without it
// 625 Hz: a missing or doubled sample shows as a jump of its phase.
int Mic_ReadInput(s16 *samples,int n,void*)
{
    static double at;
    static size_t next;
    static const std::vector<s16> heard = [] {
        std::vector<s16> v;
        if (FILE *f = fopen("mic.raw", "rb"))
        {
            s16 x;
            while (fread(&x, 2, 1, f) == 1) v.push_back(x);
            fclose(f);
        }
        return v;
    }();
    if (!heard.empty())
    {
        for (int i = 0; i < n; i++) samples[i] = heard[next++ % heard.size()];
        return n;
    }
    for (int i = 0; i < n; i++, at += 2 * M_PI * 625 / (33513982.0 / 704)) samples[i] = s16(std::lrint(9000 * std::sin(at)));
    return n;
}
AACDecoder *AAC_Init() { return nullptr; }
void AAC_DeInit(AACDecoder*) {}
bool AAC_Configure(AACDecoder*,int,int) { return false; }
bool AAC_DecodeFrame(AACDecoder*,const void*,int,void*,int) { return false; }
bool Addon_KeyDown(KeyType,void*) { return false; }
void Addon_RumbleStart(u32,void*) {}
void Addon_RumbleStop(void*) {}
float Addon_MotionQuery(MotionQueryType,void*) { return 0; }
DynamicLibrary *DynamicLibrary_Load(const char*) { return nullptr; }
void DynamicLibrary_Unload(DynamicLibrary*) {}
void *DynamicLibrary_LoadFunction(DynamicLibrary*,const char*) { return nullptr; }
}
