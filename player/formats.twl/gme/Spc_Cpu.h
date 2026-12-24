// The processor and the timers of the Super Nintendo's sound unit

// Game_Music_Emu https://bitbucket.org/mpyne/game-music-emu/
#ifndef SPC_CPU_H
#define SPC_CPU_H

#include "blargg_common.h"
#include "spc_dsp.h"

class Spc_Cpu {
public:
	enum { sample_rate = 32000 };

	// Starts with the state of a file of at least 0x10180 bytes.
	void load( uint8_t const* file );

	// The next n samples, or without out only their time.
	void render( int16_t (*out) [2], int n );
	uint32_t level( int voice ) const { return spc_dsp_level( &dsp, voice ); }

private:
	// 1024000 clocks per second, sample pair every 32 clocks. While the
	// processor runs, times are relative to the end.
	typedef int time_t;
	typedef int rel_time_t;

	struct Timer
	{
		rel_time_t next_time; // time of next event
		int shift;            // clocks per event: 16 or 128
		int period;
		int divider;
		int enabled;
		int counter;
		unsigned asked;       // clock of the last read
	};
	// Where a program went back to and how it was when last looked at
	struct Loop
	{
		unsigned time, state, changes;
		unsigned pc;
		uint8_t psw, fails;
	};
	enum { reg_count = 0x10, timer_count = 3, loop_count = 16, rom_size = 0x40, max_spares = 40 };

	struct {
		uint16_t pc;
		uint8_t a, x, y, psw, sp;
	} r;
	Timer timers [timer_count];
	uint8_t regs [reg_count], regs_in [reg_count]; // written and read
	rel_time_t dsp_time;
	time_t spc_time;
	unsigned clock;   // time since the start: of the end while the processor runs
	unsigned changes; // of memory and registers
	Loop loops [loop_count];
	uint8_t waits [loop_count]; // passes until the next look
	bool rom_enabled, muted;
	uint8_t hi_ram [rom_size];
	int16_t (*out) [2]; // of render()
	int room, spares;
	int16_t spare [max_spares] [2]; // samples beyond those asked for
	spc_dsp_t dsp;
	uint8_t ram [0x10000 + 0x100] __attribute__((aligned( 4 )));

	Timer* run_timer_( Timer*, rel_time_t );
	Timer* run_timer( Timer*, rel_time_t );
	void shift_time( rel_time_t );
	rel_time_t watch( Loop*, unsigned state, int psw, rel_time_t );
	void enable_rom( bool );
	void clear_echo();
	void play( int n );
	void run_dsp( rel_time_t, int offset );
	int dsp_read( rel_time_t );
	void dsp_write( int data, rel_time_t );
	void cpu_write_smp_reg_( int data, rel_time_t, unsigned addr );
	void cpu_write_smp_reg( int data, rel_time_t, unsigned addr );
	void cpu_write( int data, unsigned addr, rel_time_t );
	int cpu_read_smp_reg( unsigned reg, rel_time_t );
	int cpu_read( unsigned addr, rel_time_t );
	unsigned CPU_mem_bit( unsigned pc, rel_time_t );
	void run( time_t end_time );
};

#endif
