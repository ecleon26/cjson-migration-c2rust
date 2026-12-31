/*
 * Differential driver: types, memory, delete and simple constructors.
 *
 * scripts/diff-test.sh builds this file twice. "cJSON.c" is the original C in one
 * build and the declaration-only shim plus the Rust library in the other. The
 * driver must not know which: it prints what it sees and the outputs are diffed.
 * Addresses are printed as block numbers or buffer offsets so runs are comparable.
 */

#include "cJSON.c"

#include <malloc.h>
#include <signal.h>
#include <stdint.h>
#include <sys/wait.h>
#include <unistd.h>

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

/* --- naming memory --------------------------------------------------------- */

typedef struct
{
    char name[16];
    char *start;
    size_t size;
} region;

static region regions[8192];
static size_t region_count = 0;
static int block_number = 0;
static int allocation_count = 0;
static int fail_at = -1; /* which allocation fails, counted from 0 */

static void add_region(const char *name, void *start, size_t size)
{
    region *new_region = &regions[region_count++];
    if (region_count == COUNT(regions))
    {
        abort();
    }
    snprintf(new_region->name, sizeof(new_region->name), "%s", name);
    new_region->start = (char*)start;
    new_region->size = size;
}

static region *find_region(const void *pointer)
{
    size_t i = region_count;
    while (i-- > 0)
    {
        if (((const char*)pointer >= regions[i].start) && ((const char*)pointer < (regions[i].start + regions[i].size + 1)))
        {
            return &regions[i];
        }
    }
    return NULL;
}

static void print_pointer(const void *pointer)
{
    const region *found = (pointer == NULL) ? NULL : find_region(pointer);
    if (pointer == NULL)
    {
        printf("NULL");
    }
    else if (found == NULL)
    {
        printf("unknown");
    }
    else if ((const char*)pointer == found->start)
    {
        printf("%s", found->name);
    }
    else
    {
        printf("%s+%d", found->name, (int)((const char*)pointer - found->start));
    }
}

/* --- logging hooks ----------------------------------------------------------- */

static void *log_malloc(size_t size)
{
    char name[16];
    void *block = NULL;

    printf("    malloc(%lu) = ", (unsigned long)size);
    if (allocation_count++ == fail_at)
    {
        printf("NULL (forced)\n");
        return NULL;
    }
    block = malloc(size);
    if (block == NULL)
    {
        abort();
    }
    memset(block, 0xAA, size); /* so that missing initialisation shows */
    snprintf(name, sizeof(name), "#%d", ++block_number);
    add_region(name, block, size);
    printf("%s\n", name);
    return block;
}

static void log_free(void *pointer)
{
    region *found = (pointer == NULL) ? NULL : find_region(pointer);

    printf("    free(");
    print_pointer(pointer);
    printf(")\n");
    /* only blocks from log_malloc are really freed */
    if ((found != NULL) && (found->name[0] == '#') && (found->start == (char*)pointer))
    {
        free(pointer);
        *found = regions[--region_count];
    }
}

/* a second pair, to see which hooks a call goes through */
static void *other_malloc(size_t size)
{
    printf("    [other]");
    return log_malloc(size);
}

static void other_free(void *pointer)
{
    printf("    [other]");
    log_free(pointer);
}

static cJSON_Hooks log_hooks = { log_malloc, log_free };

static void use_log_hooks(void)
{
    cJSON_InitHooks(&log_hooks);
    allocation_count = 0;
    fail_at = -1;
}

static void section(const char *name)
{
    size_t i = 0;
    for (i = 0; i < region_count; i++)
    {
        if (regions[i].name[0] == '#')
        {
            printf("  LEAKED %s\n", regions[i].name);
        }
    }
    region_count = 0;
    block_number = 0;
    printf("== %s\n", name);
}

/* --- printing values --------------------------------------------------------- */

static void print_double(double number)
{
    uint64_t bits = 0;
    memcpy(&bits, &number, sizeof(bits));
    printf("%.17g [%016llx]", number, (unsigned long long)bits);
}

static void print_text(const char *text)
{
    if (text == NULL)
    {
        printf("NULL");
        return;
    }
    putchar('"');
    for (; *text != '\0'; text++)
    {
        if ((*text >= ' ') && (*text <= '~'))
        {
            putchar(*text);
        }
        else
        {
            printf("\\x%02x", (unsigned)(unsigned char)*text);
        }
    }
    putchar('"');
}

static void print_item(const cJSON *item)
{
    if (item == NULL)
    {
        printf("  item NULL\n");
        return;
    }
    printf("  item ");
    print_pointer(item);
    printf(" type=%d int=%d double=", item->type, item->valueint);
    print_double(item->valuedouble);
    printf(" next=");
    print_pointer(item->next);
    printf(" prev=");
    print_pointer(item->prev);
    printf(" child=");
    print_pointer(item->child);
    printf(" valuestring=");
    print_pointer(item->valuestring);
    printf(":");
    print_text(item->valuestring);
    printf(" string=");
    print_pointer(item->string);
    printf(":");
    print_text(item->string);
    printf("\n");
}

static void print_hook(const char *name, int is_null, int is_libc, int is_log, int is_other)
{
    printf(" %s=%s", name, is_null ? "NULL" : is_libc ? "libc" : is_log ? "log" : is_other ? "other" : "unknown");
}

static void print_hooks(void)
{
    printf("  hooks:");
    print_hook("allocate", global_hooks.allocate == NULL, global_hooks.allocate == malloc,
        global_hooks.allocate == log_malloc, global_hooks.allocate == other_malloc);
    print_hook("deallocate", global_hooks.deallocate == NULL, global_hooks.deallocate == free,
        global_hooks.deallocate == log_free, global_hooks.deallocate == other_free);
    print_hook("reallocate", global_hooks.reallocate == NULL, global_hooks.reallocate == realloc, 0, 0);
    printf("\n");
}

/* --- tests --------------------------------------------------------------------- */

static void test_version_and_error(void)
{
    char *version = NULL;

    section("cJSON_Version, cJSON_GetErrorPtr");
    version = (char*)cJSON_Version();
    printf("  %s\n", version);
    printf("  same buffer: %d\n", cJSON_Version() == version);
    /* it is a writable static buffer that every call fills again */
    memset(version, 'x', 14);
    printf("  after overwrite: %s\n", cJSON_Version());
    printf("  error pointer NULL: %d\n", cJSON_GetErrorPtr() == NULL);
}

static void test_init_hooks(void)
{
    static const struct
    {
        const char *name;
        cJSON_Hooks hooks;
    } cases[] = {
        { "both NULL", { NULL, NULL } },
        { "malloc only", { log_malloc, NULL } },
        { "free only", { NULL, log_free } },
        { "both custom", { log_malloc, log_free } },
        { "other pair", { other_malloc, other_free } },
        { "libc pair", { malloc, free } },
        { "libc malloc, custom free", { malloc, log_free } },
        { "custom malloc, libc free", { log_malloc, free } },
        { "libc malloc, NULL free", { malloc, NULL } },
        { "NULL malloc, libc free", { NULL, free } }
    };
    size_t i = 0;

    section("cJSON_InitHooks");
    printf("  initial\n");
    print_hooks();
    for (i = 0; i < COUNT(cases); i++)
    {
        cJSON_Hooks hooks = cases[i].hooks;
        printf("  %s\n", cases[i].name);
        cJSON_InitHooks(&hooks);
        /* the struct is copied, not kept */
        memset(&hooks, 0, sizeof(hooks));
        print_hooks();
    }
    printf("  NULL\n");
    cJSON_InitHooks(NULL);
    print_hooks();
}

static void test_malloc_free(void)
{
    static const size_t sizes[] = { 0, 1, 8, 64, 1000 };
    size_t i = 0;
    void *block = NULL;

    section("cJSON_malloc, cJSON_free: libc");
    cJSON_InitHooks(NULL);
    for (i = 0; i < COUNT(sizes); i++)
    {
        block = cJSON_malloc(sizes[i]);
        printf("  size %lu: NULL=%d usable=%lu\n", (unsigned long)sizes[i], block == NULL, (unsigned long)malloc_usable_size(block));
        cJSON_free(block);
    }
    cJSON_free(NULL);

    section("cJSON_malloc, cJSON_free: custom hooks");
    use_log_hooks();
    for (i = 0; i < COUNT(sizes); i++)
    {
        block = cJSON_malloc(sizes[i]);
        cJSON_free(block);
    }
    cJSON_free(NULL);
    (void)cJSON_malloc((size_t)0); /* balanced below */
    cJSON_free(regions[0].start);
    allocation_count = 0;
    fail_at = 0;
    printf("  failed: %d\n", cJSON_malloc(10) == NULL);

    section("allocate with one pair, free with another");
    use_log_hooks();
    block = cJSON_malloc(3);
    {
        cJSON_Hooks other = { other_malloc, other_free };
        cJSON_InitHooks(&other);
    }
    cJSON_free(block);
}

static void test_strdup_and_new_item(void)
{
    static const char *strings[] = { NULL, "", "a", "hello", "\xc3\xa4\xff\x01", "a longer string that needs more than one word to copy" };
    static const internal_hooks other = { other_malloc, other_free, NULL };
    unsigned char zero[sizeof(cJSON)];
    size_t i = 0;
    int failing = 0;

    section("cJSON_strdup");
    use_log_hooks();
    for (failing = 0; failing < 2; failing++)
    {
        for (i = 0; i < COUNT(strings); i++)
        {
            unsigned char *copy = NULL;
            allocation_count = 0;
            fail_at = failing ? 0 : -1;
            copy = cJSON_strdup((const unsigned char*)strings[i], &global_hooks);
            printf("  ");
            print_text((char*)copy);
            printf("\n");
            if (copy != NULL)
            {
                cJSON_free(copy);
            }
        }
    }
    /* the hooks argument decides, not the global hooks */
    fail_at = -1;
    other_free(cJSON_strdup((const unsigned char*)"other", &other));

    section("cJSON_New_Item");
    use_log_hooks();
    memset(zero, 0, sizeof(zero));
    for (failing = 0; failing < 2; failing++)
    {
        cJSON *item = NULL;
        allocation_count = 0;
        fail_at = failing ? 0 : -1;
        item = cJSON_New_Item(&global_hooks);
        print_item(item);
        if (item != NULL)
        {
            /* padding included */
            printf("  all bytes zero: %d\n", memcmp(item, zero, sizeof(zero)) == 0);
            cJSON_free(item);
        }
    }
    fail_at = -1;
    other_free(cJSON_New_Item(&other));
}

static cJSON shared_child;
static char shared_text[] = "shared text";

static cJSON *create(int which)
{
    switch (which)
    {
        case 0: printf("  CreateNull\n"); return cJSON_CreateNull();
        case 1: printf("  CreateTrue\n"); return cJSON_CreateTrue();
        case 2: printf("  CreateFalse\n"); return cJSON_CreateFalse();
        case 3: printf("  CreateBool(0)\n"); return cJSON_CreateBool(0);
        case 4: printf("  CreateBool(1)\n"); return cJSON_CreateBool(1);
        case 5: printf("  CreateBool(2)\n"); return cJSON_CreateBool(2);
        case 6: printf("  CreateBool(-1)\n"); return cJSON_CreateBool(-1);
        case 7: printf("  CreateBool(256)\n"); return cJSON_CreateBool(256);
        case 8: printf("  CreateBool(INT_MIN)\n"); return cJSON_CreateBool(INT_MIN);
        case 9: printf("  CreateNumber(1.5)\n"); return cJSON_CreateNumber(1.5);
        case 10: printf("  CreateString(NULL)\n"); return cJSON_CreateString(NULL);
        case 11: printf("  CreateString(\"\")\n"); return cJSON_CreateString("");
        case 12: printf("  CreateString(\"text\")\n"); return cJSON_CreateString("text");
        case 13: printf("  CreateString(bytes)\n"); return cJSON_CreateString("\x01\x7f\x80\xff\"\\");
        case 14: printf("  CreateRaw(NULL)\n"); return cJSON_CreateRaw(NULL);
        case 15: printf("  CreateRaw(\"\")\n"); return cJSON_CreateRaw("");
        case 16: printf("  CreateRaw(\"[1, 2\")\n"); return cJSON_CreateRaw("[1, 2");
        case 17: printf("  CreateArray\n"); return cJSON_CreateArray();
        case 18: printf("  CreateObject\n"); return cJSON_CreateObject();
        case 19: printf("  CreateStringReference(NULL)\n"); return cJSON_CreateStringReference(NULL);
        case 20: printf("  CreateStringReference(text)\n"); return cJSON_CreateStringReference(shared_text);
        case 21: printf("  CreateObjectReference(NULL)\n"); return cJSON_CreateObjectReference(NULL);
        case 22: printf("  CreateObjectReference(child)\n"); return cJSON_CreateObjectReference(&shared_child);
        case 23: printf("  CreateArrayReference(NULL)\n"); return cJSON_CreateArrayReference(NULL);
        case 24: printf("  CreateArrayReference(child)\n"); return cJSON_CreateArrayReference(&shared_child);
        default: return NULL;
    }
}
#define CREATE_COUNT 25

static void test_create(void)
{
    int which = 0;

    /* fail nothing, then the first, second and third allocation */
    for (fail_at = -1; fail_at < 3; )
    {
        int current = fail_at;
        section("cJSON_Create*: custom hooks");
        printf("  failing allocation: %d\n", current);
        use_log_hooks();
        add_region("child", &shared_child, sizeof(shared_child));
        add_region("text", shared_text, sizeof(shared_text));
        for (which = 0; which < CREATE_COUNT; which++)
        {
            cJSON *item = NULL;
            allocation_count = 0;
            fail_at = current;
            item = create(which);
            print_item(item);
            cJSON_Delete(item);
        }
        fail_at = current + 1;
    }
    fail_at = -1;

    section("cJSON_Create*: libc");
    cJSON_InitHooks(NULL);
    add_region("child", &shared_child, sizeof(shared_child));
    add_region("text", shared_text, sizeof(shared_text));
    for (which = 0; which < CREATE_COUNT; which++)
    {
        cJSON *item = create(which);
        printf("  usable=%lu type=%d\n", (unsigned long)malloc_usable_size(item), (item == NULL) ? -1 : item->type);
        if ((item != NULL) && !(item->type & cJSON_IsReference) && (item->valuestring != NULL))
        {
            printf("  valuestring usable=%lu\n", (unsigned long)malloc_usable_size(item->valuestring));
        }
        cJSON_Delete(item);
    }
    printf("  child untouched: %d, text untouched: %s\n", shared_child.type == 0, shared_text);
}

static double from_bits(uint64_t bits)
{
    double number = 0;
    memcpy(&number, &bits, sizeof(number));
    return number;
}

static void test_number(double number)
{
    cJSON *item = cJSON_CreateNumber(number);
    cJSON target;
    double returned = 0;

    printf("  number ");
    print_double(number);
    printf("\n    create: type=%d int=%d double=", item->type, item->valueint);
    print_double(item->valuedouble);
    printf(" get=");
    print_double(cJSON_GetNumberValue(item));

    /* the helper sets the values whatever the type is */
    memset(&target, 0, sizeof(target));
    target.type = cJSON_String;
    target.valueint = 77;
    returned = cJSON_SetNumberHelper(&target, number);
    printf("\n    set: return=");
    print_double(returned);
    printf(" type=%d int=%d double=", target.type, target.valueint);
    print_double(target.valuedouble);
    printf("\n");
    cJSON_Delete(item);
}

static void test_numbers(void)
{
    static const double around[] = { -2147483649.0, -2147483648.0, -2147483647.0, -1.0, 0.0, 1.0, 2147483646.0, 2147483647.0, 2147483648.0, 4294967296.0, 9007199254740992.0 };
    static const double steps[] = { -1.0, -0.75, -0.5, -0.25, 0.25, 0.5, 0.75, 1.0 };
    static const uint64_t special[] = {
        0x8000000000000000ULL, /* -0 */
        0x7FF0000000000000ULL, 0xFFF0000000000000ULL, /* infinities */
        0x7FF8000000000000ULL, 0xFFF8000000000000ULL, /* quiet NaNs */
        0x7FF8000000000123ULL, 0xFFFFFFFFFFFFFFFFULL, /* NaNs with a payload */
        0x7FF0000000000001ULL, 0xFFF0000000000001ULL, /* signalling NaNs */
        0x0000000000000001ULL, 0x8000000000000001ULL, /* smallest subnormals */
        0x0010000000000000ULL, /* DBL_MIN */
        0x7FEFFFFFFFFFFFFFULL, 0xFFEFFFFFFFFFFFFFULL /* +-DBL_MAX */
    };
    size_t i = 0;
    size_t j = 0;

    section("numbers");
    cJSON_InitHooks(NULL);
    for (i = 0; i < COUNT(around); i++)
    {
        test_number(nextafter(around[i], -INFINITY));
        test_number(around[i]);
        test_number(nextafter(around[i], INFINITY));
        for (j = 0; j < COUNT(steps); j++)
        {
            test_number(around[i] + steps[j]);
        }
    }
    for (i = 0; i < COUNT(special); i++)
    {
        test_number(from_bits(special[i]));
    }
    printf("  macro with NULL: ");
    {
        cJSON *none = NULL;
        print_double((double)cJSON_SetNumberValue(none, 5));
    }
    printf("\n");
}

static void print_type_checks(const cJSON *item)
{
    printf(" %d%d%d%d%d%d%d%d%d%d", cJSON_IsInvalid(item), cJSON_IsFalse(item), cJSON_IsTrue(item), cJSON_IsBool(item),
        cJSON_IsNull(item), cJSON_IsNumber(item), cJSON_IsString(item), cJSON_IsArray(item), cJSON_IsObject(item), cJSON_IsRaw(item));
    printf(" string=%s number=", cJSON_GetStringValue(item) == NULL ? "NULL" : cJSON_GetStringValue(item));
    print_double(cJSON_GetNumberValue(item));
    printf("\n");
}

static void test_types(void)
{
    static const int extra[] = { 0x400, 0x10000, 0x40000000, INT_MIN, INT_MIN | cJSON_String, -1, INT_MAX, ~0xFF };
    char text[] = "value";
    cJSON item;
    int type = 0;
    size_t i = 0;

    section("cJSON_Is*, cJSON_GetStringValue, cJSON_GetNumberValue");
    printf("  NULL:");
    print_type_checks(NULL);
    memset(&item, 0, sizeof(item));
    item.valuestring = text;
    item.valuedouble = 2.5;
    /* every combination of the type bits and both flags */
    for (type = 0; type < 1024; type++)
    {
        item.type = type;
        printf("  %d:", type);
        print_type_checks(&item);
    }
    for (i = 0; i < COUNT(extra); i++)
    {
        item.type = extra[i];
        printf("  %d:", extra[i]);
        print_type_checks(&item);
    }
    item.type = cJSON_String;
    item.valuestring = NULL;
    printf("  string without value:");
    print_type_checks(&item);
}

static void set_valuestring(const char *name, cJSON *object, const char *valuestring)
{
    char *returned = NULL;

    printf("  %s\n", name);
    returned = cJSON_SetValuestring(object, valuestring);
    printf("    returned ");
    print_pointer(returned);
    printf(":");
    print_text(returned);
    printf("\n");
    if (object != NULL)
    {
        printf("  ");
        print_item(object);
    }
}

static void test_set_valuestring(void)
{
    static const char *values[] = { "", "a", "abcd", "abcde", "abcdef", "a much longer value than before" };
    static const int types[] = { cJSON_Invalid, cJSON_False, cJSON_True, cJSON_NULL, cJSON_Number, cJSON_Array, cJSON_Object, cJSON_Raw,
        cJSON_String | cJSON_IsReference, cJSON_String | cJSON_StringIsConst, cJSON_String | cJSON_Number, -1, INT_MIN | cJSON_String };
    char buffer[32];
    cJSON item;
    size_t i = 0;
    int object_offset = 0;
    int value_offset = 0;

    section("cJSON_SetValuestring: owned strings");
    use_log_hooks();
    add_region("item", &item, sizeof(item));
    for (i = 0; i < COUNT(values); i++)
    {
        cJSON *owner = cJSON_CreateString("12345");
        set_valuestring(values[i], owner, values[i]);
        set_valuestring("again", owner, "xy");
        cJSON_Delete(owner);
    }
    {
        cJSON *owner = cJSON_CreateString("12345");
        allocation_count = 0;
        fail_at = 0;
        set_valuestring("allocation fails", owner, "123456");
        fail_at = -1;
        set_valuestring("itself", owner, owner->valuestring);
        set_valuestring("NULL value", owner, NULL);
        cJSON_Delete(owner);
    }
    set_valuestring("NULL object", NULL, "x");
    set_valuestring("NULL object and value", NULL, NULL);

    section("cJSON_SetValuestring: types");
    add_region("item", &item, sizeof(item));
    add_region("buffer", buffer, sizeof(buffer));
    for (i = 0; i < COUNT(types); i++)
    {
        memset(&item, 0, sizeof(item));
        strcpy(buffer, "12345");
        item.type = types[i];
        item.valuestring = buffer;
        set_valuestring("type", &item, "new");
    }
    memset(&item, 0, sizeof(item));
    item.type = cJSON_String;
    set_valuestring("no valuestring", &item, "new");
    set_valuestring("no valuestring, NULL value", &item, NULL);

    /* Both strings in one buffer at every pair of offsets: apart, touching, overlapping, identical.
     * The buffer is "abcdefg", NUL, "ABCD", NUL, "xy", NUL. */
    section("cJSON_SetValuestring: overlap");
    add_region("item", &item, sizeof(item));
    add_region("buffer", buffer, sizeof(buffer));
    for (object_offset = 0; object_offset < 16; object_offset++)
    {
        for (value_offset = 0; value_offset < 16; value_offset++)
        {
            char *returned = NULL;
            memset(buffer, 0, sizeof(buffer));
            memcpy(buffer, "abcdefg\0ABCD\0xy", 16);
            memset(&item, 0, sizeof(item));
            item.type = cJSON_String;
            item.valuestring = buffer + object_offset;
            printf("  object+%d value+%d\n", object_offset, value_offset);
            returned = cJSON_SetValuestring(&item, buffer + value_offset);
            printf("    returned ");
            print_pointer(returned);
            printf(" valuestring ");
            print_pointer(item.valuestring);
            printf(":");
            print_text(item.valuestring);
            for (i = 0; i < 16; i++)
            {
                printf(" %02x", (unsigned)(unsigned char)buffer[i]);
            }
            printf("\n");
            if ((item.valuestring < buffer) || (item.valuestring >= (buffer + sizeof(buffer))))
            {
                cJSON_free(item.valuestring);
            }
        }
    }
}

static void test_delete(void)
{
    cJSON *items[6];
    cJSON *shared = NULL;
    char constant_name[] = "constant";
    size_t i = 0;

    section("cJSON_Delete");
    use_log_hooks();
    printf("  NULL\n");
    cJSON_Delete(NULL);

    printf("  siblings, children, names\n");
    for (i = 0; i < COUNT(items); i++)
    {
        items[i] = cJSON_CreateString("value");
        items[i]->string = (char*)cJSON_strdup((const unsigned char*)"name", &global_hooks);
    }
    /* 0 -> 1 -> 2, 1 has the children 3 -> 4, 4 has the child 5 */
    items[0]->next = items[1];
    items[1]->next = items[2];
    items[1]->child = items[3];
    items[3]->next = items[4];
    items[4]->child = items[5];
    cJSON_Delete(items[0]);

    printf("  every type with child, valuestring and name\n");
    shared = cJSON_CreateTrue();
    for (i = 0; i < 1024; i = (i == 0) ? 1 : (i << 1))
    {
        cJSON *item = cJSON_CreateNull();
        int is_reference = (i == cJSON_IsReference);
        printf("  type %d\n", (int)i);
        item->type = (int)i;
        item->child = is_reference ? shared : cJSON_CreateFalse();
        item->valuestring = is_reference ? shared_text : (char*)cJSON_strdup((const unsigned char*)"v", &global_hooks);
        item->string = (i == cJSON_StringIsConst) ? constant_name : (char*)cJSON_strdup((const unsigned char*)"n", &global_hooks);
        cJSON_Delete(item);
    }
    printf("  reference with a constant name\n");
    items[0] = cJSON_CreateArrayReference(shared);
    items[0]->type |= cJSON_StringIsConst;
    items[0]->string = constant_name;
    cJSON_Delete(items[0]);
    print_item(shared);
    cJSON_Delete(shared);

    printf("  empty strings\n");
    items[0] = cJSON_CreateString("");
    items[0]->string = (char*)cJSON_strdup((const unsigned char*)"", &global_hooks);
    cJSON_Delete(items[0]);

    section("cJSON_Delete: deep and long");
    cJSON_InitHooks(NULL);
    shared = cJSON_CreateArray();
    items[0] = shared;
    for (i = 0; i < 5000; i++)
    {
        items[0]->child = cJSON_CreateArray();
        items[0] = items[0]->child;
    }
    for (i = 0; i < 100000; i++)
    {
        items[0]->next = cJSON_CreateString("x");
        items[0] = items[0]->next;
    }
    cJSON_Delete(shared);
    printf("  done\n");
}

/* Calls that crash in C. Each runs in a child; the way it ends is part of the output. */
static void crash_set_number(void)
{
    cJSON_SetNumberHelper(NULL, 1);
}

static void test_crashes(void)
{
    static const struct
    {
        const char *name;
        void (*run)(void);
    } cases[] = {
        { "cJSON_SetNumberHelper(NULL, 1)", crash_set_number }
    };
    size_t i = 0;

    section("crashes");
    for (i = 0; i < COUNT(cases); i++)
    {
        int status = 0;
        pid_t child = 0;
        fflush(stdout);
        child = fork();
        if (child == 0)
        {
            cases[i].run();
            _exit(0);
        }
        waitpid(child, &status, 0);
        printf("  %s: ", cases[i].name);
        if (WIFSIGNALED(status))
        {
            printf("signal %d\n", WTERMSIG(status));
        }
        else
        {
            printf("exit %d\n", WEXITSTATUS(status));
        }
    }
}

int main(void)
{
    test_version_and_error();
    test_init_hooks();
    test_malloc_free();
    test_strdup_and_new_item();
    test_create();
    test_numbers();
    test_types();
    test_set_valuestring();
    test_delete();
    test_crashes();
    section("end");
    cJSON_InitHooks(NULL);
    return 0;
}
