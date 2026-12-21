# Wuffs

The file wuffs-v0.4.inc is the unmodified C release from
[google/wuffs v0.4.0-alpha.13](https://github.com/google/wuffs/blob/v0.4.0-alpha.13/release/c/wuffs-v0.4.c)
at d78e136370711c9a2938f4d044634ede9821bb5c.
SHA-256 5b2475dcc2488cace29dc9e62d94b509c2176b8a5e0529387c8c4d369784ad6b.
Used under the accompanying MIT license.

The player selects image modules at compile time in picture.c.
The ordinary JPEG and PNG paths reuse the existing streaming decoders.
The fallback reads from a bounded window and keeps working memory on the heap.
