/*
 * Stand-in for upstream cJSON.c when C code runs against the Rust library.
 * tests/common.h and scripts/diff/memory.c include cJSON.c to reach private
 * types and functions.
 *
 * Declarations only: nothing in this file may define a function or a variable.
 * The types are copied from upstream cJSON.c (MIT, see LICENSE).
 * The symbols come from libcjson.a built with the `test-internals` feature.
 */

#include <string.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <limits.h>
#include <ctype.h>
#include <float.h>

#include "cJSON.h"

#ifdef true
#undef true
#endif
#define true ((cJSON_bool)1)

#ifdef false
#undef false
#endif
#define false ((cJSON_bool)0)

typedef struct internal_hooks
{
    void *(CJSON_CDECL *allocate)(size_t size);
    void (CJSON_CDECL *deallocate)(void *pointer);
    void *(CJSON_CDECL *reallocate)(void *pointer, size_t size);
} internal_hooks;

typedef struct
{
    const unsigned char *content;
    size_t length;
    size_t offset;
    size_t depth; /* How deeply nested (in arrays/objects) is the input at the current offset. */
    internal_hooks hooks;
} parse_buffer;

typedef struct
{
    unsigned char *buffer;
    size_t length;
    size_t offset;
    size_t depth; /* current nesting depth (for formatted printing) */
    cJSON_bool noalloc;
    cJSON_bool format; /* is this print a formatted print */
    internal_hooks hooks;
} printbuffer;

extern internal_hooks global_hooks;

extern unsigned char* cJSON_strdup(const unsigned char* string, const internal_hooks * const hooks);
extern cJSON *cJSON_New_Item(const internal_hooks * const hooks);
extern parse_buffer *skip_utf8_bom(parse_buffer * const buffer);
extern unsigned char* ensure(printbuffer * const p, size_t needed);
extern cJSON_bool compare_double(double a, double b);
extern cJSON_bool add_item_to_array(cJSON *array, cJSON *item);

extern cJSON_bool parse_number(cJSON * const item, parse_buffer * const input_buffer);
extern unsigned parse_hex4(const unsigned char * const input);
extern cJSON_bool parse_string(cJSON * const item, parse_buffer * const input_buffer);
extern cJSON_bool parse_value(cJSON * const item, parse_buffer * const input_buffer);
extern cJSON_bool parse_array(cJSON * const item, parse_buffer * const input_buffer);
extern cJSON_bool parse_object(cJSON * const item, parse_buffer * const input_buffer);

extern cJSON_bool print_number(const cJSON * const item, printbuffer * const output_buffer);
extern cJSON_bool print_string_ptr(const unsigned char * const input, printbuffer * const output_buffer);
extern cJSON_bool print_value(const cJSON * const item, printbuffer * const output_buffer);
extern cJSON_bool print_array(const cJSON * const item, printbuffer * const output_buffer);
extern cJSON_bool print_object(const cJSON * const item, printbuffer * const output_buffer);
