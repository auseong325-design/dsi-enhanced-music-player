// The stylus while a drawing page is open (pen_ipc.h, pen_filter.h).
//
// The panel then belongs to this file: the regular input would read it a
// second time, and on a DSi the later of two close readings finds nothing.
// The same position goes to the ring of the page and, with the buttons, to
// the regular input of the ARM9.
//
// The toys keep time by their ring: for them 240 positions a second go out
// at even distances, on a curve through the readings, also while nothing
// touches the panel.
#include <nds.h>
#include <nds/fifomessages.h>
#include "pen_curve.h"
#include "pen_filter.h"
#include "pen_ipc.h"
#include "pen.h"

// Between the VBlank readings (line 192): one half way on a DSi, four on a
// DS, whose panel measures when it is asked.
static const uint8_t lines[4] = {30, 96, 162, 228};
enum { HALF_WAY = 60 };
enum { READ = 1, TICK = 2 };
static const struct { uint8_t at, what; } even_dsi[5] = {{30, TICK}, {HALF_WAY, READ}, {96, TICK}, {162, TICK}, {228, TICK}},
                                          even_ds[4] = {{30, READ | TICK}, {96, READ | TICK}, {162, READ | TICK}, {228, READ | TICK}};
static pen_ring_t *ring;
static unsigned step;
static bool even;                   // the toys' way
static pen_curve_t curve;
static struct { uint16_t x, y; bool down; } way[16], now;   // positions on their way, one for every tick
static unsigned way_in, way_out;
static bool codec, slow;            // slow: this chip has one reading a frame
static pen_filter_t filter;
static pen_pace_t pace;

static void put(int x, int y, int flags)
{
    pen_ring_t *r = ring;
    uint32_t head = r->head;
    volatile pen_raw_t *s = &r->s[head % PEN_RING];
    u16 px = 0, py = 0;
    if (x) touchApplyCalibration(x, y, &px, &py);
    s->rawx = x;
    s->rawy = y;
    s->px = (px & 255) | flags;
    s->py = py;
    r->per = filter.per;
    r->head = head + 1;
}

static void on_way(int x, int y, bool down, bool start)
{
    (void)start;
    if (way_in - way_out == 16) way_out++;
    way[way_in & 15].x = x >> 4;
    way[way_in & 15].y = y >> 4;
    way[way_in++ & 15].down = down;
}

static void tick(void)
{
    // A hand that rests sends nothing new; one that is quicker than the ticks is caught up with.
    for (int n = way_in - way_out > 5 ? 2 : 1; n && way_in != way_out; n--)
    {
        now = way[way_out++ & 15];
        if (!now.down) break;
    }
    const uint32_t head = ring->head;
    volatile pen_raw_t *s = &ring->s[head % PEN_RING];
    s->rawx = s->rawy = 0;
    s->px = (now.x & 255) | (now.down ? PEN_DOWN : 0);
    s->py = now.y;
    ring->per = filter.per;
    ring->head = head + 1;
}

static void read_panel(void)
{
    touchRawArray data;
    int noise = 0, x = 0, y = 0;
    bool full = touchPenDown() && touchReadData(&data);
    if (full)
    {
        x = pen_middle(data.rawX, &noise);
        y = pen_middle(data.rawY, &noise);
    }
    pen_found_t f = pen_filter(&filter, full, x, y, noise);
    if (filter.per == 2 && pen_too_quick(&pace, full, &f)) { slow = true; filter.per = 1; }
    if (even)
    {
        curve.per = filter.per;
        for (int i = 0; i < f.n; i++)
        {
            u16 px, py;
            touchApplyCalibration(f.x[i], f.y[i], &px, &py);
            pen_curve_add(&curve, px * 16 + 8, py * 16 + 8, f.faint, on_way);
        }
        if (f.left) pen_curve_lift(&curve, on_way);
        return;
    }
    for (int i = 0; i < f.n; i++) put(f.x[i], f.y[i], PEN_DOWN | (f.faint ? PEN_FAINT : 0));
    if (f.left) put(filter.x, filter.y, 0);
}

static void even_line(void)
{
    const int what = codec ? even_dsi[step].what : even_ds[step].what;
    step = (step + 1) % (codec ? 5 : 4);
    SetYtrigger(codec ? even_dsi[step].at : even_ds[step].at);
    if (!ring) return;
    int old = enterCriticalSection();
    if ((what & READ) && !(codec && (slow || !pen_half_way(&pace, filter.down))) && !(REG_SPICNT & SPI_BUSY)) read_panel();
    if (what & TICK) tick();
    leaveCriticalSection(old);
}

static void pen_line(void)
{
    if (even) { even_line(); return; }
    if (!codec)
    {
        step = (step + 1) & 3;
        SetYtrigger(lines[step]);
    }
    // Somebody is in the middle of a transfer: skip this one.
    if (!ring || (codec && (slow || !pen_half_way(&pace, filter.down))) || (REG_SPICNT & SPI_BUSY)) return;
    int old = enterCriticalSection();
    read_panel();
    leaveCriticalSection(old);
}

void pen_input(void)
{
    if (!ring) { inputGetAndSend(); return; }
    if (pace.rest) pace.rest--;
    read_panel();
    FifoMessage msg = {0};
    u16 keys = REG_KEYXY & ~KEYXY_TOUCH;
    if (filter.down)
    {
        msg.SystemInput.touch.rawx = filter.x;
        msg.SystemInput.touch.rawy = filter.y;
        touchApplyCalibration(filter.x, filter.y, &msg.SystemInput.touch.px, &msg.SystemInput.touch.py);
    }
    else keys |= KEYXY_TOUCH;
    msg.SystemInput.keys = keys;
    msg.type = SYS_INPUT_MESSAGE;
    fifoSendDatamsg(FIFO_SYSTEM, sizeof(msg), (u8 *)&msg);
}

static void pen_message(u32 value, void *userdata)
{
    (void)userdata;
    irqDisable(IRQ_VCOUNT);
    ring = NULL;
    even = value & PEN_EVEN;
    value &= ~(u32)PEN_EVEN;
    if (!value || !pen_ring_valid(value)) return;
    codec = cdcIsAvailable();
    pen_filter_start(&filter, !codec ? 5 : slow ? 1 : 2);
    pace = (pen_pace_t){0};
    curve = (pen_curve_t){.per = 1, .quick = true};
    way_in = way_out = 0;
    now.down = false;
    ring = (pen_ring_t *)value;
    step = 0;
    SetYtrigger(codec && !even ? HALF_WAY : lines[0]);
    irqSet(IRQ_VCOUNT, pen_line);
    irqEnable(IRQ_VCOUNT);
}

void pen_init(void) { fifoSetValue32Handler(PEN_FIFO_CHANNEL, pen_message, NULL); }
