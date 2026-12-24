#pragma once
#include <stdint.h>
enum { DECODER_PART = 128 * 1024 };
void decoder_cache_only(const char *path, uint8_t *const *parts, long size);
