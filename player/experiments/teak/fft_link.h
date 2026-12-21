#ifndef MUSIC_FFT_LINK_H
#define MUSIC_FFT_LINK_H

// All DSP addresses and sizes here count 16-bit words. No audio output,
// channel state or ARM9-owned data is ever written by the DSP.
#define FFT_BOOT          0xF17A
#define FFT_RESULT        0x3F00
#define FFT_SNAPSHOT      0x4000
#define FFT_REPLY_WORDS   16
#define FFT_WINDOW        1024
#define FFT_BANDS         24
#define FFT_RESULT_MAGIC  0x5FA1
#define FFT_ERROR         0xFFFF

#endif
