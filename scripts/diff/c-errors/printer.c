/*
 * Cases in which the original C accesses memory it must not (docs/RULES.md, 8).
 *
 * Built twice by scripts/diff-test.sh, like the drivers in scripts/diff/, and run once per
 * case. AddressSanitizer is told to report the error and go on, so that what follows can be
 * compared: both sides must print the same, C must cause a report and Rust must not.
 *
 * Without arguments it lists the cases. LOCPATH must provide long_point.UTF-8.
 */

#include "cJSON.c"

#include <locale.h>
#include <sanitizer/asan_interface.h>

/* ASan turns malloc(0) into malloc(1), so make that byte off limits here. */
static void *custom_malloc(size_t size)
{
    void *start = malloc(size);
    printf("malloc(%lu) ", (unsigned long)size);
    if (start == NULL)
    {
        abort();
    }
    memset(start, 0xAA, size);
    if (size == 0)
    {
        ASAN_POISON_MEMORY_REGION(start, 1);
    }
    return start;
}

static void custom_free(void *pointer)
{
    printf("free ");
    free(pointer);
}

static cJSON_Hooks custom_hooks = { custom_malloc, custom_free };

/* An empty buffer, and no realloc: ensure copies `offset + 1` bytes of it. */
static void prebuffer_0(void)
{
    int format = 0;
    cJSON *item = cJSON_Parse("{\"a\": [1, \"b\", null], \"c\": {}}");
    cJSON_InitHooks(&custom_hooks);
    for (format = 0; format < 2; format++)
    {
        char *text = cJSON_PrintBuffered(item, 0, format);
        printf("%s\n", text);
        cJSON_free(text);
    }
    cJSON_InitHooks(NULL);
    cJSON_Delete(item);
}

/* The same through the private function. */
static void ensure_empty(void)
{
    printbuffer p;
    unsigned char *result = NULL;
    memset(&p, 0, sizeof(p));
    p.hooks.allocate = custom_malloc;
    p.hooks.deallocate = custom_free;
    p.buffer = (unsigned char*)custom_malloc(0);
    result = ensure(&p, 3);
    printf("%d length=%lu offset=%lu\n", result == p.buffer, (unsigned long)p.length, (unsigned long)p.offset);
    custom_free(p.buffer);
}

/* 24 characters, 2 more bytes for the decimal point and the terminator: 27 in a buffer of 26. */
static void long_decimal_point(void)
{
    static const double numbers[] = { 1.5, -2.2250738585072019e-308, -1.7976931348623155e+308 };
    size_t i = 0;
    if (setlocale(LC_NUMERIC, "long_point.UTF-8") == NULL)
    {
        fprintf(stderr, "missing locale long_point.UTF-8\n");
        exit(3);
    }
    for (i = 0; i < sizeof(numbers) / sizeof(numbers[0]); i++)
    {
        cJSON *item = cJSON_CreateNumber(numbers[i]);
        char *text = cJSON_Print(item);
        printf("%d: %s\n", (int)i, (text == NULL) ? "NULL" : text);
        cJSON_free(text);
        cJSON_Delete(item);
    }
}

static const struct
{
    const char *name;
    void (*run)(void);
} cases[] = {
    { "prebuffer_0", prebuffer_0 },
    { "ensure_empty", ensure_empty },
    { "long_decimal_point", long_decimal_point }
};

int main(int argc, char **argv)
{
    size_t i = 0;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
    {
        if (argc < 2)
        {
            puts(cases[i].name);
        }
        else if (strcmp(argv[1], cases[i].name) == 0)
        {
            cases[i].run();
            return 0;
        }
    }
    return (argc < 2) ? 0 : 3;
}
