// Decoders that are read from the card when a song needs them.
#ifndef CODECS_H__
#define CODECS_H__

// Gives back the memory of codecs that no open song uses.
void codecs_trim(void);
// Bytes of the codecs that open songs use.
unsigned codecs_held(void);

// Reads a file of the same kind and returns it ready to run, from malloc: it
// begins with a pointer to its table. pump (or NULL) runs between the parts.
// NULL with a reason for decoder_reason().
#include <stdint.h>
uint8_t *module_load(const char *name, void (*pump)(void), const char **error);

#endif
