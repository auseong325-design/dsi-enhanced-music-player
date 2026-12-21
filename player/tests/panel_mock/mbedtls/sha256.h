// Host stand-in for the Wi-Fi panel test (make -C player/tests ui). link.h
// embeds this context in the client state; the panel test links no TLS and
// never touches it.
#ifndef PANEL_MOCK_SHA256_H
#define PANEL_MOCK_SHA256_H
typedef struct { unsigned char opaque[128]; } mbedtls_sha256_context;
#endif
