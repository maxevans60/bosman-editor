/* Text of the game (windows-1252) to UTF-8, and the value form of a field.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_TEXT_H
#define BOSMAN_TEXT_H

#include <stddef.h>

#include "schema.h"

/* The bytes up to the first 0 byte (or all size bytes), windows-1252 to UTF-8. With escape set, a backslash, tab,
 * line end and other control byte become \\, \t, \n, \r and \xHH. The result always ends with a 0 byte. */
void text_to_utf8(const unsigned char *bytes, size_t size, char *out, size_t out_size, int escape);

/* A date field (day of the year from 0, year, leap) as YYYY-MM-DD, "none" for all 0, or "day=D year=Y". */
void date_text(const unsigned char *bytes, char *out, size_t out_size);

#endif
