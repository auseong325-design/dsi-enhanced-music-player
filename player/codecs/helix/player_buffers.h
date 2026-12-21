#ifndef PLAYER_BUFFERS_H
#define PLAYER_BUFFERS_H
#include "mp3dec.h"

// DSi extensions for the player. Keep the original public Helix API intact.
void MP3ResetDecoder(HMP3Decoder decoder);
void MP3UseFastBuffer(HMP3Decoder decoder);
#endif
