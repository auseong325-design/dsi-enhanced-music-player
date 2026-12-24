// Native NTR (Nintendo DS) harness for the DS Music ROM on the pinned
// melonDS core. Uses the NDS console class (ConsoleType 0), the built-in
// NTR FreeBIOS and generated NDS firmware, and a homebrew Slot-1 card whose
// SD image melonDS reaches through its DLDI driver. No DSi, no network, no
// BIOS or firmware dumps. All files are local to the working directory.
//
// usage: run [card|readonly|nocard]     (in the working directory)
//   card      read/write card from sd/ (default)
//   readonly  the same card; the driver refuses every write
//   nocard    no card in the slot: the ROM keeps its unpatched DLDI stub
// Every run is a cold boot. The card image is rebuilt from sd/ and written
// back to it on exit, so consecutive runs act like power cycles.
//
// Inputs:  ds_music.nds, sd/ (card contents), sequence.txt
//          (one line per frame: pad lid x y capture; x < 0 = no touch)
// Outputs: out.s16 (stereo s16 at 33513982/1024 Hz), frames.txt,
//          probe.txt (player probe every 15 frames and on captures; text
//          fields last, bytes up to space and DEL replaced by '_'),
//          shot-N.raw (top + bottom, 256x192 BGRA each), sd/ written back.
#include "Args.h"
#include "NDS.h"
#include "NDSCart.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace melonDS;

static std::vector<u8> read(const char *name)
{
    std::ifstream f(name, std::ios::binary);
    if (!f) return {};
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

// Must match probe_t in player/ntr/arm9/main.c (words, then path and title).
static const char *const fields[] = {
    "magic0", "magic1", "version", "dsi_mode", "card_ok", "state", "elapsed_ms", "duration_ms",
    "rate", "channels", "bits", "serial", "order", "count", "underruns", "ack_timeouts",
    "decode_errors", "open_failures", "level", "level_min", "cpu_decode", "cpu_ui",
    "max_step_us", "max_ui_us", "max_io_us", "heap_used", "heap_peak", "bad_frames",
    "list_kind", "list_count", "cursor", "list_serial", "ui_frames", "volume", "palette",
    "english", "direct", "timer", "played", "written", "loops", "saves", "save_failures", "lid",
    "cpu_dec", "cpu_filter", "cpu_out", "cpu_open", "max_dec_us", "max_filter_us", "max_out_us",
    "max_open_us",
};
constexpr int NFIELDS = sizeof(fields) / sizeof(fields[0]);
// Words appended behind the two text fields.
static const char *const more[] = {
    "list_top", "row_flags", "fav_count", "scan_seen", "scan_frames", "save_state",
    "drawer", "note",
};
constexpr int NMORE = sizeof(more) / sizeof(more[0]);
constexpr int PATH = 160, TITLE = 64;

static u32 find_probe(NDS &nds)
{
    for (u32 off = 0; off + 8 <= 0x400000; off += 4)
    {
        u32 a, b;
        std::memcpy(&a, nds.MainRAM + off, 4);
        std::memcpy(&b, nds.MainRAM + off + 4, 4);
        if (a == 0x5052544E && b == 0x45424F52) return off;
    }
    return UINT32_MAX;
}

int main(int argc, char **argv)
{
    std::string mode = argc > 1 ? argv[1] : "card";
    if (mode != "card" && mode != "readonly" && mode != "nocard") return 2;
    auto rom = read("ds_music.nds");
    if (rom.size() < 0x200) return 2;
    NDSArgs cfg;                    // NTR FreeBIOS + generated NDS firmware
    cfg.JIT = std::nullopt;
    cfg.OutputSampleRate = 33513982.0 / 1024.0;
    NDSCart::NDSCartArgs args;
    if (mode != "nocard")
        args.SDCard = FATStorageArgs{"slot.img", 256u << 20, mode == "readonly", "sd"};
    auto cart = NDSCart::ParseROM(rom.data(), rom.size(), nullptr, std::move(args));
    if (!cart || cart->GetHeader().UnitCode != 0 || cart->Type() != NDSCart::Homebrew) return 3;
    auto console = std::make_unique<NDS>(std::move(cfg), nullptr);
    if (console->ConsoleType != 0) return 3;
    console->Reset();
    console->SetNDSCart(std::move(cart));
    console->SetupDirectBoot("ds_music.nds");
    int date[6];                    // CLOCK="2026 10 9 21 30 0"; without it the emulated chip starts in 2000
    if (const char *text = std::getenv("CLOCK"))
        if (std::sscanf(text, "%d %d %d %d %d %d", date, date + 1, date + 2, date + 3, date + 4, date + 5) == 6)
            console->RTC.SetDateTime(date[0], date[1], date[2], date[3], date[4], date[5]);
    console->Start();

    std::ofstream pcm("out.s16", std::ios::binary);
    std::ofstream timing("frames.txt");
    std::ofstream probe("probe.txt");
    probe << "frame";
    for (auto f : fields) probe << " " << f;
    for (auto f : more) probe << " " << f;
    probe << " path title\n";
    std::ifstream sequence("sequence.txt");
    // The picture at the start is the business of test_opening.py. For every
    // other test B ends it, and the frames count from where the player comes
    // up in as many of them as it did without a picture.
    for (int i = std::getenv("OPENING") ? 22 : 0; i < 22; i++)
    {
        console->SetKeyMask(0xFFFu ^ (i >= 12 && i < 16 ? 2 : 0));
        console->RunFrame();
        s16 out[4096];
        console->SPU.ReadOutput(out, 2048);
    }
    int pad, lid, x, y, capture;
    int frames = 0, total = 0;
    bool closed = false, touched = false;
    u32 probe_at = UINT32_MAX;
    while (sequence >> pad >> lid >> x >> y >> capture)
    {
        if (!console->IsRunning() || frames >= 108000 || (pad & ~0xfff) || x >= 256 || y >= 192)
            return 4;
        console->SetKeyMask(0xFFFu ^ pad);
        if (lid != closed)
        {
            closed = lid != 0;
            console->SetLidClosed(closed);
        }
        if (x >= 0) console->TouchScreen(x, y);
        else if (touched) console->ReleaseScreen();
        touched = x >= 0;
        console->RunFrame();
        s16 out[4096];
        int n = console->SPU.ReadOutput(out, 2048);
        if (n < 0 || n > 2048) return 6;
        pcm.write((char *)out, 4 * n);
        total += n;
        timing << total << "\n";
        if (probe_at == UINT32_MAX && frames % 30 == 29) probe_at = find_probe(*console);
        if (probe_at != UINT32_MAX && (frames % 15 == 0 || capture))
        {
            const u8 *p = console->MainRAM + probe_at;
            probe << frames;
            for (int i = 0; i < NFIELDS; i++)
            {
                u32 v;
                std::memcpy(&v, p + 4 * i, 4);
                probe << " " << v;
            }
            for (int i = 0; i < NMORE; i++)
            {
                u32 v;
                std::memcpy(&v, p + 4 * NFIELDS + PATH + TITLE + 4 * i, 4);
                probe << " " << v;
            }
            // The text is passed on byte for byte (a reader that decodes it
            // strictly then proves it is well-formed UTF-8); only bytes that
            // would break the one-line, space-separated format are replaced.
            char path[PATH + 1] = {}, title[TITLE + 1] = {};
            std::memcpy(path, p + 4 * NFIELDS, PATH);
            std::memcpy(title, p + 4 * NFIELDS + PATH, TITLE);
            for (char *s : {path, title})
                for (char *c = s; *c; c++) if ((unsigned char)*c <= ' ' || *c == 0x7F) *c = '_';
            probe << " " << (path[0] ? path : "-") << " " << (title[0] ? title : "-") << "\n";
        }
        if (capture)
        {
            void *screens[2];
            if (!console->GPU.GetFramebuffers(&screens[0], &screens[1])) return 5;
            std::ofstream pixels("shot-" + std::to_string(frames) + ".raw", std::ios::binary);
            for (auto screen : screens) pixels.write((char *)screen, 256 * 192 * 4);
            if (!pixels) return 7;
        }
        frames++;
    }
    if (std::getenv("RAM"))         // For a look at the memory afterwards
    {
        std::ofstream("ram.bin", std::ios::binary).write((char *)console->MainRAM, 4 << 20);
        std::ofstream("dtcm.bin", std::ios::binary).write((char *)console->ARM9.DTCM, 16384);
        std::ofstream r("regs.txt");
        r << std::hex << "cpsr " << console->ARM9.CPSR << "\nr";
        for (u32 v : console->ARM9.R) r << " " << v;
        r << "\nabort sp lr spsr";
        for (u32 v : console->ARM9.R_ABT) r << " " << v;
        r << "\nundefined sp lr spsr";
        for (u32 v : console->ARM9.R_UND) r << " " << v;
        r << "\nsupervisor sp lr spsr";
        for (u32 v : console->ARM9.R_SVC) r << " " << v;
        r << "\n";
    }
    console->Stop(Platform::StopReason::External);
    std::fprintf(stderr, "frames=%d samples=%d probe=%08x pc=%08x lr=%08x\n", frames, total, probe_at,
                 console->ARM9.R[15], console->ARM9.R[14]);
    console.reset();    // writes the card back to sd/
    pcm.close();
    timing.close();
    probe.close();
    return sequence.eof() && frames > 0 && pcm && timing && probe ? 0 : 8;
}
