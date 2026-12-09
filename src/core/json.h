/* A small JSON reader for the schema file. It keeps the order of object keys.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_JSON_H
#define BOSMAN_JSON_H

#include <stddef.h>

typedef enum { JSON_NULL, JSON_BOOL, JSON_NUMBER, JSON_STRING, JSON_ARRAY, JSON_OBJECT } json_kind;

typedef struct json_value json_value;
struct json_value {
    json_kind kind;
    double number;      /* JSON_NUMBER; JSON_BOOL as 0 or 1 */
    char *string;       /* JSON_STRING, UTF-8, ends with a 0 byte */
    size_t count;       /* items of an array or object */
    json_value *items;  /* the items */
    char **keys;        /* JSON_OBJECT: the key of each item */
};

/* Parses text. Returns NULL and writes a message with the line number to err on an error. */
json_value *json_parse(const char *text, size_t length, char *err, size_t err_size);
void json_free(json_value *value);

/* The item of an object with this key, or NULL. */
const json_value *json_get(const json_value *object, const char *key);
/* The string of a JSON_STRING, else NULL. */
const char *json_string(const json_value *value);
/* 1 and the value in *out when value is a number with no fraction in the int range. */
int json_int(const json_value *value, int *out);

#endif
