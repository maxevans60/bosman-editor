/* SHA-256 (FIPS 180-4), for the name hashes of the schema's needed_names.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_SHA256_H
#define BOSMAN_SHA256_H

#include <stddef.h>

/* The SHA-256 of size bytes into out (32 bytes). */
void sha256(const unsigned char *data, size_t size, unsigned char out[32]);

#endif
