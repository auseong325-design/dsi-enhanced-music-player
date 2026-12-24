#ifndef ARM7_MIC_H
#define ARM7_MIC_H
void mic_init(void);
void mic_frame(void);       // from the VBlank handler, after the touch reading
void mic_halt(void);        // silence at once: the ARM9 has stopped, or the program ends
#endif
