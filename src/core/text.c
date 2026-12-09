/* Text of the game (windows-1252) to UTF-8, and dates.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "text.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Windows-1252 0x80 to 0x9f. 0xfffd for the five bytes the code page leaves out. */
static const uint16_t HIGH[32] = {
    0x20ac, 0xfffd, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0xfffd,
    0x017d, 0xfffd, 0xfffd, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a,
    0x0153, 0xfffd, 0x017e, 0x0178,
};

void text_to_utf8(const unsigned char *bytes, size_t size, char *out, size_t out_size, int escape) {
    size_t n = 0;
    if (!out_size)
        return;
    for (size_t i = 0; i < size && bytes[i]; i++) {
        unsigned c = bytes[i];
        char buf[8];
        size_t len = 0;
        if (c >= 0x80 && c < 0xa0)
            c = HIGH[c - 0x80];
        if (escape && (c == '\\' || c == '\t' || c == '\n' || c == '\r')) {
            buf[0] = '\\';
            buf[1] = c == '\\' ? '\\' : c == '\t' ? 't' : c == '\n' ? 'n' : 'r';
            len = 2;
        } else if (escape && (c < 0x20 || c == 0x7f)) {
            len = (size_t)snprintf(buf, sizeof buf, "\\x%02x", c);
        } else if (c < 0x80) {
            buf[0] = (char)c;
            len = 1;
        } else if (c < 0x800) {
            buf[0] = (char)(0xc0 | (c >> 6));
            buf[1] = (char)(0x80 | (c & 0x3f));
            len = 2;
        } else {
            buf[0] = (char)(0xe0 | (c >> 12));
            buf[1] = (char)(0x80 | ((c >> 6) & 0x3f));
            buf[2] = (char)(0x80 | (c & 0x3f));
            len = 3;
        }
        if (n + len >= out_size)
            break;
        memcpy(out + n, buf, len);
        n += len;
    }
    out[n] = 0;
}

void date_text(const unsigned char *b, char *out, size_t out_size) {
    static const int MONTHS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int day = (int16_t)(b[0] | b[1] << 8);
    unsigned year = (unsigned)(b[2] | b[3] << 8);
    uint32_t leap = (uint32_t)b[4] | (uint32_t)b[5] << 8 | (uint32_t)b[6] << 16 | (uint32_t)b[7] << 24;
    if (day == 0 && year == 0 && leap == 0) {
        snprintf(out, out_size, "none");
        return;
    }
    int days = 365 + (leap != 0);
    if (day < 0 || day >= days) {
        snprintf(out, out_size, "day=%d year=%u", day, year);
        return;
    }
    int month = 0;
    for (;;) {
        int in_month = MONTHS[month] + (month == 1 && leap != 0);
        if (day < in_month)
            break;
        day -= in_month;
        month++;
    }
    snprintf(out, out_size, "%04u-%02d-%02d", year, month + 1, day + 1);
}
