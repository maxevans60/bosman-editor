/* Prints a record field by field.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_DUMP_H
#define BOSMAN_DUMP_H

#include <stdio.h>

#include "dataset.h"

typedef enum { DUMP_TEXT, DUMP_TSV } dump_format;

/* The value of one field as the tsv form prints it (see README, "Command line"). */
void field_value(dataset *d, const schema_field *f, const unsigned char *record, char *out, size_t out_size);

/* Prints row of table. Returns 0, or 1 with a message in err. */
int dump_row(FILE *out, dataset *d, int table, long row, dump_format format, char *err, size_t err_size);

#endif
