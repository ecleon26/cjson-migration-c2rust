/* Prints the layout of the private types the tests use, as declared in the test shim. */
#include "../../scripts/shim/cJSON.c"
#include "print_layout.h"

int main(void)
{
    TYPE(internal_hooks);
    FIELD(internal_hooks, allocate);
    FIELD(internal_hooks, deallocate);
    FIELD(internal_hooks, reallocate);
    TYPE(parse_buffer);
    FIELD(parse_buffer, content);
    FIELD(parse_buffer, length);
    FIELD(parse_buffer, offset);
    FIELD(parse_buffer, depth);
    FIELD(parse_buffer, hooks);
    TYPE(printbuffer);
    FIELD(printbuffer, buffer);
    FIELD(printbuffer, length);
    FIELD(printbuffer, offset);
    FIELD(printbuffer, depth);
    FIELD(printbuffer, noalloc);
    FIELD(printbuffer, format);
    FIELD(printbuffer, hooks);
    return 0;
}
