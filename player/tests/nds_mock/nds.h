// Minimal host stand-in for <nds.h>, enough to compile arm9/source/audio_out.c
// inside tests/test_spu.c. The DSP is reported as unavailable; timers, the
// ARM7 FIFO and the SPU are simulated by the test.
#ifndef NDS_MOCK_H__
#define NDS_MOCK_H__

#include <stdbool.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

#define ALIGN(n) __attribute__((aligned(n)))
#define BIT(n) (1u << (n))
#define TWL_BSS

// Timers (values produced by the simulation).
uint16_t *mock_timer_data(int n);
extern uint16_t mock_timer_cr[4];
#define TIMER_DATA(n)   (*mock_timer_data(n))
#define TIMER_CR(n)     (mock_timer_cr[n])
#define TIMER_ENABLE    BIT(7)
#define TIMER_IRQ_REQ   BIT(6)
#define TIMER_CASCADE   BIT(2)
#define TIMER_DIV_64    1
#define ClockDivider_256 2
#define TIMER_FREQ_256(f) (-(int)(33513982 / 256 / (f)))
static inline void timerStart(int t, int div, int ticks, void (*fn)(void)) { (void)t; (void)div; (void)ticks; (void)fn; }
static inline void timerStop(int t) { (void)t; }

#define IRQ_TIMER2 BIT(5)
void irqSet(uint32_t irq, void (*fn)(void));
void irqEnable(uint32_t irq);
void irqDisable(uint32_t irq);
static inline int enterCriticalSection(void) { return 0; }
static inline void leaveCriticalSection(int old) { (void)old; }
#ifdef MUSIC_TEST_SPU
extern uint64_t spu_test_flush;
static inline void DC_FlushRange(const void *p, uint32_t n) { (void)p; spu_test_flush+=n; }
#else
static inline void DC_FlushRange(const void *p, uint32_t n) { (void)p; (void)n; }
#endif
static inline void *memUncached(void *address) { return address; }
#ifdef MUSIC_UI_TEST
extern uint32_t test_timing;
static inline uint32_t cpuGetTiming(void) { return test_timing; }
#else
static inline uint32_t cpuGetTiming(void) { return 0; }
#endif
void swiWaitForVBlank(void);

// Sound / FIFO.
static inline void soundEnable(void) {}
static inline void soundDisable(void) {}
static inline void soundExtSetFrequency(int f) { (void)f; }
static inline void soundExtSetRatio(int r) { (void)r; }
#define FIFO_USER_01 8
bool fifoSendDatamsg(int ch, int bytes, u8 *data);
bool fifoCheckValue32(int ch);
uint32_t fifoGetValue32(int ch);

// DSP (always reported as failing to load).
#define DSP_EXEC_OK 0
static inline int dspExecuteDefaultTLF(const void *tlf) { (void)tlf; return -1; }
static inline bool dspReceiveDataReady(int i) { (void)i; return false; }
static inline uint16_t dspReceiveData(int i) { (void)i; return 0; }
static inline void dspPowerOff(void) {}
static inline void dspFifoWriteData(const uint16_t *s, uint16_t a, int n) { (void)s; (void)a; (void)n; }
static inline void dspFifoRecv(int m, uint16_t a, bool f, uint16_t *d, bool g, int n, int l)
{ (void)m; (void)a; (void)f; (void)g; (void)l; for (int i = 0; i < n; i++) d[i] = 0; }
static volatile uint16_t mock_dsp_reg;
#define REG_DSP_PSTS    mock_dsp_reg
#define REG_DSP_PDATA   mock_dsp_reg
#define DSP_PSTS_RD_FIFO_READY 0
#define DSP_PCFG_MEMSEL_DATA 0
#define DSP_PCFG_RLEN_16 0

#define BUS_CLOCK 33513982u
#ifdef MUSIC_UI_TEST
#include "cover_gl.h"
enum { KEY_A=1, KEY_B=2, KEY_SELECT=4, KEY_START=8, KEY_RIGHT=16, KEY_LEFT=32,
       KEY_UP=64, KEY_DOWN=128, KEY_R=256, KEY_L=512, KEY_X=1024, KEY_Y=2048,
       KEY_TOUCH=4096, KEY_LID=8192, POWER_2D_A=1, POWER_2D_B=2, PM_BACKLIGHT_TOP=4, PM_BACKLIGHT_BOTTOM=8,
       BATTERY_LEVEL_MASK=15, BATTERY_CHARGER_CONNECTED=16 };
typedef struct { int px, py; } touchPosition;
extern unsigned test_scanline;
#define REG_VCOUNT test_scanline
extern touchPosition test_touch;
extern uint32_t test_power;
extern volatile unsigned int prof_acc[];
uint16_t *bgGetGfxPtr(int screen);
static inline void touchRead(touchPosition *p) { *p=test_touch; }
extern unsigned test_keys_down;
static inline uint32_t keysDown(void) { return test_keys_down; }
static inline uint32_t keysHeld(void) { return 0; }
static inline uint32_t keysCurrent(void) { return 0; }
static inline uint32_t presses_now(void) { return 0; }        // arm9/source/presses.c
static inline void scanKeys(void) {}
static inline void powerOff(int b) { test_power &= ~b; }
static inline void powerOn(int b) { test_power |= b; }
static inline unsigned systemSetBacklightLevel(unsigned n) { return n; }
static inline uint32_t getBatteryLevel(void) { return 12; }
#else
enum { KEY_B=2, KEY_LID=8192 };
static inline uint32_t keysCurrent(void) { return 0; }
static inline uint32_t presses_now(void) { return 0; }        // arm9/source/presses.c
#endif
#endif // NDS_MOCK_H__
