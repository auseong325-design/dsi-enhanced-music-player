/* Input handle of the module loaders, see hio.h. */
#include <errno.h>
#include "hio.h"
#include "decoder.h"

static size_t get(HIO_HANDLE *h, void *dst, size_t n)
{
	size_t got = 0;

	if (h->file) {
		long left = h->size - (dio_tell(h->file) - h->base);
		if (left > 0)
			got = dio_read(h->file, dst, MIN(n, (size_t)left));
	} else if (h->pos < h->size) {
		got = MIN(n, (size_t)(h->size - h->pos));
		memcpy(dst, h->mem + h->pos, got);
		h->pos += got;
	}
	return got;
}

/* Missing bytes read as 0xff, like libxmp does for a failed getc. */
static const uint8 *few(HIO_HANDLE *h, uint8 *b, size_t n)
{
	size_t got = get(h, b, n);
	if (got < n) {
		memset(b + got, 0xff, n - got);
		h->error = EOF;
	}
	return b;
}

int8 hio_read8s(HIO_HANDLE *h)
{
	return (int8)hio_read8(h);
}

uint8 hio_read8(HIO_HANDLE *h)
{
	uint8 b[1];
	return few(h, b, 1)[0];
}

uint16 hio_read16l(HIO_HANDLE *h)
{
	uint8 b[2];
	return readmem16l(few(h, b, 2));
}

uint16 hio_read16b(HIO_HANDLE *h)
{
	uint8 b[2];
	return readmem16b(few(h, b, 2));
}

uint32 hio_read24l(HIO_HANDLE *h)
{
	uint8 b[3];
	return readmem24l(few(h, b, 3));
}

uint32 hio_read24b(HIO_HANDLE *h)
{
	uint8 b[3];
	return readmem24b(few(h, b, 3));
}

uint32 hio_read32l(HIO_HANDLE *h)
{
	uint8 b[4];
	return readmem32l(few(h, b, 4));
}

uint32 hio_read32b(HIO_HANDLE *h)
{
	uint8 b[4];
	return readmem32b(few(h, b, 4));
}

/* Unlike libxmp, the rest of a short read is zeroed: many loaders do not look
 * at the return value. */
size_t hio_read(void *buf, size_t size, size_t num, HIO_HANDLE *h)
{
	size_t got;

	if (!size || !num || num > INT_MAX / size)
		return 0;
	got = get(h, buf, size * num);
	if (got == size * num)
		return num;
	memset((uint8 *)buf + got, 0, size * num - got);
	h->error = EOF;
	return got / size;
}

int hio_seek(HIO_HANDLE *h, long offset, int whence)
{
	int64 to = offset;

	if (whence == SEEK_CUR)
		to += hio_tell(h);
	else if (whence == SEEK_END)
		to += h->size;
	if (to < 0) {
		h->error = EINVAL;
		return -1;
	}
	if (to > h->size)
		to = h->size;
	if (h->file) {
		if (dio_seek(h->file, h->base + (long)to, SEEK_SET) != 0) {
			h->error = EINVAL;
			return -1;
		}
	} else {
		h->pos = (long)to;
	}
	if (h->error == EOF)
		h->error = 0;
	return 0;
}

long hio_tell(HIO_HANDLE *h)
{
	return h->file ? dio_tell(h->file) - h->base : h->pos;
}

int hio_eof(HIO_HANDLE *h)
{
	return hio_tell(h) >= h->size;
}

int hio_error(HIO_HANDLE *h)
{
	int error = h->error;
	h->error = 0;
	return error;
}

long hio_size(HIO_HANDLE *h)
{
	return h->size;
}

void *hio_scratch(HIO_HANDLE *h, size_t size)
{
	int64 *p = (int64 *)calloc(1, sizeof(int64) + size);

	if (p == NULL)
		return NULL;
	*(void **)p = h->scratch;
	h->scratch = p;
	return p + 1;
}

void hio_free_scratch(HIO_HANDLE *h)
{
	while (h->scratch) {
		void *next = *(void **)h->scratch;
		free(h->scratch);
		h->scratch = next;
	}
}

uint16 readmem16l(const uint8 *m)
{
	return m[0] | m[1] << 8;
}

uint16 readmem16b(const uint8 *m)
{
	return m[0] << 8 | m[1];
}

uint32 readmem24l(const uint8 *m)
{
	return m[0] | m[1] << 8 | m[2] << 16;
}

uint32 readmem24b(const uint8 *m)
{
	return m[0] << 16 | m[1] << 8 | m[2];
}

uint32 readmem32l(const uint8 *m)
{
	return m[0] | m[1] << 8 | m[2] << 16 | (uint32)m[3] << 24;
}

uint32 readmem32b(const uint8 *m)
{
	return (uint32)m[0] << 24 | m[1] << 16 | m[2] << 8 | m[3];
}
