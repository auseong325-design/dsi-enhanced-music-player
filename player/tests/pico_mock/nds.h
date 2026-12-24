#pragma once
#include <stdint.h>
#include <stdbool.h>
typedef uint32_t u32;
#define FIFO_USER_02 9
#define SCFG_MC_EJECTED 1
#define SCFG_MC_PWR_MASK 12
#define SCFG_MC_PWR_ON 8
extern unsigned REG_SCFG_MC;
void swiWaitForVBlank(void);
bool fifoSendValue32(unsigned id, uint32_t value);

#ifdef ARM7
#define TIMER_CASCADE 4
#define TIMER_DIV_64 1
#define TIMER_ENABLE 128
extern uint16_t timer_data[4],timer_cr[4];
#define TIMER_CR(i) timer_cr[i]
// Timer 2 paces the cartridge commands: it moves while it is being read.
uint16_t *mock_timer(unsigned i);
#define TIMER_DATA(i) (*mock_timer(i))
#define IRQ_CARD_LINE (1u<<20)
#define IRQ_VBLANK 1
#define IRQ_RECV_FIFO (1u<<18)
#define INTRWAIT_KEEP_FLAGS 0
#define CARD_SPI_ENABLE (1u<<13)
#define CARD_IRQ (1u<<14)
#define CARD_ENABLE (1u<<15)
#define CARD_nRESET (1u<<29)
#define CARD_SEC_CMD (1u<<22)
#define CARD_SEC_EN (1u<<14)
#define CARD_SEC_DAT (1u<<13)
#define CARD_BUSY (1u<<31)
#define CARD_ACTIVATE CARD_BUSY
#define CARD_WR (1u<<30)
#define CARD_DATA_READY (1u<<23)
#define CARD_BLK_SIZE(n) ((n)<<24)
#define CARD_DELAY2(n) ((n)<<16)
#define DMA_ENABLE (1u<<31)
#define DMA_BUSY DMA_ENABLE
#define DMA_START_CARD (2u<<28)
#define DMA_32_BIT (1u<<26)
#define DMA_REPEAT (1u<<25)
#define DMA_SRC_FIX (1u<<24)
#define DMA_DST_FIX (1u<<22)
extern uintptr_t dma_src[4],dma_dest[4];
extern uint32_t dma_cr[4];
extern uint8_t REG_CARD_COMMAND[8];
extern uint16_t REG_AUXSPICNT;
extern uint32_t REG_CARD_DATA_RD;
extern uint8_t channel_volume[3];
#define SCHANNEL_VOL(i) channel_volume[i]
uint32_t *mock_rom(void);
#define REG_ROMCTRL (*mock_rom())
#define REG_DMA_SRC(i) dma_src[i]
#define REG_DMA_DEST(i) dma_dest[i]
#define REG_DMA_CR(i) dma_cr[i]
void irqSet(unsigned irq,void (*fn)(void));
void irqEnable(unsigned irq);
void irqDisable(unsigned irq);
void swiIntrWait(unsigned mode,unsigned flags);
// The power chip and its interrupt.
#define IRQ_I2C (1u<<6)
#define I2C_PM 0x4a
extern uint32_t REG_AUXIE;
static inline void irqEnableAUX(unsigned irq) { REG_AUXIE|=irq; }
static inline void irqDisableAUX(unsigned irq) { REG_AUXIE&=~irq; }
static inline bool isDSiMode(void) { return true; }
uint8_t i2cReadRegister(uint8_t device,uint8_t reg);
uint8_t i2cWriteRegister(uint8_t device,uint8_t reg,uint8_t value);
void fifoSetValue32Handler(unsigned id,void (*fn)(u32,void*),void *context);
static inline int enterCriticalSection(void) { return 0; }
static inline void leaveCriticalSection(int s) { (void)s; }
#else
#define KEY_A 1
#define KEY_B 2
#define KEY_SELECT (1u<<2)
#define KEY_START (1u<<3)
#define KEY_R (1u<<8)
#define KEY_Y (1u<<11)
#define KEY_X (1u<<10)
#define KEY_RIGHT (1u<<4)
#define KEY_LEFT (1u<<5)
#define KEY_UP (1u<<6)
#define KEY_DOWN (1u<<7)
#define KEY_L (1u<<9)
#define BUS_OWNER_ARM7 false
#define BUS_OWNER_ARM9 true
#define BUS_CLOCK 33513982u
typedef uint32_t sec_t;
void sysSetCardOwner(bool owner);
void scanKeys(void);
unsigned keysHeld(void);
bool fifoCheckValue32(unsigned id);
uint32_t fifoGetValue32(unsigned id);
uint32_t cpuGetTiming(void);
static inline void DC_FlushRange(const void *base, uint32_t size) { (void)base; (void)size; }
static inline void *memUncached(void *address) { return address; }
#endif
