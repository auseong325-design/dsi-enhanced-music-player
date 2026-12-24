/* Input handle of the module loaders. Replaces libxmp's hio.h: a module is read
 * through the player's file buffer (dio_*) or from an unpacked copy in memory. */
#ifndef LIBXMP_HIO_H
#define LIBXMP_HIO_H

#include "common.h"

struct decoder;

typedef struct {
	struct decoder *file;	/* NULL: mem */
	const uint8 *mem;
	long base;		/* first byte of the module inside the file */
	long size;
	long pos;		/* memory only */
	int error;
	void *scratch;		/* memory for the loaders */
} HIO_HANDLE;

int8	hio_read8s	(HIO_HANDLE *);
uint8	hio_read8	(HIO_HANDLE *);
uint16	hio_read16l	(HIO_HANDLE *);
uint16	hio_read16b	(HIO_HANDLE *);
uint32	hio_read24l	(HIO_HANDLE *);
uint32	hio_read24b	(HIO_HANDLE *);
uint32	hio_read32l	(HIO_HANDLE *);
uint32	hio_read32b	(HIO_HANDLE *);
size_t	hio_read	(void *, size_t, size_t, HIO_HANDLE *);
int	hio_seek	(HIO_HANDLE *, long, int);
long	hio_tell	(HIO_HANDLE *);
int	hio_eof		(HIO_HANDLE *);
int	hio_error	(HIO_HANDLE *);
long	hio_size	(HIO_HANDLE *);

/* Cleared memory until the module is loaded, for what upstream has on the stack. */
void	*hio_scratch	(HIO_HANDLE *, size_t);
void	hio_free_scratch(HIO_HANDLE *);

#endif
