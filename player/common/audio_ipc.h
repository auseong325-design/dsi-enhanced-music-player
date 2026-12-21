// Shared ARM9 <-> Teak DSP audio link layout.
//
// Data path (pull): the ARM9 writes 47.605 kHz stereo s16 frames into a PCM
// FIFO in main RAM and publishes its write index (CTRL_AWR). The DSP copies
// frames from there into its own ring buffer with AHBM DMA (as GBARunner2's
// DSP audio does) and feeds BTDMP from the ring. The ARM9 therefore spends no
// CPU time moving samples; pushing them word by word through the APBP FIFO
// cost most of the ARM9 on hardware (v0.1.4: ~88% CPU and underruns).
//
// Control: a small block of 16-bit words in DSP data memory, read/written by
// the ARM9 through the APBP FIFO. Every word has exactly one writer.
//
// Addresses are DSP data words. The DSP accesses them with integer address
// arithmetic only (see teak/source/dsp_hw.h: the Teak compiler mis-scales
// constant pointer indices). At boot the DSP confirms through the reply
// registers: REP0 = IPC_MAGIC, REP1 = IPC_CTRL_ADDR, REP2 = IPC_RING_ADDR.

#ifndef AUDIO_IPC_H__
#define AUDIO_IPC_H__

#define IPC_MAGIC           0xA0D2
#define IPC_VERSION         2

#define IPC_CTRL_ADDR       0x3F00
#define IPC_RING_ADDR       0x4000  // Up to 0x7FFF; MMIO starts at 0x8000

// DSP ring buffer of interleaved stereo s16 frames. 8192 frames = 172 ms.
#define RING_FRAMES         8192
#define RING_MASK           (RING_FRAMES - 1)
#define RING_WORDS          (RING_FRAMES * 2)

// ARM9 PCM FIFO: 65536 frames (1.38 s, 256 KB), 1 KB aligned. Indices are
// frames mod 65536, so they fit one 16-bit word. One DMA copies at most 256
// frames (1 KB) and never crosses a 1 KB page (an AHBM limitation).
#define ARM_FIFO_FRAMES     65536
#define DMA_CHUNK_FRAMES    256

// Control block word offsets.
// Written by the DSP (the ARM9 reads words 0..15 in one transfer):
#define CTRL_VERSION        0   // IPC_VERSION once the DSP is running
#define CTRL_RD             1   // Ring read position (frames)
#define CTRL_STATE          2   // DSP_STATE_*
#define CTRL_ACK            3   // Last command sequence number executed
#define CTRL_UNDERRUNS      4   // Ring ran dry while playing (not at EOS)
#define CTRL_HEARTBEAT      5   // Frames written to the I2S FIFO (mod 65536)
#define CTRL_PEAK_L         6   // Max |sample| since last clear
#define CTRL_PEAK_R         7
#define CTRL_LEVEL          8   // Frames waiting in the ring
#define CTRL_ARD            9   // ARM9 FIFO read index (frames copied so far)
#define CTRL_IDX_ERR        10  // Ring position vs ARM9 index disagreed
#define CTRL_LOOPS          11  // Main loop iterations (proof of life)
#define CTRL_HWSTAT         12  // Last BTDMP transmit FIFO status
#define CTRL_HW_EMPTY       13  // BTDMP FIFO ran dry while playing (audible gap)
#define CTRL_DMA_MAX        14  // Longest exclusive-mode DMA copy since clear (~us)
#define CTRL_LOOP_MAX       15  // Longest DSP loop pass since last clear (~us)
// Written by the ARM9:
#define CTRL_AWR            16  // ARM9 FIFO write index
#define CTRL_CMD            17  // DSP_CMD_*
#define CTRL_CMD_SEQ        18  // Incremented after CTRL_CMD is written
#define CTRL_GAIN           19  // Volume, 0..32768 (32768 = unity, bit-exact)
#define CTRL_EOS            20  // 1: an empty ring is the end, not an underrun
#define CTRL_PEAK_CLEAR     21  // Incremented by ARM9 to reset the peak meters
#define CTRL_SRC_LO         22  // ARM9 FIFO base address (main RAM); pulling
#define CTRL_SRC_HI         23  // starts once SRC_HI is non-zero
// Written by the DSP (read by the ARM9 in a second 16-word transfer):
// output-side check of each 256-frame window taken from the ring, as a
// seqlock (SEQ1 odd while updating; valid when SEQ1 == SEQ2 and even).
#define CTRL_OUT_SEQ1       24
#define CTRL_OUT_START      25  // ARM9 FIFO index of the window's first frame
#define CTRL_OUT_SUM        27  // 16-bit sum of the window's words as consumed
#define CTRL_OUT_SEQ2       28
#define CTRL_DMA_CHUNK      29  // ARM9: max frames per DMA copy (0 = 256)
#define CTRL_STALLS         30  // DSP: loop passes over 120 us while playing
#define CTRL_DMA_MODE       31  // ARM9: 1 = exclusive (no FIFO writes during DMA)
#define CTRL_WORDS          32

#define CTRL_STATUS_WORDS   16

#define DSP_STATE_STOPPED   0   // Outputs silence, does not consume the ring
#define DSP_STATE_PLAYING   1
#define DSP_STATE_FADING    2   // Fading out before PAUSE/FLUSH completes

#define DSP_CMD_NONE        0
#define DSP_CMD_PLAY        1   // Fade in and start consuming the ring
#define DSP_CMD_PAUSE       2   // Fade out, keep the buffered audio
#define DSP_CMD_FLUSH       3   // Fade out, then drop the ring and the ARM9
                                // FIFO contents (ARD = AWR)

// Fade length in frames for play/pause/flush and underrun recovery.
// 256 frames = 5.4 ms: short enough to feel instant, long enough to avoid
// the step discontinuity (click) of a hard cut.
#define FADE_FRAMES         256
#define FADE_STEP           (32768 / FADE_FRAMES)

#define GAIN_UNITY          32768

#endif // AUDIO_IPC_H__
