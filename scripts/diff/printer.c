/*
 * Differential driver: the printer.
 *
 * Built twice by scripts/diff-test.sh, see memory.c. Each case records the result, the
 * output bytes and every hook call. Hand-picked cases print that record, bulk cases print
 * its length and hash. DIFF_CASE=<text> prints the full record of every case whose label
 * contains <text>.
 *
 * Output blocks are recorded whole, beyond the terminator too: hooks fill new memory with
 * 0xAA, buffers of the caller are filled with 0x55 and have exactly the size that is passed.
 *
 * What makes the C code itself access memory it must not is in c-errors/ instead. For that
 * reason the hooks here return one real byte for malloc(0).
 *
 * Runs in the repo root. LOCPATH must provide de_DE.UTF-8 and ps_AF.UTF-8.
 */

#define _GNU_SOURCE
#include "cJSON.c"

#include <glob.h>
#include <locale.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdint.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define RANDOM_DOUBLES 200000
#define LOCALE_DOUBLES 20000
#define RANDOM_TREES 4000

/* --- record of the current case ------------------------------------------------ */

static char case_label[200];
static const char *wanted_case = NULL;
static int print_record = 0;
static uint64_t record_hash = 0;
static size_t record_length = 0;

/* 8 bytes at a time and always optimised, as most of the run would be spent here */
__attribute__((optimize("O2"), no_sanitize_address))
static void hash_text(const char *text, size_t length)
{
    uint64_t hash = record_hash;
    size_t i = 0;
    for (i = 0; (i + 8) <= length; i += 8)
    {
        uint64_t word = 0;
        __builtin_memcpy(&word, text + i, 8);
        hash = (hash ^ word) * 0x100000001b3ULL;
        hash ^= hash >> 29;
    }
    for (; i < length; i++)
    {
        hash = (hash ^ (unsigned char)text[i]) * 0x100000001b3ULL;
    }
    record_hash = hash;
}

static void emit_text(const char *text, size_t length)
{
    hash_text(text, length);
    record_length += length;
    if (print_record)
    {
        fwrite(text, 1, length, stdout);
    }
}

static void emit(const char *format, ...)
{
    char text[512];
    va_list arguments;
    int length = 0;

    va_start(arguments, format);
    length = vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    if ((length < 0) || ((size_t)length >= sizeof(text)))
    {
        abort();
    }
    emit_text(text, (size_t)length);
}

static void begin_case(int verbose, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(case_label, sizeof(case_label), format, arguments);
    va_end(arguments);
    print_record = verbose || ((wanted_case != NULL) && (strstr(case_label, wanted_case) != NULL));
    record_hash = 0xcbf29ce484222325ULL;
    record_length = 0;
    if (print_record)
    {
        printf("# %s\n", case_label);
    }
}

static void end_case(void)
{
    printf("%s: %lu %016llx\n", case_label, (unsigned long)record_length, (unsigned long long)record_hash);
}

/* Printable bytes as they are, others as \xx. Runs of one byte are shortened. */
static void emit_bytes(const unsigned char *bytes, size_t length)
{
    size_t i = 0;
    size_t run = 0;
    if (!print_record)
    {
        emit("%lu:", (unsigned long)length);
        emit_text((const char*)bytes, length);
        return;
    }
    emit("%lu:\"", (unsigned long)length);
    for (i = 0; i < length; i += run)
    {
        for (run = 1; ((i + run) < length) && (bytes[i + run] == bytes[i]); run++)
        {
        }
        if (run < 8)
        {
            run = 1;
        }
        if ((bytes[i] >= ' ') && (bytes[i] <= '~') && (bytes[i] != '\\'))
        {
            emit("%c", bytes[i]);
        }
        else
        {
            emit("\\%02x", bytes[i]);
        }
        if (run > 1)
        {
            emit("{x%lu}", (unsigned long)run);
        }
    }
    emit("\"");
}

/* --- logging hooks ----------------------------------------------------------------- */

typedef struct
{
    unsigned char *start;
    size_t size;
    int number;
} block;

/* a print never has more than two blocks at a time */
static block blocks[8];
static int call_number = 0;
static int fail_at = -1; /* which malloc or realloc fails, counted from 0 */

static block *find_block(const void *pointer)
{
    size_t i = 0;
    for (i = 0; (pointer != NULL) && (i < COUNT(blocks)); i++)
    {
        if (blocks[i].start == pointer)
        {
            return &blocks[i];
        }
    }
    return NULL;
}

static int count_live(void)
{
    int live = 0;
    size_t i = 0;
    for (i = 0; i < COUNT(blocks); i++)
    {
        live += (blocks[i].start != NULL);
    }
    return live;
}

static unsigned char *new_block(size_t size)
{
    size_t i = 0;
    for (i = 0; blocks[i].start != NULL; i++)
    {
        if (i == (COUNT(blocks) - 1))
        {
            abort();
        }
    }
    blocks[i].start = (unsigned char*)malloc((size == 0) ? 1 : size);
    if (blocks[i].start == NULL)
    {
        abort();
    }
    memset(blocks[i].start, 0xAA, (size == 0) ? 1 : size);
    blocks[i].size = size;
    blocks[i].number = call_number;
    return blocks[i].start;
}

static void *log_malloc(size_t size)
{
    emit("malloc(%lu)", (unsigned long)size);
    if (call_number++ == fail_at)
    {
        emit("=NULL ");
        return NULL;
    }
    emit("=#%d ", call_number);
    return new_block(size);
}

static void log_free(void *pointer)
{
    block *found = find_block(pointer);
    if (found == NULL)
    {
        emit("free(%s) ", (pointer == NULL) ? "NULL" : "unknown");
        return;
    }
    emit("free(#%d) ", found->number);
    free(found->start);
    found->start = NULL;
}

/* always moves the block */
static void *log_realloc(void *pointer, size_t size)
{
    block *found = find_block(pointer);
    unsigned char *moved = NULL;
    if (found == NULL)
    {
        emit("realloc(unknown)");
        abort();
    }
    emit("realloc(#%d,%lu)", found->number, (unsigned long)size);
    if (call_number++ == fail_at)
    {
        emit("=NULL ");
        return NULL;
    }
    emit("=#%d ", call_number);
    moved = new_block(size);
    memcpy(moved, found->start, (found->size < size) ? found->size : size);
    free(found->start);
    found->start = NULL;
    return moved;
}

static const char *const mode_names[] = { "libc", "custom", "realloc" };
enum { MODE_LIBC, MODE_CUSTOM, MODE_REALLOC, MODES };

static void set_mode(int mode)
{
    cJSON_Hooks custom = { log_malloc, log_free };
    cJSON_InitHooks((mode == MODE_LIBC) ? NULL : &custom);
    if (mode == MODE_REALLOC)
    {
        /* cJSON_InitHooks cannot set this one */
        global_hooks.reallocate = log_realloc;
    }
}

static int live_bytes_of(const char *text)
{
    return (int)strlen(text) + 1;
}

/* --- ways to print ------------------------------------------------------------------- */

enum { PRINT, UNFORMATTED, BUFFERED, BUFFERED_FORMATTED, WAYS };

/* Returns the length of the text, or -1. */
static long run_print(const cJSON *item, int way, int prebuffer, int mode)
{
    char *text = NULL;
    long length = -1;

    set_mode(mode);
    call_number = 0;
    emit("%s way=%d,%d: ", mode_names[mode], way, prebuffer);
    switch (way)
    {
        case PRINT:
            text = cJSON_Print(item);
            break;
        case UNFORMATTED:
            text = cJSON_PrintUnformatted(item);
            break;
        default:
            text = cJSON_PrintBuffered(item, prebuffer, (way == BUFFERED) ? 0 : 1);
            break;
    }
    if (text == NULL)
    {
        emit("NULL");
    }
    else
    {
        const block *found = find_block(text);
        length = (long)strlen(text);
        emit("#%d ", (found != NULL) ? found->number : 0);
        emit_bytes((const unsigned char*)text, (found != NULL) ? found->size : (size_t)live_bytes_of(text));
        cJSON_free(text);
    }
    emit(" live=%d\n", count_live());
    set_mode(MODE_LIBC);
    return length;
}

static void run_preallocated(cJSON *item, int length, int format)
{
    unsigned char *buffer = (unsigned char*)malloc((size_t)length);
    cJSON_bool result = false;
    if (buffer == NULL)
    {
        abort();
    }
    memset(buffer, 0x55, (size_t)length);
    set_mode(MODE_CUSTOM);
    emit("preallocated(%d,%d): ", length, format);
    result = cJSON_PrintPreallocated(item, (char*)buffer, length, format);
    emit("%d ", result);
    emit_bytes(buffer, (size_t)length);
    emit("\n");
    set_mode(MODE_LIBC);
    free(buffer);
}

/* All four functions, with every way to allocate. Returns the longer text length. */
static long print_four_ways(const cJSON *item)
{
    long longest = 0;
    int format = 0;
    int mode = 0;
    for (format = 0; format < 2; format++)
    {
        long length = -1;
        for (mode = 0; mode < MODES; mode++)
        {
            length = run_print(item, format ? PRINT : UNFORMATTED, 0, mode);
        }
        if (length < 0)
        {
            length = 20; /* fails, so these sizes are arbitrary */
        }
        for (mode = 0; mode < MODES; mode++)
        {
            /* too small, exact, one more for the spare byte of ensure, oversized */
            const int sizes[] = { 0, 1, (int)length, (int)length + 1, (int)length + 2, (2 * (int)length) + 300, -1 };
            size_t i = 0;
            for (i = 0; i < COUNT(sizes); i++)
            {
                run_print(item, format ? BUFFERED_FORMATTED : BUFFERED, sizes[i], mode);
            }
        }
        longest = (length > longest) ? length : longest;
    }
    return longest;
}

static void print_every_length(cJSON *item, long longest)
{
    int length = 0;
    for (length = 0; length <= (int)longest + 6; length++)
    {
        run_preallocated(item, length, 0);
        run_preallocated(item, length, 1);
    }
}

static void fail_every_call(const cJSON *item)
{
    static const int sizes[] = { 0, 1, 40 };
    int way = 0;
    int mode = 0;
    size_t i = 0;
    for (way = 0; way < WAYS; way++)
    {
        for (mode = MODE_CUSTOM; mode < MODES; mode++)
        {
            for (i = 0; i < ((way < BUFFERED) ? 1 : COUNT(sizes)); i++)
            {
                fail_at = 0;
                do
                {
                    emit("fail %d: ", fail_at);
                    run_print(item, way, sizes[i], mode);
                    fail_at++;
                } while (fail_at <= call_number);
                fail_at = -1;
            }
        }
    }
}

static void check_tree(int verbose, const char *label, cJSON *item, int failures)
{
    long longest = 0;
    begin_case(verbose, "%s, four functions", label);
    longest = print_four_ways(item);
    end_case();
    begin_case(0, "%s, every length to %ld", label, longest + 6);
    print_every_length(item, longest);
    end_case();
    if (failures)
    {
        begin_case(0, "%s, each call failing", label);
        fail_every_call(item);
        end_case();
    }
}

/* --- hand-built trees -------------------------------------------------------------------- */

static cJSON *new_item(int type)
{
    cJSON *item = (cJSON*)calloc(1, sizeof(cJSON));
    if (item == NULL)
    {
        abort();
    }
    item->type = type;
    return item;
}

static cJSON *new_number(double number, int integer)
{
    cJSON *item = new_item(cJSON_Number);
    item->valuedouble = number;
    item->valueint = integer;
    return item;
}

static cJSON *new_text(int type, const char *text)
{
    cJSON *item = new_item(type);
    item->valuestring = (text != NULL) ? strdup(text) : NULL;
    return item;
}

static cJSON *named(const char *name, cJSON *item)
{
    item->string = (name != NULL) ? strdup(name) : NULL;
    return item;
}

static cJSON *append(cJSON *parent, cJSON *item)
{
    if (parent->child == NULL)
    {
        parent->child = item;
        item->prev = item;
    }
    else
    {
        parent->child->prev->next = item;
        item->prev = parent->child->prev;
        parent->child->prev = item;
    }
    return parent;
}

/* not recursive, so that deep trees only test printing */
static void delete_tree(cJSON *item)
{
    while (item != NULL)
    {
        cJSON *next = item->next;
        if (item->child != NULL)
        {
            cJSON *last = item->child;
            while (last->next != NULL)
            {
                last = last->next;
            }
            last->next = next;
            next = item->child;
        }
        free(item->valuestring);
        free(item->string);
        free(item);
        item = next;
    }
}

static void test_hand_built(void)
{
    static const int plain_types[] = { cJSON_NULL, cJSON_False, cJSON_True, cJSON_Array, cJSON_Object };
    size_t i = 0;
    int type = 0;
    cJSON *item = NULL;
    cJSON *inner = NULL;

    check_tree(1, "NULL item", NULL, 1);
    for (i = 0; i < COUNT(plain_types); i++)
    {
        char label[40];
        sprintf(label, "type %d", plain_types[i]);
        item = new_item(plain_types[i]);
        check_tree(1, label, item, 1);
        delete_tree(item);
    }

#define CHECK(label, tree) do { item = (tree); check_tree(1, label, item, 1); delete_tree(item); } while (0)
    CHECK("NULL valuestring", new_text(cJSON_String, NULL));
    CHECK("raw NULL", new_text(cJSON_Raw, NULL));
    CHECK("raw empty", new_text(cJSON_Raw, ""));
    CHECK("raw", new_text(cJSON_Raw, "{\"raw\": [\x01\xff \"\\"));
    CHECK("raw in array", append(append(append(new_item(cJSON_Array), new_text(cJSON_Raw, "")), new_text(cJSON_Raw, "x y")), new_text(cJSON_Raw, "")));
    CHECK("raw NULL in object", append(append(new_item(cJSON_Object), named("a", new_number(1, 1))), named("b", new_text(cJSON_Raw, NULL))));
    CHECK("NULL key", append(append(new_item(cJSON_Object), named(NULL, new_number(1, 1))), named("", new_text(cJSON_String, NULL))));
    CHECK("keys ignored in array", append(new_item(cJSON_Array), named("key", new_number(1, 1))));
    CHECK("invalid in array", append(append(append(new_item(cJSON_Array), new_number(1, 1)), new_item(cJSON_Invalid)), new_number(2, 2)));
    CHECK("invalid in object", append(append(new_item(cJSON_Object), named("a", new_number(1, 1))), named("b", new_item(cJSON_Invalid))));
    item = new_number(1, 1);
    item->next = new_number(2, 2);
    CHECK("siblings of the root ignored", item);
    inner = append(append(new_item(cJSON_Object), named("a", new_item(cJSON_Array))), named("b", new_item(cJSON_Object)));
    inner = append(new_item(cJSON_Array), inner);
    inner = append(new_item(cJSON_Object), named("list", inner));
    CHECK("nested empty", append(append(new_item(cJSON_Array), inner), new_item(cJSON_Object)));
    /* only the first byte of the type counts, and it must be a single known bit */
    CHECK("string with flags", new_text(cJSON_String | cJSON_IsReference | cJSON_StringIsConst, "s"));

    /* children of items that are neither array nor object, and every type value */
    for (type = -2; type < 1026; type++)
    {
        begin_case(0, "type value %d", type);
        item = append(new_text(type, "text"), named("key", new_number(1.5, 1)));
        print_four_ways(item);
        run_preallocated(item, 30, 1);
        delete_tree(item);
        end_case();
    }

    begin_case(1, "preallocated, bad arguments");
    {
        char buffer[8] = "1234567";
        item = new_item(cJSON_True);
        emit("negative length: %d\n", cJSON_PrintPreallocated(item, buffer, -1, 0));
        emit("INT_MIN: %d\n", cJSON_PrintPreallocated(item, buffer, INT_MIN, 0));
        emit("NULL buffer: %d\n", cJSON_PrintPreallocated(item, NULL, 8, 0));
        emit("NULL buffer, length 0: %d\n", cJSON_PrintPreallocated(item, NULL, 0, 0));
        emit_bytes((unsigned char*)buffer, sizeof(buffer));
        emit("\nformat 2: %d\n", cJSON_PrintPreallocated(item, buffer, 8, 2));
        emit_bytes((unsigned char*)buffer, sizeof(buffer));
        emit("\n");
        delete_tree(item);
    }
    end_case();

    /* any value but 0 means formatted */
    begin_case(1, "format values");
    {
        static const int formats[] = { 0, 1, 2, -1, 256, INT_MIN };
        item = append(append(new_item(cJSON_Object), named("a", append(append(new_item(cJSON_Array), new_number(1, 1)), new_number(2, 2)))), named("b", new_item(cJSON_Object)));
        for (i = 0; i < COUNT(formats); i++)
        {
            char *text = cJSON_PrintBuffered(item, 100, formats[i]);
            emit("%d: ", formats[i]);
            emit_bytes((unsigned char*)text, strlen(text));
            emit("\n");
            cJSON_free(text);
            run_preallocated(item, 60, formats[i]);
        }
        delete_tree(item);
    }
    end_case();
}

/* `shape`: 0 arrays, 1 objects, 2 both in turn */
static cJSON *nest(int depth, int shape)
{
    cJSON *item = new_number(1, 1);
    int i = 0;
    for (i = 0; i < depth; i++)
    {
        int object = (shape == 1) || ((shape == 2) && (i % 2));
        item = append(new_item(object ? cJSON_Object : cJSON_Array), named("k", item));
    }
    return item;
}

static void test_shapes(void)
{
    static const int depths[] = { 1, 2, 10, 60, 999, 1000, 1001, 3000, 12000 };
    size_t i = 0;
    int shape = 0;
    cJSON *item = NULL;

    for (i = 0; i < COUNT(depths); i++)
    {
        for (shape = 0; shape < 3; shape++)
        {
            long longest = 0;
            int format = 0;
            if ((depths[i] > 3000) && (shape != 0))
            {
                continue; /* the tabs alone would take 144 MB */
            }
            item = nest(depths[i], shape);
            begin_case(0, "depth %d, shape %d", depths[i], shape);
            longest = print_four_ways(item);
            for (format = 0; format < 2; format++)
            {
                int length = 0;
                for (length = (int)longest - 3; length <= (int)longest + 6; length++)
                {
                    run_preallocated(item, length, format);
                }
                run_preallocated(item, (int)longest / 2, format);
            }
            end_case();
            if (depths[i] <= 60)
            {
                begin_case(0, "depth %d, shape %d, every length", depths[i], shape);
                print_every_length(item, longest);
                fail_every_call(item);
                end_case();
            }
            delete_tree(item);
        }
    }

    begin_case(0, "50000 elements");
    {
        cJSON *array = new_item(cJSON_Array);
        cJSON *object = new_item(cJSON_Object);
        int number = 0;
        for (number = 0; number < 50000; number++)
        {
            append(array, new_number(number, number));
            append(object, named("name", new_number(number, number)));
        }
        print_four_ways(array);
        print_four_ways(object);
        delete_tree(array);
        delete_tree(object);
    }
    end_case();

    /* text that ends on every position around the places where the buffer grows */
    for (i = 0; i < 1100; i++)
    {
        char *text = (char*)malloc(i + 1);
        memset(text, 'x', i);
        text[i] = '\0';
        begin_case(0, "string of length %d", (int)i);
        item = append(append(new_item(cJSON_Object), named(text, new_text(cJSON_String, text))), named("raw", new_text(cJSON_Raw, text)));
        print_four_ways(item);
        print_four_ways(item->child);
        delete_tree(item);
        end_case();
        free(text);
    }
}

/* --- strings ------------------------------------------------------------------------------- */

static void test_strings(void)
{
    static const unsigned char pairs[] = { 1, 7, 8, 9, 10, 11, 12, 13, 15, 16, 31, 32, '"', '/', '\\', 'a', 127, 128, 255 };
    unsigned char all[256];
    size_t i = 0;
    size_t j = 0;
    int byte = 0;
    cJSON *item = NULL;

    for (byte = 1; byte < 256; byte++)
    {
        const char alone[] = { (char)byte, '\0' };
        const char inside[] = { 'a', (char)byte, 'b', '\0' };
        char label[40];
        all[byte - 1] = (unsigned char)byte;
        item = append(append(new_item(cJSON_Object), named(alone, new_text(cJSON_String, inside))), named(inside, new_text(cJSON_String, alone)));
        begin_case(1, "byte %d", byte);
        run_print(item, UNFORMATTED, 0, MODE_CUSTOM);
        end_case();
        sprintf(label, "byte %d", byte);
        check_tree(0, label, item, 1);
        delete_tree(item);
    }
    all[255] = '\0';
    item = append(new_item(cJSON_Object), named((char*)all, new_text(cJSON_String, (char*)all)));
    check_tree(1, "all bytes", item, 1);
    delete_tree(item);

    for (i = 0; i < COUNT(pairs); i++)
    {
        for (j = 0; j < COUNT(pairs); j++)
        {
            const char text[] = { (char)pairs[i], (char)pairs[j], '\0' };
            begin_case(0, "bytes %d %d", pairs[i], pairs[j]);
            item = new_text(cJSON_String, text);
            print_every_length(item, print_four_ways(item));
            delete_tree(item);
            end_case();
        }
    }
}

/* --- numbers --------------------------------------------------------------------------------- */

static uint64_t random_state = 0;

static uint64_t random_bits(void)
{
    /* splitmix64 */
    uint64_t z = (random_state += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

static double double_from(uint64_t bits)
{
    double number = 0;
    memcpy(&number, &bits, sizeof(number));
    return number;
}

static uint64_t bits_of(double number)
{
    uint64_t bits = 0;
    memcpy(&bits, &number, sizeof(bits));
    return bits;
}

/* what parsing would store */
static int int_of(double number)
{
    if (isnan(number))
    {
        return 0;
    }
    return (number >= INT_MAX) ? INT_MAX : ((number <= (double)INT_MIN) ? INT_MIN : (int)number);
}

/* straight into a buffer, one line per number */
static void print_one_number(double number, int integer)
{
    unsigned char text[40];
    cJSON item;
    printbuffer p;
    cJSON_bool result = false;
    size_t i = 0;

    memset(&item, 0, sizeof(item));
    memset(&p, 0, sizeof(p));
    memset(text, 0x55, sizeof(text));
    item.type = cJSON_Number;
    item.valuedouble = number;
    item.valueint = integer;
    p.buffer = text;
    p.length = sizeof(text);
    p.noalloc = true;
    result = print_number(&item, &p);
    printf("%016llx %d: %d %d ", (unsigned long long)bits_of(number), integer, result, (int)p.offset);
    for (i = 0; i < sizeof(text); i++)
    {
        /* everything but the filling */
        if ((text[i] >= '+') && (text[i] <= 'z') && (text[i] != 0x55))
        {
            putchar(text[i]);
        }
        else if (text[i] != 0x55)
        {
            printf("\\%02x", text[i]);
        }
    }
    putchar('\n');
}

static double special_numbers[2000];
static size_t special_count = 0;

static void collect_special_numbers(void)
{
    static const double base[] = {
        0.0, 1.0, 0.1, 0.2, 0.3, 1.5, 2.5, 1.0 / 3.0, 2.0 / 3.0, 3.14159265358979323846, 123456.789,
        2147483646.0, 2147483647.0, 2147483648.0, 2147483649.0, 2147483646.5, 2147483647.5, 2147483648.5,
        4294967295.0, 4294967296.0, 9007199254740991.0, 9007199254740992.0, 9007199254740994.0,
        1e14, 1e15, 1e16, 1e17, 1e21, 999999999999999.0, 9999999999999998.0, 99999999999999.9, 0.0001, 0.00001, 0.000123,
        1e-5, 1.0 + DBL_EPSILON, 1.0 - (DBL_EPSILON / 2), DBL_EPSILON, DBL_MAX, DBL_MIN, 5e-324, 1e-323, 2.2250738585072009e-308,
        1.7976931348623155e308, 1.2345678901234567e-308, 1.2345678901234567e+300, 1.0000000000000002, 100000000000000000000.0
    };
    static const uint64_t bits[] = {
        0x7ff0000000000000ULL, 0x7ff8000000000000ULL, 0x7ff0000000000001ULL, 0x7fffffffffffffffULL, 0x000fffffffffffffULL, 0x0008000000000000ULL
    };
    size_t i = 0;
    int exponent = 0;
    for (i = 0; i < COUNT(base); i++)
    {
        special_numbers[special_count++] = base[i];
    }
    for (i = 0; i < COUNT(bits); i++)
    {
        special_numbers[special_count++] = double_from(bits[i]);
    }
    for (exponent = -324; exponent <= 308; exponent++)
    {
        char text[20];
        sprintf(text, "1e%d", exponent);
        special_numbers[special_count++] = strtod(text, NULL);
    }
    for (exponent = -60; exponent <= 70; exponent++)
    {
        special_numbers[special_count++] = ldexp(1.0, exponent);
    }
    for (i = special_count; i-- > 0;)
    {
        special_numbers[special_count++] = -special_numbers[i];
    }
    if (special_count > COUNT(special_numbers))
    {
        abort();
    }
}

static void print_numbers(const char *name, int randoms)
{
    static const int integers[] = { 0, 1, -1, 2, INT_MAX, INT_MIN };
    size_t i = 0;
    size_t j = 0;
    int k = 0;

    printf("# special numbers, %s\n", name);
    for (i = 0; i < special_count; i++)
    {
        print_one_number(special_numbers[i], int_of(special_numbers[i]));
        for (j = 0; j < COUNT(integers); j++)
        {
            print_one_number(special_numbers[i], integers[j]);
        }
    }
    printf("# random numbers, %s\n", name);
    random_state = 20270101;
    for (k = 0; k < randoms; k++)
    {
        uint64_t bits = random_bits();
        double number = 0;
        switch (k % 4)
        {
            case 0: /* any bits: mostly huge or tiny */
            case 1:
                number = double_from(bits);
                break;
            case 2: /* up to 17 digits, moved by up to 20 places */
                number = (double)(int64_t)(bits >> 8) / pow(10, (double)(bits % 21));
                break;
            default: /* few digits, as in real documents */
                number = (double)((int)(bits >> 40) - 8388608) / pow(10, (double)(bits % 7));
                break;
        }
        print_one_number(number, ((bits >> 32) % 5 == 0) ? (int)(uint32_t)random_bits() : int_of(number));
    }
}

static void test_numbers(void)
{
    size_t i = 0;
    size_t j = 0;

    print_numbers("C", RANDOM_DOUBLES);

    begin_case(0, "compare_double");
    for (i = 0; i < special_count; i++)
    {
        for (j = 0; j < special_count; j++)
        {
            emit_text(compare_double(special_numbers[i], special_numbers[j]) ? "1" : "0", 1);
        }
        for (j = 1; j < 4; j++)
        {
            /* next to each other */
            double near = double_from(bits_of(special_numbers[i]) + j);
            emit_text(compare_double(special_numbers[i], near) ? "1" : "0", 1);
        }
    }
    end_case();

    for (i = 0; i < special_count; i++)
    {
        cJSON *item = append(append(new_item(cJSON_Array), new_number(special_numbers[i], int_of(special_numbers[i]))), new_number(1, 2));
        begin_case(0, "number %016llx in an array", (unsigned long long)bits_of(special_numbers[i]));
        print_every_length(item, print_four_ways(item));
        end_case();
        delete_tree(item);
    }
}

/* --- files ------------------------------------------------------------------------------------- */

static char *read_whole(const char *path)
{
    FILE *file = fopen(path, "rb");
    char *content = (char*)calloc(1, 1 << 20);
    if ((file == NULL) || (content == NULL) || (fread(content, 1, (1 << 20) - 1, file) == (1 << 20) - 1))
    {
        fprintf(stderr, "cannot read %s\n", path);
        exit(3);
    }
    fclose(file);
    return content;
}

static void test_files(const char *locale)
{
    static const char *const patterns[] = {
        "tests/inputs/*", "fuzzing/inputs/*", "tests/json-patch-tests/*", "tests/json-patch-tests/.[!.]*"
    };
    size_t i = 0;
    size_t j = 0;
    for (i = 0; i < COUNT(patterns); i++)
    {
        glob_t paths;
        if (glob(patterns[i], 0, NULL, &paths) != 0)
        {
            fprintf(stderr, "missing %s: not in the repo root\n", patterns[i]);
            exit(3);
        }
        for (j = 0; j < paths.gl_pathc; j++)
        {
            char label[200];
            char *content = read_whole(paths.gl_pathv[j]);
            cJSON *item = cJSON_Parse(content);
            snprintf(label, sizeof(label), "file %s", paths.gl_pathv[j]);
            if (item == NULL)
            {
                printf("%s: does not parse\n", label);
            }
            else if (locale == NULL)
            {
                check_tree(0, label, item, 1);
            }
            else
            {
                /* parsed in the C locale */
                if (setlocale(LC_NUMERIC, locale) == NULL)
                {
                    exit(3);
                }
                begin_case(0, "%s, %s", label, locale);
                print_four_ways(item);
                end_case();
                setlocale(LC_NUMERIC, "C");
            }
            cJSON_Delete(item);
            free(content);
        }
        globfree(&paths);
    }
}

static void test_locales(void)
{
    static const char *const locales[] = { "de_DE.UTF-8", "ps_AF.UTF-8" };
    size_t i = 0;
    for (i = 0; i < COUNT(locales); i++)
    {
        const char *point = NULL;
        if (setlocale(LC_NUMERIC, locales[i]) == NULL)
        {
            fprintf(stderr, "missing locale %s\n", locales[i]);
            exit(3);
        }
        begin_case(1, "%s, decimal point", locales[i]);
        point = localeconv()->decimal_point;
        emit_bytes((const unsigned char*)point, strlen(point));
        emit("\n");
        end_case();
        print_numbers(locales[i], LOCALE_DOUBLES);
        {
            cJSON *item = append(append(new_item(cJSON_Array), new_number(-1.5, -1)), new_text(cJSON_String, "1,5 1.5"));
            check_tree(1, locales[i], item, 1);
            delete_tree(item);
        }
        setlocale(LC_NUMERIC, "C");
        test_files(locales[i]);
    }
}

/* --- random trees ---------------------------------------------------------------------------------- */

static char *random_text(char *text, int size)
{
    static const char common[] = "abc \"\\\n\t\x01\x1f\x7f\xc3\xa9/";
    int length = (int)(random_bits() % (uint64_t)size);
    int i = 0;
    if (random_bits() % 8 == 0)
    {
        return NULL;
    }
    for (i = 0; i < length; i++)
    {
        text[i] = common[random_bits() % (sizeof(common) - 1)];
    }
    text[length] = '\0';
    return text;
}

static cJSON *random_tree(int depth)
{
    char text[40];
    uint64_t bits = random_bits();
    int kind = (int)(bits % ((depth > 0) ? 16 : 8));
    cJSON *item = NULL;
    switch (kind)
    {
        case 0: item = new_item(cJSON_NULL); break;
        case 1: item = new_item((bits & 256) ? cJSON_True : cJSON_False); break;
        case 2: item = new_text(cJSON_Raw, (bits & 0x700) ? "raw" : random_text(text, 40)); break;
        case 3: item = new_item((bits & 0x3f00) ? cJSON_NULL : cJSON_Invalid); break;
        case 4:
        case 5: item = new_number((double)((int)(bits >> 40) - 8388608) / 64, 7); break;
        case 6:
        case 7: item = new_text(cJSON_String, random_text(text, 40)); break;
        default:
        {
            int count = (int)((bits >> 16) % 6);
            item = new_item((kind < 12) ? cJSON_Array : cJSON_Object);
            while (count-- > 0)
            {
                append(item, named(random_text(text, 12), random_tree(depth - 1)));
            }
            break;
        }
    }
    return item;
}

static void test_random_trees(void)
{
    int i = 0;
    random_state = 7;
    for (i = 0; i < RANDOM_TREES; i++)
    {
        cJSON *item = random_tree(5);
        long longest = 0;
        begin_case(0, "random tree %d", i);
        longest = print_four_ways(item);
        end_case();
        begin_case(0, "random tree %d, lengths and failures", i);
        if (longest < 600)
        {
            print_every_length(item, longest);
        }
        fail_every_call(item);
        end_case();
        delete_tree(item);
    }
}

/* --- the private functions --------------------------------------------------------------------------- */

static cJSON_bool call_private(int function, const cJSON *item, printbuffer *p)
{
    switch (function)
    {
        case 0: return print_value(item, p);
        case 1: return print_number(item, p);
        case 2: return print_string_ptr((const unsigned char*)item->valuestring, p);
        case 3: return print_array(item, p);
        default: return print_object(item, p);
    }
}

/* Every state of the print buffer, also those the public functions never produce. */
static void test_private_functions(void)
{
    static const size_t offsets[] = { 0, 1, 5 };
    cJSON *items[6];
    size_t i = 0;
    size_t o = 0;
    size_t length = 0;
    int function = 0;
    int mode = 0;
    int format = 0;

    items[0] = new_number(-12.75, -12);
    items[1] = new_text(cJSON_String, "a\x01\"");
    items[2] = append(append(new_item(cJSON_Array), new_number(1, 1)), new_item(cJSON_Object));
    items[3] = append(append(new_item(cJSON_Object), named("k", new_item(cJSON_True))), named(NULL, new_item(cJSON_Array)));
    items[4] = append(new_item(cJSON_Object), named("k", new_item(cJSON_Invalid)));
    items[5] = new_item(cJSON_Array);

    for (i = 0; i < COUNT(items); i++)
    {
        for (function = 0; function < 5; function++)
        {
            begin_case(0, "private function %d, item %d", function, (int)i);
            emit("NULL buffer: %d\n", call_private(function, items[i], NULL));
            for (mode = MODE_CUSTOM; mode <= MODES; mode++)
            {
                for (format = 0; format < 2; format++)
                {
                    for (o = 0; o < COUNT(offsets); o++)
                    {
                        for (length = 0; length < 50; length++)
                        {
                            int fail = 0;
                            /* mode MODES is a buffer that must not grow */
                            for (fail = -1; fail < ((mode == MODES) ? 0 : 3); fail++)
                            {
                                printbuffer p;
                                cJSON_bool result = false;
                                size_t depth = (length % 2) ? 0 : 3;

                                memset(&p, 0, sizeof(p));
                                call_number = 0;
                                set_mode((mode == MODES) ? MODE_CUSTOM : mode);
                                emit("%d,%d,%d,%d,%d: ", mode, format, (int)offsets[o], (int)length, fail);
                                if ((length == 0) && (offsets[o] > 0))
                                {
                                    /* length 0 with an offset: the buffer has to be larger than it says */
                                    p.buffer = (unsigned char*)log_malloc(offsets[o] + 1);
                                }
                                else
                                {
                                    p.buffer = (unsigned char*)log_malloc(length);
                                }
                                p.length = length;
                                p.offset = offsets[o];
                                p.depth = depth;
                                p.noalloc = (mode == MODES);
                                p.format = format;
                                p.hooks = global_hooks;
                                fail_at = (fail < 0) ? -1 : (1 + fail);
                                result = call_private(function, items[i], &p);
                                fail_at = -1;
                                emit("%d length=%lu offset=%lu depth=%lu ", result, (unsigned long)p.length,
                                     (unsigned long)p.offset, (unsigned long)p.depth);
                                if (p.buffer != NULL)
                                {
                                    const block *found = find_block(p.buffer);
                                    emit("#%d ", found->number);
                                    emit_bytes(p.buffer, found->size);
                                    log_free(p.buffer);
                                }
                                emit("live=%d\n", count_live());
                                set_mode(MODE_LIBC);
                            }
                        }
                    }
                }
            }
            end_case();
        }
    }
    for (i = 0; i < COUNT(items); i++)
    {
        delete_tree(items[i]);
    }
    {
        printbuffer p;
        memset(&p, 0, sizeof(p));
        begin_case(1, "private functions, no memory");
        emit("print_value(NULL, NULL)=%d\n", print_value(NULL, NULL));
        emit("print_value(NULL, p)=%d\n", print_value(NULL, &p));
        emit("print_string_ptr(NULL, NULL)=%d\n", print_string_ptr(NULL, NULL));
        emit("print_string_ptr(NULL, p)=%d\n", print_string_ptr(NULL, &p));
        emit("ensure(NULL, 1)=%s\n", (ensure(NULL, 1) == NULL) ? "NULL" : "pointer");
        emit("ensure(p, 1)=%s\n", (ensure(&p, 1) == NULL) ? "NULL" : "pointer");
        end_case();
    }
}

/* --- ensure with sizes around INT_MAX ------------------------------------------------------------------ */

static unsigned char *old_area = NULL;
static unsigned char *new_area = NULL;
static int fake_fails = 0;

static const char *area_name(const void *pointer)
{
    return (pointer == NULL) ? "NULL" : ((pointer == old_area) ? "old" : ((pointer == new_area) ? "new" : "unknown"));
}

static void *fake_malloc(size_t size)
{
    emit("malloc(%lu) ", (unsigned long)size);
    return fake_fails ? NULL : new_area;
}

static void fake_free(void *pointer)
{
    emit("free(%s) ", area_name(pointer));
}

static void *fake_realloc(void *pointer, size_t size)
{
    emit("realloc(%s,%lu) ", area_name(pointer), (unsigned long)size);
    return fake_fails ? NULL : new_area;
}

static void call_ensure(size_t length, size_t offset, size_t needed, int mode)
{
    printbuffer p;
    unsigned char *result = NULL;
    size_t shown = 0;

    memset(&p, 0, sizeof(p));
    p.buffer = old_area;
    p.length = length;
    p.offset = offset;
    p.noalloc = (mode == 2);
    p.hooks.allocate = fake_malloc;
    p.hooks.deallocate = fake_free;
    p.hooks.reallocate = (mode == 1) ? fake_realloc : NULL;
    memset(old_area, 'o', 16);
    memset(new_area, 'n', 16);

    emit("length=%lu offset=%lu needed=%lu mode=%d fails=%d: ", (unsigned long)length, (unsigned long)offset,
         (unsigned long)needed, mode, fake_fails);
    result = ensure(&p, needed);
    if (result == NULL)
    {
        emit("NULL");
    }
    else
    {
        emit("%s%+ld", area_name(p.buffer), (long)(result - p.buffer));
    }
    shown = (offset < 8) ? 16 : 8;
    emit(" buffer=%s length=%lu offset=%lu ", area_name(p.buffer), (unsigned long)p.length, (unsigned long)p.offset);
    emit_bytes(new_area, shown);
    emit("\n");
}

static void test_ensure(void)
{
    static const size_t half = INT_MAX / 2;
    static const size_t max = INT_MAX;
    const size_t lengths[] = { 0, 1, 16, 256, half, half + 1, max - 1, max, max + 1, SIZE_MAX };
    const size_t offsets[] = { 0, 1, 15, 16, 255, half - 1, half, half + 1, max - 2, max - 1, max, max + 1, SIZE_MAX - 1, SIZE_MAX };
    const size_t sizes[] = {
        0, 1, 2, 14, 15, 16, 255, 256, half - 17, half - 16, half - 15, half - 2, half - 1, half, half + 1, half + 2,
        max - 17, max - 16, max - 15, max - 3, max - 2, max - 1, max, max + 1, max + 2, SIZE_MAX - 1, SIZE_MAX
    };
    /* enough to copy INT_MAX bytes */
    const size_t area_size = (size_t)INT_MAX + 4096;
    const size_t step = 1 << 24;
    size_t l = 0;
    size_t o = 0;
    size_t n = 0;
    int area = 0;
    int mode = 0;

    /* The same 16 MB of memory over and over, so that copying gigabytes needs little of it. */
    for (area = 0; area < 2; area++)
    {
        int file = memfd_create("area", 0);
        size_t position = 0;
        unsigned char *start = (unsigned char*)mmap(NULL, area_size + step, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if ((file < 0) || (ftruncate(file, (off_t)step) != 0) || (start == MAP_FAILED))
        {
            abort();
        }
        for (position = 0; position < area_size; position += step)
        {
            if (mmap(start + position, step, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, file, 0) == MAP_FAILED)
            {
                abort();
            }
        }
        close(file);
        *((area == 0) ? &old_area : &new_area) = start;
    }

    for (l = 0; l < COUNT(lengths); l++)
    {
        for (o = 0; o < COUNT(offsets); o++)
        {
            begin_case(1, "ensure, length %lu, offset %lu", (unsigned long)lengths[l], (unsigned long)offsets[o]);
            for (mode = 0; mode < 3; mode++)
            {
                for (n = 0; n < COUNT(sizes); n++)
                {
                    for (fake_fails = 0; fake_fails < 2; fake_fails++)
                    {
                        /* Without realloc, ensure copies the old buffer. */
                        if ((mode == 0) && !fake_fails && (offsets[o] == 0) && (lengths[l] == 0))
                        {
                            emit("length=0 offset=0 mode=0: see c-errors\n");
                            continue;
                        }
                        if ((mode == 0) && !fake_fails && (offsets[o] > 255) && (offsets[o] < SIZE_MAX))
                        {
                            emit("mode=0: copies up to 2 GB, only tested below\n");
                            continue;
                        }
                        call_ensure(lengths[l], offsets[o], sizes[n], mode);
                    }
                }
            }
            end_case();
        }
    }
    fake_fails = 0;
    begin_case(1, "ensure, copying up to 2 GB");
    call_ensure(half, half - 1, 0, 0);
    call_ensure(half, half - 1, 1, 0);
    call_ensure(half, half - 1, 2, 0);
    call_ensure(max - 1, max - 2, 1, 0);
    call_ensure(max - 1, max - 2, 2, 0);
    call_ensure(max, max - 1, 0, 0);
    call_ensure(max, max - 1, 1, 0);
    end_case();
    munmap(old_area, area_size);
    munmap(new_area, area_size);
}

static void test_all_files(void)
{
    test_files(NULL);
}

/* Each section runs in its own process, all at the same time. Output stays in this order. */
static void (*const sections[])(void) = {
    test_hand_built, test_strings, test_shapes, test_numbers, test_all_files,
    test_locales, test_random_trees, test_private_functions, test_ensure
};

int main(void)
{
    FILE *outputs[COUNT(sections)];
    pid_t children[COUNT(sections)];
    size_t i = 0;
    int failed = 0;

    wanted_case = getenv("DIFF_CASE");
    collect_special_numbers();

    for (i = 0; i < COUNT(sections); i++)
    {
        outputs[i] = tmpfile();
        if ((outputs[i] == NULL) || ((children[i] = fork()) < 0))
        {
            return 3;
        }
        if (children[i] == 0)
        {
            if (dup2(fileno(outputs[i]), STDOUT_FILENO) < 0)
            {
                exit(3);
            }
            sections[i]();
            printf("live blocks at the end: %d\n", count_live());
            exit(0); /* ASan looks for leaks here */
        }
    }
    for (i = 0; i < COUNT(sections); i++)
    {
        char part[65536];
        size_t length = 0;
        int status = 0;
        waitpid(children[i], &status, 0);
        rewind(outputs[i]);
        while ((length = fread(part, 1, sizeof(part), outputs[i])) > 0)
        {
            fwrite(part, 1, length, stdout);
        }
        fclose(outputs[i]);
        if (status != 0)
        {
            printf("section %d failed\n", (int)i);
            failed = 1;
        }
    }

    return failed;
}
