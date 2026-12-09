/* The save container: a header with the list of parts, then the bytes of each part, stored or run-length
 * compressed. Parts named "*.parts" hold more parts (BEPARTS1). The layout of the header comes from the schema file.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_CONTAINER_H
#define BOSMAN_CONTAINER_H

#include <stddef.h>
#include <stdint.h>

#include "schema.h"

typedef struct {
    char *name;           /* as in the save (windows-1252 bytes) */
    uint32_t size;        /* bytes after decompression */
    uint32_t offset;      /* place in the save; 0 for a part inside a merged part */
    size_t raw_length;    /* bytes the part may use in the save, up to the next part */
    unsigned char *data;  /* the decoded bytes, once read */
    int owns_data;
    int merged_in;        /* -1, or the index of the merged part that holds it */
} save_part;

typedef struct {
    unsigned char *blob;
    size_t blob_size;
    int version;
    int compressed;
    int part_count;   /* parts of the header, then the parts inside merged parts */
    int header_parts; /* parts of the header */
    save_part *parts;
} save_file;

/* Opens a save. On an error, err gets a message for the player and the result is not 0. */
int save_open(const char *path, const schema *s, save_file *out, char *err, size_t err_size);
void save_close(save_file *f);

/* The index of a part (case is ignored), or -1. */
int save_find(const save_file *f, const char *name);
/* The decoded bytes of a part, or NULL with a message in err. */
const unsigned char *save_read(save_file *f, int index, char *err, size_t err_size);

/* Decodes the run-length code: a byte below 0x81 is itself; a byte b of 0x81 or more is followed by one byte that
 * comes b - 0x80 times. Returns the input bytes used, or 0 when the input ends before size bytes. */
size_t rle_decode(const unsigned char *in, size_t in_size, unsigned char *out, size_t size);

/* The bytes the code would give, counted up to limit. */
size_t rle_length(const unsigned char *in, size_t in_size, size_t limit);

#endif
