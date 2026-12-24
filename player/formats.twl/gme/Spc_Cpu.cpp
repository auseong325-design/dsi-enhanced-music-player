// The processor and the timers of the Super Nintendo's sound unit

// Game_Music_Emu https://bitbucket.org/mpyne/game-music-emu/

#include "Spc_Cpu.h"

#include <string.h>

/* Copyright (C) 2004-2007 Shay Green. This module is free software; you
can redistribute it and/or modify it under the terms of the GNU Lesser
General Public License as published by the Free Software Foundation; either
version 2.1 of the License, or (at your option) any later version. This
module is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
FOR A PARTICULAR PURPOSE. See the GNU Lesser General Public License for more
details. You should have received a copy of the GNU Lesser General Public
License along with this module; if not, write to the Free Software Foundation,
Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA */

#include "blargg_source.h"

// (n ? n : 256)
#define IF_0_THEN_256( n ) ((uint8_t) ((n) - 1) + 1)

enum { clocks_per_sample = 32, rom_addr = 0xFFC0 };

enum {
	r_test     = 0x0, r_control  = 0x1,
	r_dspaddr  = 0x2, r_dspdata  = 0x3,
	r_cpuio0   = 0x4, r_cpuio2   = 0x6,
	r_t0target = 0xA, r_t1target = 0xB, r_t2target = 0xC,
	r_t0out    = 0xD, r_t1out    = 0xE, r_t2out    = 0xF
};

static uint8_t const cycle_table [256] =
{//0  1  2  3  4  5  6  7  8  9  A  B  C  D  E  F
	 2, 8, 4, 7, 3, 4, 3, 6, 2, 6, 5, 4, 5, 4, 6, 8, // 0
	 4, 8, 4, 7, 4, 5, 5, 6, 5, 5, 6, 5, 2, 2, 4, 6, // 1
	 2, 8, 4, 7, 3, 4, 3, 6, 2, 6, 5, 4, 5, 4, 7, 4, // 2
	 4, 8, 4, 7, 4, 5, 5, 6, 5, 5, 6, 5, 2, 2, 3, 8, // 3
	 2, 8, 4, 7, 3, 4, 3, 6, 2, 6, 4, 4, 5, 4, 6, 6, // 4
	 4, 8, 4, 7, 4, 5, 5, 6, 5, 5, 4, 5, 2, 2, 4, 3, // 5
	 2, 8, 4, 7, 3, 4, 3, 6, 2, 6, 4, 4, 5, 4, 7, 5, // 6
	 4, 8, 4, 7, 4, 5, 5, 6, 5, 5, 5, 5, 2, 2, 3, 6, // 7
	 2, 8, 4, 7, 3, 4, 3, 6, 2, 6, 5, 4, 5, 2, 4, 5, // 8
	 4, 8, 4, 7, 4, 5, 5, 6, 5, 5, 5, 5, 2, 2,12, 5, // 9
	 3, 8, 4, 7, 3, 4, 3, 6, 2, 6, 4, 4, 5, 2, 4, 4, // A
	 4, 8, 4, 7, 4, 5, 5, 6, 5, 5, 5, 5, 2, 2, 3, 4, // B
	 3, 8, 4, 7, 4, 5, 4, 7, 2, 5, 6, 4, 5, 2, 4, 9, // C
	 4, 8, 4, 7, 5, 6, 6, 7, 4, 5, 5, 5, 2, 2, 8, 3, // D
	 2, 8, 4, 7, 3, 4, 3, 6, 2, 4, 5, 3, 4, 3, 4, 0, // E
	 4, 8, 4, 7, 4, 5, 5, 6, 3, 4, 5, 4, 2, 2, 6, 0, // F
};


//// Timers

Spc_Cpu::Timer* Spc_Cpu::run_timer_( Timer* t, rel_time_t time )
{
	int elapsed = ((time - t->next_time) >> t->shift) + 1;
	t->next_time += elapsed << t->shift;

	if ( t->enabled )
	{
		int remain = IF_0_THEN_256( t->period - t->divider );
		int divider = t->divider + elapsed;
		int over = elapsed - remain;
		if ( over >= 0 )
		{
			int n = over / t->period;
			t->counter = (t->counter + 1 + n) & 0x0F;
			divider = over - n * t->period;
		}
		t->divider = (uint8_t) divider;
	}
	return t;
}

inline Spc_Cpu::Timer* Spc_Cpu::run_timer( Timer* t, rel_time_t time )
{
	if ( time >= t->next_time )
		t = run_timer_( t, time );
	return t;
}

inline void Spc_Cpu::shift_time( rel_time_t t )
{
	dsp_time  += t;
	for ( int i = 0; i < timer_count; i++ )
		timers [i].next_time += t;
}

// A program came back to the start of a loop. If neither memory nor registers
// have changed since the last time, it does the same again until a timer it
// reads has counted: the time of those passes goes by at once.
Spc_Cpu::rel_time_t Spc_Cpu::watch( Loop* l, unsigned state, int psw, rel_time_t time )
{
	unsigned const now = clock + time;
	unsigned const pass = now - l->time;
	bool const same = l->state == state && l->psw == psw && l->changes == changes;
	l->time = now;
	if ( !same )
	{
		l->state   = state;
		l->psw     = (uint8_t) psw;
		l->changes = changes;
		// Loops that work are looked at ever less often.
		waits [l - loops] = (1 << l->fails) - 1;
		if ( l->fails < 6 )
			l->fails++;
		return time;
	}
	l->fails = 0;
	rel_time_t until = 0;
	for ( int i = 0; i < timer_count; i++ )
	{
		Timer const& t = timers [i];
		if ( !t.enabled || now - t.asked > pass )
			continue;
		if ( t.counter )
			return time;
		int const remain = IF_0_THEN_256( t.period - t.divider );
		rel_time_t const next = t.next_time + ((remain - 1) << t.shift);
		if ( until > next )
			until = next;
	}
	if ( until > time )
	{
		int const skip = (until - time) / pass * pass;
		time    += skip;
		l->time += skip;
	}
	return time;
}


//// ROM

// Most SPC music doesn't need ROM, and almost all the rest only rely
// on two bytes
void Spc_Cpu::enable_rom( bool enable )
{
	if ( rom_enabled != enable )
	{
		rom_enabled = enable;
		if ( enable )
		{
			memcpy( hi_ram, ram + rom_addr, sizeof hi_ram );
			memset( ram + rom_addr, 0, rom_size );
			ram [0xFFFE] = 0xFF;
			ram [0xFFFF] = 0xC0;
		}
		else
		{
			memcpy( ram + rom_addr, hi_ram, sizeof hi_ram );
		}
	}
}


//// DSP

static int const max_reg_time = 29;

// When the chip looks at a register within a sample
static signed char const reg_times [128] =
{
	 -1,  0,-11,-10,-15,-11, -2, -2,  4,  3, 14, 14, 26, 26, 14, 22,
	  2,  3,  0,  1,-12,  0,  1,  1,  7,  6, 14, 14, 27, 14, 14, 23,
	  5,  6,  3,  4, -1,  3,  4,  4, 10,  9, 14, 14, 26, -5, 14, 23,
	  8,  9,  6,  7,  2,  6,  7,  7, 13, 12, 14, 14, 27, -4, 14, 24,
	 11, 12,  9, 10,  5,  9, 10, 10, 16, 15, 14, 14, -2, -4, 14, 24,
	 14, 15, 12, 13,  8, 12, 13, 13, 19, 18, 14, 14, -2,-36, 14, 24,
	 17, 18, 15, 16, 11, 15, 16, 16, 22, 21, 14, 14, 28, -3, 14, 25,
	 20, 21, 18, 19, 14, 18, 19, 19, 25, 24, 14, 14, 14, 29, 14, 25,
};

inline void Spc_Cpu::run_dsp( rel_time_t time, int offset )
{
	int count = time - offset - dsp_time;
	if ( count >= 0 )
	{
		int const n = (count >> 5) + 1;
		dsp_time += n * clocks_per_sample;
		play( n );
	}
}

void Spc_Cpu::play( int n )
{
	if ( !out )
	{
		spc_dsp_run( &dsp, ram, 0, n );
		spares += n;
		return;
	}
	while ( n )
	{
		// More than wanted is for the next time.
		bool const more = !room;
		int k = more ? max_spares - spares : room;
		if ( k > n )
			k = n;
		if ( k > SPC_BLOCK )
			k = SPC_BLOCK;
		if ( !k )
			return;
		spc_dsp_run( &dsp, ram, more ? spare + spares : out, k );
		if ( more )
		{
			spares += k;
		}
		else
		{
			out  += k;
			room -= k;
		}
		n -= k;
	}
}

int Spc_Cpu::dsp_read( rel_time_t time )
{
	unsigned const reg = regs [r_dspaddr] & 0x7F;
	run_dsp( time, reg_times [reg] );
	// Envelopes, samples and ends change by themselves.
	if ( (reg & 0x0E) == 8 || reg == 0x7C )
		changes++;
	return dsp.reg [reg];
}

inline void Spc_Cpu::dsp_write( int data, rel_time_t time )
{
	unsigned const reg = regs [r_dspaddr];
	if ( reg < 0x80 && spc_dsp_same( &dsp, reg, data & 0xFF ) )
		return;
	changes++;
	run_dsp( time, reg < 0x80 ? reg_times [reg] : max_reg_time );
	if ( reg < 0x80 )
		spc_dsp_write( &dsp, reg, (uint8_t) data );
}


//// CPU write

// Loops that change nothing need not run, see watch().
#define CHANGE( place, data )\
{\
	if ( place != (uint8_t) (data) )\
	{\
		place = (uint8_t) (data);\
		changes++;\
	}\
}

// If write isn't preceded by read, data has this added to it
static int const no_read_before_write = 0x2000;

void Spc_Cpu::cpu_write_smp_reg_( int data, rel_time_t time, unsigned addr )
{
	switch ( addr )
	{
	case r_t0target:
	case r_t1target:
	case r_t2target: {
		Timer* t = &timers [addr - r_t0target];
		int period = IF_0_THEN_256( data );
		if ( t->period != period )
		{
			t = run_timer( t, time );
			t->period = period;
			changes++;
		}
		break;
	}

	case r_t0out:
	case r_t1out:
	case r_t2out:
		changes++;
		if ( data < no_read_before_write / 2 )
			run_timer( &timers [addr - r_t0out], time - 1 )->counter = 0;
		break;

	// Registers that act like RAM
	case 0x8:
	case 0x9:
		regs_in [addr] = (uint8_t) data;
		changes++;
		break;

	case r_control:
		// port clears
		for ( int i = 0; i < 4; i++ )
			if ( data >> (4 + i / 2) & 1 )
				CHANGE( regs_in [r_cpuio0 + i], 0 )

		for ( int i = 0; i < timer_count; i++ )
		{
			Timer* t = &timers [i];
			int enabled = data >> i & 1;
			if ( t->enabled != enabled )
			{
				t = run_timer( t, time );
				t->enabled = enabled;
				changes++;
				if ( enabled )
				{
					t->divider = 0;
					t->counter = 0;
				}
			}
		}
		enable_rom( data & 0x80 );
		break;
	}
}

void Spc_Cpu::cpu_write_smp_reg( int data, rel_time_t time, unsigned addr )
{
	if ( addr == r_dspdata ) // 99%
		dsp_write( data, time );
	else
		cpu_write_smp_reg_( data, time, addr );
}

void Spc_Cpu::cpu_write( int data, unsigned addr, rel_time_t time )
{
	CHANGE( ram [addr], data )
	if ( addr >= 0xF0 ) // 64%
	{
		unsigned const reg = addr - 0xF0;
		if ( reg < reg_count ) // 87%
		{
			CHANGE( regs [reg], data )

			// Registers other than $F2 and $F4-$F7
			if ( reg != 2 && (reg < 4 || reg > 7) ) // 36%
				cpu_write_smp_reg( data, time, reg );
		}
		else if ( addr >= rom_addr && rom_enabled )
		{
			// The memory behind the ROM
			hi_ram [addr - rom_addr] = (uint8_t) data;
			ram [addr] = addr == 0xFFFE ? 0xFF : addr == 0xFFFF ? 0xC0 : 0;
		}
	}
}


//// CPU read

inline int Spc_Cpu::cpu_read_smp_reg( unsigned reg, rel_time_t time )
{
	if ( reg == r_dspdata )
		return dsp_read( time );
	return reg == r_dspaddr ? regs [r_dspaddr] : regs_in [reg];
}

int Spc_Cpu::cpu_read( unsigned addr, rel_time_t time )
{
	unsigned reg = addr - 0xF0;
	if ( reg >= reg_count )
		return ram [addr];
	if ( reg < r_t0out )
		return cpu_read_smp_reg( reg, time );
	Timer* t = run_timer( &timers [reg - r_t0out], time );
	int const result = t->counter;
	t->counter = 0;
	t->asked   = clock + time;
	if ( result )
		changes++;
	return result;
}


//// Run

// timers are by far the most common thing read from dp
#define CPU_READ_TIMER( time, offset, addr_, out )\
{\
	unsigned const dp_addr = addr_;\
	if ( unlikely( dp_addr - 0xF0 < 0x10 ) )\
		out = cpu_read( dp_addr, time + (offset) );\
	else\
		out = ram [dp_addr & 0xFFFF];\
}

#define READ_TIMER( time, addr, out )       CPU_READ_TIMER( rel_time, time, (addr), out )
#define READ(  time, addr )                 cpu_read( (addr) & 0xFFFF, rel_time + (time) )
#define WRITE( time, addr, data )           cpu_write( (data), (addr) & 0xFFFF, rel_time + (time) )

#define DP_ADDR( addr )                     (dp + (addr))

#define READ_DP_TIMER(  time, addr, out )   CPU_READ_TIMER( rel_time, time, DP_ADDR( addr ), out )
#define READ_DP(  time, addr )              READ ( time, DP_ADDR( addr ) )
#define WRITE_DP( time, addr, data )        WRITE( time, DP_ADDR( addr ), data )

#define READ_PROG16( addr )                 (ram [(addr) & 0xffff] | (ram [((addr) + 1) & 0xffff] << 8))

#define SET_PC( n )     (pc = n)
#define GET_PC()        (pc)
#define READ_PC( pc )   (ram [pc])
#define READ_PC16( pc ) READ_PROG16( pc )

#define SET_SP( v )     (sp = v)
#define GET_SP()        ((uint8_t) (sp))

#define PUSH16( data )\
{\
	PUSH( (data & 0xff00) >> 8 );\
	PUSH( data & 0xff );\
}

#define PUSH( data )\
{\
	CHANGE( ram [0x100 + sp], data )\
	--sp;\
}

#define POP( out )\
{\
	++sp;\
	out = ram [0x100 + sp];\
}

#define MEM_BIT( rel ) CPU_mem_bit( pc, rel_time + rel )

unsigned Spc_Cpu::CPU_mem_bit( unsigned pc, rel_time_t rel_time )
{
	unsigned addr = READ_PC16( pc );
	unsigned t = READ( 0, addr & 0x1FFF ) >> (addr >> 13);
	return t << 8 & 0x100;
}

//// Status flag handling

// Hex value in name to clarify code and bit shifting.
// Flag stored in indicated variable during emulation
int const n80 = 0x80; // nz
int const v40 = 0x40; // psw
int const p20 = 0x20; // dp
int const b10 = 0x10; // psw
int const h08 = 0x08; // psw
int const i04 = 0x04; // psw
int const z02 = 0x02; // nz
int const c01 = 0x01; // c

int const nz_neg_mask = 0x880; // either bit set indicates N flag set

#define GET_PSW( out )\
{\
	out = psw & ~(n80 | p20 | z02 | c01);\
	out |= c  >> 8 & c01;\
	out |= dp >> 3 & p20;\
	out |= ((nz >> 4) | nz) & n80;\
	if ( !(uint8_t) nz ) out |= z02;\
}

#define SET_PSW( in )\
{\
	psw = in;\
	c   = in << 8;\
	dp  = in << 3 & 0x100;\
	nz  = (in << 4 & 0x800) | (~in & z02);\
}

void Spc_Cpu::run( time_t end_time )
{
	rel_time_t rel_time = spc_time - end_time;
	spc_time = end_time;
	clock -= rel_time;
	shift_time( rel_time );

	uint8_t* const ram = this->ram;
	unsigned a = r.a;
	unsigned x = r.x;
	unsigned y = r.y;
	unsigned pc = r.pc;
	uint8_t sp = r.sp;
	int psw;
	int c;
	int nz;
	int dp;

	SET_PSW( r.psw );

	goto loop;


	// Main loop

inc_pc_loop:
	pc++;
loop:
{
	unsigned opcode;
	unsigned data;

	pc &= 0xFFFF;
	opcode = ram [pc];
	if ( (rel_time += cycle_table [opcode]) > 0 )
		goto out_of_time;

	// TODO: if PC is at end of memory, this will get wrong operand (very obscure)
	pc++;
	data = ram [pc];
	switch ( opcode )
	{

// Common instructions

#define BRANCH( cond )\
{\
	pc++;\
	if ( cond ) {\
		if ( data >= 0x80 )\
			goto back;\
		pc += data;\
		goto loop;\
	}\
	rel_time -= 2;\
	goto loop;\
}

	// A way back: perhaps the program only waits here.
	back:
		data = (int8_t) data;
	back_far: {
		pc = (pc + data) & 0xFFFF;
		int temp = (pc ^ pc >> 4) % loop_count;
		if ( waits [temp] )
		{
			waits [temp]--;
			goto loop;
		}
		Loop* const l = &loops [temp];
		if ( l->pc != pc )
		{
			l->pc      = pc;
			l->changes = changes - 1;
		}
		GET_PSW( temp );
		rel_time = watch( l, (uint8_t) a | (uint8_t) x << 8 | (uint8_t) y << 16 | (unsigned) sp << 24,
				temp, rel_time );
		goto loop;
	}

	case 0xF0: // BEQ
		BRANCH( !(uint8_t) nz ) // 89% taken

	case 0xD0: // BNE
		BRANCH( (uint8_t) nz )

	case 0x3F:{// CALL
		int old_addr = GET_PC() + 2;
		SET_PC( READ_PC16( pc ) );
		PUSH16( old_addr );
		goto loop;
	}

	case 0x6F:// RET
		{
			uint8_t l, h;
			POP( l );
			POP( h );
			SET_PC( l | (h << 8) );
		}
		goto loop;

	case 0xE4: // MOV a,dp
		++pc;
		// 80% from timer
		READ_DP_TIMER( 0, data, a = nz );
		goto loop;

	case 0xFA:{// MOV dp,dp
		int temp;
		READ_DP_TIMER( -2, data, temp );
		data = temp + no_read_before_write ;
	}
	// fall through
	case 0x8F:{// MOV dp,#imm
		int temp = READ_PC( pc + 1 );
		pc += 2;

		{
			int i = dp + temp;
			CHANGE( ram [i], data )
			i -= 0xF0;
			if ( (unsigned) i < 0x10 ) // 76%
			{
				CHANGE( regs [i], data )

				// Registers other than $F2 and $F4-$F7
				if ( i != 2 && (i < 4 || i > 7)) // 12%
					cpu_write_smp_reg( data, rel_time, i );
			}
		}
		goto loop;
	}

	case 0xC4: // MOV dp,a
		++pc;
		{
			int i = dp + data;
			CHANGE( ram [i], a )
			i -= 0xF0;
			if ( (unsigned) i < 0x10 ) // 39%
			{
				unsigned sel = i - 2;
				CHANGE( regs [i], a )

				if ( sel == 1 ) // 51% $F3
					dsp_write( a, rel_time );
				else if ( sel > 1 ) // 1% not $F2 or $F3
					cpu_write_smp_reg_( a, rel_time, i );
			}
		}
		goto loop;

#define CASE( n )   /*FALLTHRU*/case n:

// Define common address modes based on opcode for immediate mode. Execution
// ends with data set to the address of the operand.
#define ADDR_MODES_( op )\
	CASE( op - 0x02 ) /* (X) */\
		data = x + dp;\
		pc--;\
		goto end_##op;\
	CASE( op + 0x0F ) /* (dp)+Y */\
		data = READ_PROG16( data + dp ) + y;\
		goto end_##op;\
	CASE( op - 0x01 ) /* (dp+X) */\
		data = READ_PROG16( ((uint8_t) (data + x)) + dp );\
		goto end_##op;\
	CASE( op + 0x0E ) /* abs+Y */\
		data += y;\
		goto abs_##op;\
	CASE( op + 0x0D ) /* abs+X */\
		data += x;/*FALLTHRU*/\
	CASE( op - 0x03 ) /* abs */\
	abs_##op:\
		data += 0x100 * READ_PC( ++pc );\
		goto end_##op;\
	CASE( op + 0x0C ) /* dp+X */\
		data = (uint8_t) (data + x);/*FALLTHRU*/

#define ADDR_MODES_NO_DP( op )\
	ADDR_MODES_( op )\
		data += dp;\
	end_##op:

#define ADDR_MODES( op )\
	ADDR_MODES_( op )\
	CASE( op - 0x04 ) /* dp */\
		data += dp;\
	end_##op:

// 1. 8-bit Data Transmission Commands. Group I

	ADDR_MODES_NO_DP( 0xE8 ) // MOV A,addr
		a = nz = READ( 0, data );
		goto inc_pc_loop;

	case 0xBF:{// MOV A,(X)+
		int temp = x + dp;
		x = (uint8_t) (x + 1);
		a = nz = READ( -1, temp );
		goto loop;
	}

	case 0xE8: // MOV A,imm
		a  = data;
		nz = data;
		goto inc_pc_loop;

	case 0xF9: // MOV X,dp+Y
		data = (uint8_t) (data + y);/*FALLTHRU*/
	case 0xF8: // MOV X,dp
		READ_DP_TIMER( 0, data, x = nz );
		goto inc_pc_loop;

	case 0xE9: // MOV X,abs
		data = READ_PC16( pc );
		++pc;
		data = READ( 0, data );/*FALLTHRU*/
	case 0xCD: // MOV X,imm
		x  = data;
		nz = data;
		goto inc_pc_loop;

	case 0xFB: // MOV Y,dp+X
		data = (uint8_t) (data + x);/*FALLTHRU*/
	case 0xEB: // MOV Y,dp
		// 70% from timer
		pc++;
		READ_DP_TIMER( 0, data, y = nz );
		goto loop;

	case 0xEC:{// MOV Y,abs
		int temp = READ_PC16( pc );
		pc += 2;
		READ_TIMER( 0, temp, y = nz );
		//y = nz = READ( 0, temp );
		goto loop;
	}

	case 0x8D: // MOV Y,imm
		y  = data;
		nz = data;
		goto inc_pc_loop;

// 2. 8-BIT DATA TRANSMISSION COMMANDS, GROUP 2

	ADDR_MODES_NO_DP( 0xC8 ) // MOV addr,A
		WRITE( 0, data, a );
		goto inc_pc_loop;

	{
		int temp;
	case 0xCC: // MOV abs,Y
		temp = y;
		goto mov_abs_temp;
	case 0xC9: // MOV abs,X
		temp = x;
	mov_abs_temp:
		WRITE( 0, READ_PC16( pc ), temp );
		pc += 2;
		goto loop;
	}

	case 0xD9: // MOV dp+Y,X
		data = (uint8_t) (data + y);/*FALLTHRU*/
	case 0xD8: // MOV dp,X
		WRITE( 0, data + dp, x );
		goto inc_pc_loop;

	case 0xDB: // MOV dp+X,Y
		data = (uint8_t) (data + x);/*FALLTHRU*/
	case 0xCB: // MOV dp,Y
		WRITE( 0, data + dp, y );
		goto inc_pc_loop;

// 3. 8-BIT DATA TRANSMISSIN COMMANDS, GROUP 3.

	case 0x7D: // MOV A,X
		a  = x;
		nz = x;
		goto loop;

	case 0xDD: // MOV A,Y
		a  = y;
		nz = y;
		goto loop;

	case 0x5D: // MOV X,A
		x  = a;
		nz = a;
		goto loop;

	case 0xFD: // MOV Y,A
		y  = a;
		nz = a;
		goto loop;

	case 0x9D: // MOV X,SP
		x = nz = GET_SP();
		goto loop;

	case 0xBD: // MOV SP,X
		SET_SP( x );
		goto loop;

	//case 0xC6: // MOV (X),A (handled by MOV addr,A in group 2)

	case 0xAF: // MOV (X)+,A
		WRITE_DP( 0, x, a + no_read_before_write  );
		x = (uint8_t) (x + 1);
		goto loop;

// 5. 8-BIT LOGIC OPERATION COMMANDS

#define LOGICAL_OP( op, func )\
	ADDR_MODES( op ) /* addr */\
		data = READ( 0, data );/*FALLTHRU*/\
	case op: /* imm */\
		nz = a func##= data;\
		goto inc_pc_loop;\
	{   unsigned addr;\
	case op + 0x11: /* X,Y */\
		data = READ_DP( -2, y );\
		addr = x + dp;\
		goto addr_##op;\
	case op + 0x01: /* dp,dp */\
		data = READ_DP( -3, data );\
	case op + 0x10:{/*dp,imm*/\
		unsigned addr2 = pc + 1;\
		pc += 2;\
		addr = READ_PC( addr2 ) + dp;\
	}\
	addr_##op:\
		nz = data func READ( -1, addr );\
		WRITE( 0, addr, nz );\
		goto loop;\
	}

	LOGICAL_OP( 0x28, & ); // AND

	LOGICAL_OP( 0x08, | ); // OR

	LOGICAL_OP( 0x48, ^ ); // EOR

// 4. 8-BIT ARITHMETIC OPERATION COMMANDS

	ADDR_MODES( 0x68 ) // CMP addr
		data = READ( 0, data );/*FALLTHRU*/
	case 0x68: // CMP imm
		nz = a - data;
		c = ~nz;
		nz &= 0xFF;
		goto inc_pc_loop;

	case 0x79: // CMP (X),(Y)
		data = READ_DP( -2, y );
		nz = READ_DP( -1, x ) - data;
		c = ~nz;
		nz &= 0xFF;
		goto loop;

	case 0x69: // CMP dp,dp
		data = READ_DP( -3, data );/*FALLTHRU*/
	case 0x78: // CMP dp,imm
		nz = READ_DP( -1, READ_PC( ++pc ) ) - data;
		c = ~nz;
		nz &= 0xFF;
		goto inc_pc_loop;

	case 0x3E: // CMP X,dp
		data += dp;
		goto cmp_x_addr;
	case 0x1E: // CMP X,abs
		data = READ_PC16( pc );
		pc++;
	cmp_x_addr:
		data = READ( 0, data );/*FALLTHRU*/
	case 0xC8: // CMP X,imm
		nz = x - data;
		c = ~nz;
		nz &= 0xFF;
		goto inc_pc_loop;

	case 0x7E: // CMP Y,dp
		data += dp;
		goto cmp_y_addr;
	case 0x5E: // CMP Y,abs
		data = READ_PC16( pc );
		pc++;
	cmp_y_addr:
		data = READ( 0, data );/*FALLTHRU*/
	case 0xAD: // CMP Y,imm
		nz = y - data;
		c = ~nz;
		nz &= 0xFF;
		goto inc_pc_loop;

	{
		int addr;
	case 0xB9: // SBC (x),(y)
	case 0x99: // ADC (x),(y)
		pc--; // compensate for inc later
		data = READ_DP( -2, y );
		addr = x + dp;
		goto adc_addr;
	case 0xA9: // SBC dp,dp
	case 0x89: // ADC dp,dp
		data = READ_DP( -3, data );
	case 0xB8: // SBC dp,imm
	case 0x98: // ADC dp,imm
		addr = READ_PC( ++pc ) + dp;
	adc_addr:
		nz = READ( -1, addr );
		goto adc_data;

// catch ADC and SBC together, then decode later based on operand
#undef CASE
#define CASE( n ) case n: case (n) + 0x20:
	ADDR_MODES( 0x88 ) // ADC/SBC addr
		data = READ( 0, data );
	case 0xA8: // SBC imm
	case 0x88: // ADC imm
		addr = -1; // A
		nz = a;
	adc_data: {
		int flags;
		if ( opcode >= 0xA0 ) // SBC
			data ^= 0xFF;

		flags = data ^ nz;
		nz += data + (c >> 8 & 1);
		flags ^= nz;

		psw = (psw & ~(v40 | h08)) |
				(flags >> 1 & h08) |
				((flags + 0x80) >> 2 & v40);
		c = nz;
		if ( addr < 0 )
		{
			a = (uint8_t) nz;
			goto inc_pc_loop;
		}
		WRITE( 0, addr, /*(uint8_t)*/ nz );
		goto inc_pc_loop;
	}

	}

// 6. ADDITION & SUBTRACTION COMMANDS

#define INC_DEC_REG( reg, op )\
		nz  = reg op;\
		reg = (uint8_t) nz;\
		goto loop;

	case 0xBC: INC_DEC_REG( a, + 1 ) // INC A
	case 0x3D: INC_DEC_REG( x, + 1 ) // INC X
	case 0xFC: INC_DEC_REG( y, + 1 ) // INC Y

	case 0x9C: INC_DEC_REG( a, - 1 ) // DEC A
	case 0x1D: INC_DEC_REG( x, - 1 ) // DEC X
	case 0xDC: INC_DEC_REG( y, - 1 ) // DEC Y

	case 0x9B: // DEC dp+X
	case 0xBB: // INC dp+X
		data = (uint8_t) (data + x); /* fallthrough */
	case 0x8B: // DEC dp
	case 0xAB: // INC dp
		data += dp;
		goto inc_abs;
	case 0x8C: // DEC abs
	case 0xAC: // INC abs
		data = READ_PC16( pc );
		pc++;
	inc_abs:
		nz = (opcode >> 4 & 2) - 1;
		nz += READ( -1, data );
		WRITE( 0, data, /*(uint8_t)*/ nz );
		goto inc_pc_loop;

// 7. SHIFT, ROTATION COMMANDS

	case 0x5C: // LSR A
		c = 0; /*fallthrough*/
	case 0x7C:{// ROR A
		nz = (c >> 1 & 0x80) | (a >> 1);
		c = a << 8;
		a = nz;
		goto loop;
	}

	case 0x1C: // ASL A
		c = 0; /*fallthrough*/
	case 0x3C:{// ROL A
		int temp = c >> 8 & 1;
		c = a << 1;
		nz = c | temp;
		a = (uint8_t) nz;
		goto loop;
	}

	case 0x0B: // ASL dp
		c = 0;
		data += dp;
		goto rol_mem;
	case 0x1B: // ASL dp+X
		c = 0; /*fallthrough*/
	case 0x3B: // ROL dp+X
		data = (uint8_t) (data + x); /*fallthrough*/
	case 0x2B: // ROL dp
		data += dp;
		goto rol_mem;
	case 0x0C: // ASL abs
		c = 0; /*fallthrough*/
	case 0x2C: // ROL abs
		data = READ_PC16( pc );
		pc++;
	rol_mem:
		nz = c >> 8 & 1;
		nz |= (c = READ( -1, data ) << 1);
		WRITE( 0, data, /*(uint8_t)*/ nz );
		goto inc_pc_loop;

	case 0x4B: // LSR dp
		c = 0;
		data += dp;
		goto ror_mem;
	case 0x5B: // LSR dp+X
		c = 0; /*fallthrough*/
	case 0x7B: // ROR dp+X
		data = (uint8_t) (data + x); /*fallthrough*/
	case 0x6B: // ROR dp
		data += dp;
		goto ror_mem;
	case 0x4C: // LSR abs
		c = 0; /*fallthrough*/
	case 0x6C: // ROR abs
		data = READ_PC16( pc );
		pc++;
	ror_mem: {
		int temp = READ( -1, data );
		nz = (c >> 1 & 0x80) | (temp >> 1);
		c = temp << 8;
		WRITE( 0, data, nz );
		goto inc_pc_loop;
	}

	case 0x9F: // XCN
		nz = a = (a >> 4) | (uint8_t) (a << 4);
		goto loop;

// 8. 16-BIT TRANSMISION COMMANDS

	case 0xBA: // MOVW YA,dp
		a = READ_DP( -2, data );
		nz = (a & 0x7F) | (a >> 1);
		y = READ_DP( 0, (uint8_t) (data + 1) );
		nz |= y;
		goto inc_pc_loop;

	case 0xDA: // MOVW dp,YA
		WRITE_DP( -1, data, a );
		WRITE_DP( 0, (uint8_t) (data + 1), y + no_read_before_write  );
		goto inc_pc_loop;

// 9. 16-BIT OPERATION COMMANDS

	case 0x3A: // INCW dp
	case 0x1A:{// DECW dp
		int temp;
		// low byte
		data += dp;
		temp = READ( -3, data );
		temp += (opcode >> 4 & 2) - 1; // +1 for INCW, -1 for DECW
		nz = ((temp >> 1) | temp) & 0x7F;
		WRITE( -2, data, /*(uint8_t)*/ temp );

		// high byte
		data = (uint8_t) (data + 1) + dp;
		temp = (uint8_t) ((temp >> 8) + READ( -1, data ));
		nz |= temp;
		WRITE( 0, data, temp );

		goto inc_pc_loop;
	}

	case 0x7A: // ADDW YA,dp
	case 0x9A:{// SUBW YA,dp
		int lo = READ_DP( -2, data );
		int hi = READ_DP( 0, (uint8_t) (data + 1) );
		int result;
		int flags;

		if ( opcode == 0x9A ) // SUBW
		{
			lo = (lo ^ 0xFF) + 1;
			hi ^= 0xFF;
		}

		lo += a;
		result = y + hi + (lo >> 8);
		flags = hi ^ y ^ result;

		psw = (psw & ~(v40 | h08)) |
				(flags >> 1 & h08) |
				((flags + 0x80) >> 2 & v40);
		c = result;
		a = (uint8_t) lo;
		result = (uint8_t) result;
		y = result;
		nz = (((lo >> 1) | lo) & 0x7F) | result;

		goto inc_pc_loop;
	}

	case 0x5A: { // CMPW YA,dp
		int temp = a - READ_DP( -1, data );
		nz = ((temp >> 1) | temp) & 0x7F;
		temp = y + (temp >> 8);
		temp -= READ_DP( 0, (uint8_t) (data + 1) );
		nz |= temp;
		c  = ~temp;
		nz &= 0xFF;
		goto inc_pc_loop;
	}

// 10. MULTIPLICATION & DIVISON COMMANDS

	case 0xCF: { // MUL YA
		unsigned temp = y * a;
		a = (uint8_t) temp;
		nz = ((temp >> 1) | temp) & 0x7F;
		y = (uint8_t) (temp >> 8);
		nz |= y;
		goto loop;
	}

	case 0x9E: // DIV YA,X
	{
		unsigned ya = y * 0x100 + a;

		psw &= ~(h08 | v40);

		if ( y >= x )
			psw |= v40;

		if ( (y & 15) >= (x & 15) )
			psw |= h08;

		if ( y < x * 2 )
		{
			a = ya / x;
			y = ya - a * x;
		}
		else
		{
			a = 255 - (ya - x * 0x200) / (256 - x);
			y = x   + (ya - x * 0x200) % (256 - x);
		}

		nz = (uint8_t) a;
		a = (uint8_t) a;
		y = (uint8_t) y;

		goto loop;
	}

// 11. DECIMAL COMPENSATION COMMANDS

	case 0xDF: // DAA
		if ( a > 0x99 || c & 0x100 )
		{
			a += 0x60;
			c = 0x100;
		}

		if ( (a & 0x0F) > 9 || psw & h08 )
			a += 0x06;

		nz = a;
		a = (uint8_t) a;
		goto loop;

	case 0xBE: // DAS
		if ( a > 0x99 || !(c & 0x100) )
		{
			a -= 0x60;
			c = 0;
		}

		if ( (a & 0x0F) > 9 || !(psw & h08) )
			a -= 0x06;

		nz = a;
		a = (uint8_t) a;
		goto loop;

// 12. BRANCHING COMMANDS

	case 0x2F: // BRA rel
		BRANCH( true )

	case 0x30: // BMI
		BRANCH( (nz & nz_neg_mask) )

	case 0x10: // BPL
		BRANCH( !(nz & nz_neg_mask) )

	case 0xB0: // BCS
		BRANCH( c & 0x100 )

	case 0x90: // BCC
		BRANCH( !(c & 0x100) )

	case 0x70: // BVS
		BRANCH( psw & v40 )

	case 0x50: // BVC
		BRANCH( !(psw & v40) )

	#define CBRANCH( cond )\
	{\
		pc++;\
		if ( cond )\
			goto cbranch_taken;\
		rel_time -= 2;\
		goto inc_pc_loop;\
	}

	cbranch_taken:
		data = READ_PC( pc );
		pc++;
		if ( data >= 0x80 )
			goto back;
		pc += data;
		goto loop;

	case 0x03: // BBS dp.bit,rel
	case 0x23:
	case 0x43:
	case 0x63:
	case 0x83:
	case 0xA3:
	case 0xC3:
	case 0xE3:
		CBRANCH( READ_DP( -4, data ) >> (opcode >> 5) & 1 )

	case 0x13: // BBC dp.bit,rel
	case 0x33:
	case 0x53:
	case 0x73:
	case 0x93:
	case 0xB3:
	case 0xD3:
	case 0xF3:
		CBRANCH( !(READ_DP( -4, data ) >> (opcode >> 5) & 1) )

	case 0xDE: // CBNE dp+X,rel
		data = (uint8_t) (data + x);
		// fall through
	case 0x2E:{// CBNE dp,rel
		int temp;
		// 61% from timer
		READ_DP_TIMER( -4, data, temp );
		CBRANCH( temp != a )
	}

	case 0x6E: { // DBNZ dp,rel
		unsigned temp = READ_DP( -4, data ) - 1;
		WRITE_DP( -3, (uint8_t) data, /*(uint8_t)*/ temp + no_read_before_write  );
		CBRANCH( temp )
	}

	case 0xFE: // DBNZ Y,rel
		y = (uint8_t) (y - 1);
		BRANCH( y )

	case 0x1F: // JMP [abs+X]
		SET_PC( READ_PC16( pc ) + x );
		// fall through
	case 0x5F: // JMP abs
		data = READ_PC16( pc ) - (pc + 2);
		pc += 2;
		if ( (int) data < 0 )
			goto back_far;
		pc += data;
		goto loop;

// 13. SUB-ROUTINE CALL RETURN COMMANDS

	case 0x0F:{// BRK
		int temp;
		int ret_addr = GET_PC();
		SET_PC( READ_PROG16( 0xFFDE ) ); // vector address verified
		PUSH16( ret_addr );
		GET_PSW( temp );
		psw = (psw | b10) & ~i04;
		PUSH( temp );
		goto loop;
	}

	case 0x4F:{// PCALL offset
		int ret_addr = GET_PC() + 1;
		SET_PC( 0xFF00 | data );
		PUSH16( ret_addr );
		goto loop;
	}

	case 0x01: // TCALL n
	case 0x11:
	case 0x21:
	case 0x31:
	case 0x41:
	case 0x51:
	case 0x61:
	case 0x71:
	case 0x81:
	case 0x91:
	case 0xA1:
	case 0xB1:
	case 0xC1:
	case 0xD1:
	case 0xE1:
	case 0xF1: {
		int ret_addr = GET_PC();
		SET_PC( READ_PROG16( 0xFFDE - (opcode >> 3) ) );
		PUSH16( ret_addr );
		goto loop;
	}

// 14. STACK OPERATION COMMANDS

	{
		int temp;
		uint8_t l, h;
	case 0x7F: // RET1
		POP (temp);
		POP (l);
		POP (h);
		SET_PC( l | (h << 8) );
		goto set_psw;
	case 0x8E: // POP PSW
		POP( temp );
	set_psw:
		SET_PSW( temp );
		goto loop;
	}

	case 0x0D: { // PUSH PSW
		int temp;
		GET_PSW( temp );
		PUSH( temp );
		goto loop;
	}

	case 0x2D: // PUSH A
		PUSH( a );
		goto loop;

	case 0x4D: // PUSH X
		PUSH( x );
		goto loop;

	case 0x6D: // PUSH Y
		PUSH( y );
		goto loop;

	case 0xAE: // POP A
		POP( a );
		goto loop;

	case 0xCE: // POP X
		POP( x );
		goto loop;

	case 0xEE: // POP Y
		POP( y );
		goto loop;

// 15. BIT OPERATION COMMANDS

	case 0x02: // SET1
	case 0x22:
	case 0x42:
	case 0x62:
	case 0x82:
	case 0xA2:
	case 0xC2:
	case 0xE2:
	case 0x12: // CLR1
	case 0x32:
	case 0x52:
	case 0x72:
	case 0x92:
	case 0xB2:
	case 0xD2:
	case 0xF2: {
		int bit = 1 << (opcode >> 5);
		int mask = ~bit;
		if ( opcode & 0x10 )
			bit = 0;
		data += dp;
		WRITE( 0, data, (READ( -1, data ) & mask) | bit );
		goto inc_pc_loop;
	}

	case 0x0E: // TSET1 abs
	case 0x4E: // TCLR1 abs
		data = READ_PC16( pc );
		pc += 2;
		{
			unsigned temp = READ( -2, data );
			nz = (uint8_t) (a - temp);
			temp &= ~a;
			if ( opcode == 0x0E )
				temp |= a;
			WRITE( 0, data, temp );
		}
		goto loop;

	case 0x4A: // AND1 C,mem.bit
		c &= MEM_BIT( 0 );
		pc += 2;
		goto loop;

	case 0x6A: // AND1 C,/mem.bit
		c &= ~MEM_BIT( 0 );
		pc += 2;
		goto loop;

	case 0x0A: // OR1 C,mem.bit
		c |= MEM_BIT( -1 );
		pc += 2;
		goto loop;

	case 0x2A: // OR1 C,/mem.bit
		c |= ~MEM_BIT( -1 );
		pc += 2;
		goto loop;

	case 0x8A: // EOR1 C,mem.bit
		c ^= MEM_BIT( -1 );
		pc += 2;
		goto loop;

	case 0xEA: // NOT1 mem.bit
		data = READ_PC16( pc );
		pc += 2;
		{
			unsigned temp = READ( -1, data & 0x1FFF );
			temp ^= 1 << (data >> 13);
			WRITE( 0, data & 0x1FFF, temp );
		}
		goto loop;

	case 0xCA: // MOV1 mem.bit,C
		data = READ_PC16( pc );
		pc += 2;
		{
			unsigned temp = READ( -2, data & 0x1FFF );
			unsigned bit = data >> 13;
			temp = (temp & ~(1 << bit)) | ((c >> 8 & 1) << bit);
			WRITE( 0, data & 0x1FFF, temp + no_read_before_write  );
		}
		goto loop;

	case 0xAA: // MOV1 C,mem.bit
		c = MEM_BIT( 0 );
		pc += 2;
		goto loop;

// 16. PROGRAM PSW FLAG OPERATION COMMANDS

	case 0x60: // CLRC
		c = 0;
		goto loop;

	case 0x80: // SETC
		c = ~0;
		goto loop;

	case 0xED: // NOTC
		c ^= 0x100;
		goto loop;

	case 0xE0: // CLRV
		psw &= ~(v40 | h08);
		goto loop;

	case 0x20: // CLRP
		dp = 0;
		goto loop;

	case 0x40: // SETP
		dp = 0x100;
		goto loop;

	case 0xA0: // EI
		psw |= i04;
		goto loop;

	case 0xC0: // DI
		psw &= ~i04;
		goto loop;

// 17. OTHER COMMANDS

	case 0x00: // NOP
		goto loop;

	case 0xFF:{// STOP
		// handle PC wrap-around
		if ( pc == 0x10000 )
			goto loop;
	}
	// fall through
	case 0xEF: // SLEEP
		--pc;
		rel_time = 0;
		goto stop;
	} // switch

	assert( 0 ); // catch any unhandled instructions
}
out_of_time:
	rel_time -= cycle_table [ ram [pc] ]; // undo partial execution of opcode
stop:

	// Uncache registers
	r.pc = (uint16_t) pc;
	r.sp = sp;
	r.a  = (uint8_t) a;
	r.x  = (uint8_t) x;
	r.y  = (uint8_t) y;
	{
		int temp;
		GET_PSW( temp );
		r.psw = (uint8_t) temp;
	}
	spc_time += rel_time;
	clock    += rel_time;
	shift_time( -rel_time );
}


//// Setup and frames

void Spc_Cpu::load( uint8_t const* file )
{
	r.pc  = file [0x25] + file [0x26] * 0x100;
	r.a   = file [0x27];
	r.x   = file [0x28];
	r.y   = file [0x29];
	r.psw = file [0x2A];
	r.sp  = file [0x2B];
	memcpy( ram, file + 0x100, 0x10000 );
	// STOP instructions catch a program that runs over the end
	memset( ram + 0x10000, 0xFF, sizeof ram - 0x10000 );
	spc_dsp_init( &dsp, file + 0x10100 );

	memcpy( regs, ram + 0xF0, reg_count );
	memcpy( regs_in, regs, reg_count );
	// These always read back as 0
	regs_in [r_test    ] = 0;
	regs_in [r_control ] = 0;
	regs_in [r_t0target] = 0;
	regs_in [r_t1target] = 0;
	regs_in [r_t2target] = 0;

	rom_enabled = false;
	enable_rom( regs [r_control] & 0x80 );
	for ( int i = 0; i < timer_count; i++ )
	{
		Timer* t = &timers [i];
		t->next_time = 1;
		t->divider   = 0;
		t->shift     = i == 2 ? 4 : 7;
		t->period    = IF_0_THEN_256( regs [r_t0target + i] );
		t->enabled   = regs [r_control] >> i & 1;
		t->counter   = regs_in [r_t0out + i] & 0x0F;
		t->asked     = 0;
	}
	spc_time = 0;
	dsp_time = clocks_per_sample + 1;
	clock = changes = 0;
	memset( loops, 0, sizeof loops );
	memset( waits, 0, sizeof waits );
	// The last sample of a frame may be missing at its end, or two of them.
	spares = 2;
	clear_echo();
}

// Many files have garbage in the echo.
void Spc_Cpu::clear_echo()
{
	if ( dsp.reg [0x6C] & 0x20 )
		return;
	unsigned const addr = 0x100 * dsp.reg [0x6D];
	unsigned size = 0x800 * (dsp.reg [0x7D] & 0x0F);
	if ( size > 0x10000 - addr )
		size = 0x10000 - addr;
	memset( ram + addr, 0xFF, size );
	memset( dsp.hist, 0, sizeof dsp.hist );
}

void Spc_Cpu::render( int16_t (*to) [2], int n )
{
	if ( to && muted )
		clear_echo();
	muted = !to;
	int const first = spares < n ? spares : n;
	if ( to )
	{
		memcpy( to, spare, first * sizeof to [0] );
		memmove( spare, spare + first, (max_spares - first) * sizeof to [0] );
		spares -= first;
		out  = to + first;
		room = n - first;
	}
	else
	{
		out = 0;
	}

	time_t const end_time = n * clocks_per_sample;
	// Catch CPU up to as close to end as possible. If final instruction
	// would exceed end, does NOT execute it and leaves spc_time < end.
	if ( end_time > spc_time )
		run( end_time );
	spc_time -= end_time;
	for ( int i = 0; i < timer_count; i++ )
		run_timer( &timers [i], 0 );
	if ( dsp_time < 0 )
		run_dsp( 0, max_reg_time );

	if ( !to )
	{
		spares -= n;
		memset( spare, 0, sizeof spare );
	}
}
