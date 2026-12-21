// Headless test adapter for the upstream melonDS core. All storage is local
// to the fixture directory. No network, microphone, camera or firmware saves.
#include "Platform.h"
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <mutex>
#include <semaphore>
#include <thread>
#include <unistd.h>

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
void Camera_CaptureFrame(int,u32*,int,int,bool,void*) {}
void Mic_Start(void*) {}
void Mic_Stop(void*) {}
int Mic_ReadInput(s16*,int,void*) { return 0; }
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
