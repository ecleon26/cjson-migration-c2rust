/*
 * Differential driver: the parser.
 *
 * Built twice by scripts/diff-test.sh, see memory.c. Each case records the result,
 * return_parse_end, the error position, the full tree and every hook call. Hand-picked
 * cases print that record, bulk cases print its length and hash.
 * DIFF_CASE=<text> prints the full record of every case whose label contains <text>.
 *
 * Runs in the repo root. LOCPATH must provide de_DE.UTF-8 and ps_AF.UTF-8.
 */

#include "cJSON.c"

#include <glob.h>
#include <locale.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdint.h>

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define SMALL_FILE 5000
#define MUTATIONS 400

/* --- record of the current case ------------------------------------------------ */

static char case_label[200];
static const char *wanted_case = NULL;
static int print_record = 0;
static uint64_t record_hash = 0;
static size_t record_length = 0;

static void emit(const char *format, ...)
{
    static char text[4096];
    va_list arguments;
    int length = 0;
    int i = 0;

    va_start(arguments, format);
    length = vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    if ((length < 0) || ((size_t)length >= sizeof(text)))
    {
        abort();
    }
    for (i = 0; i < length; i++)
    {
        record_hash = (record_hash ^ (unsigned char)text[i]) * 0x100000001b3ULL;
    }
    record_length += (size_t)length;
    if (print_record)
    {
        fputs(text, stdout);
    }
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

static void emit_bytes(const unsigned char *bytes, size_t length)
{
    size_t i = 0;
    emit("\"");
    for (i = 0; i < length; i++)
    {
        if ((bytes[i] >= ' ') && (bytes[i] <= '~') && (bytes[i] != '\\'))
        {
            emit("%c", bytes[i]);
        }
        else
        {
            emit("\\%02x", bytes[i]);
        }
    }
    emit("\"");
}

/* --- logging hooks ----------------------------------------------------------------- */

typedef struct
{
    void *start;
    size_t size;
    int number;
    int next;
} block;

static block blocks[65536];
static int buckets[4096];
static int free_blocks = 0;
static int live_blocks = 0;
static int block_number = 0;
static int fail_at = -1; /* which allocation fails, counted from 0 */

static int *bucket_of(const void *pointer)
{
    return &buckets[((uintptr_t)pointer >> 4) % COUNT(buckets)];
}

static void init_blocks(void)
{
    size_t i = 0;
    /* index 0 ends a list */
    for (i = 1; i < (COUNT(blocks) - 1); i++)
    {
        blocks[i].next = (int)i + 1;
    }
    free_blocks = 1;
}

static block *find_block(const void *pointer)
{
    int i = 0;
    for (i = *bucket_of(pointer); i != 0; i = blocks[i].next)
    {
        if (blocks[i].start == pointer)
        {
            return &blocks[i];
        }
    }
    return NULL;
}

static void *log_malloc(size_t size)
{
    void *start = NULL;
    int new_block = free_blocks;

    emit("malloc(%lu)", (unsigned long)size);
    if (block_number++ == fail_at)
    {
        emit("=NULL ");
        return NULL;
    }
    start = malloc(size);
    if ((start == NULL) || (new_block == 0))
    {
        abort();
    }
    memset(start, 0xAA, size);
    free_blocks = blocks[new_block].next;
    blocks[new_block].start = start;
    blocks[new_block].size = size;
    blocks[new_block].number = block_number;
    blocks[new_block].next = *bucket_of(start);
    *bucket_of(start) = new_block;
    live_blocks++;
    emit("=#%d ", block_number);
    return start;
}

static void log_free(void *pointer)
{
    int *link = bucket_of(pointer);
    while ((*link != 0) && (blocks[*link].start != pointer))
    {
        link = &blocks[*link].next;
    }
    if (*link == 0)
    {
        emit("free(%s) ", (pointer == NULL) ? "NULL" : "unknown");
        return;
    }
    emit("free(#%d) ", blocks[*link].number);
    {
        int freed = *link;
        *link = blocks[freed].next;
        blocks[freed].next = free_blocks;
        free_blocks = freed;
    }
    live_blocks--;
    free(pointer);
}

static cJSON_Hooks log_hooks = { log_malloc, log_free };

/* --- describing results --------------------------------------------------------------- */

static void emit_pointer(const char *name, const void *pointer)
{
    const block *found = NULL;
    if (pointer == NULL)
    {
        return;
    }
    found = find_block(pointer);
    if (found == NULL)
    {
        emit(" %s", name);
    }
    else
    {
        emit(" %s=#%d", name, found->number);
    }
}

/* the whole block: also what follows the terminator */
static void emit_string(const char *name, const char *string)
{
    const block *found = NULL;
    if (string == NULL)
    {
        return;
    }
    emit_pointer(name, string);
    emit(":");
    found = find_block(string);
    emit_bytes((const unsigned char*)string, (found != NULL) ? found->size : strlen(string));
    if (found == NULL)
    {
        emit(" usable=%lu", (unsigned long)malloc_usable_size((void*)(uintptr_t)string));
    }
}

static void emit_item(const cJSON *item)
{
    uint64_t bits = 0;
    memcpy(&bits, &item->valuedouble, sizeof(bits));
    emit("type=%d int=%d double=%016llx", item->type, item->valueint, (unsigned long long)bits);
    emit_pointer("next", item->next);
    emit_pointer("prev", item->prev);
    emit_pointer("child", item->child);
    emit_string("value", item->valuestring);
    emit_string("name", item->string);
}

static void emit_tree(const cJSON *item)
{
    for (; item != NULL; item = item->next)
    {
        emit("{");
        emit_pointer("item", item);
        emit(" ");
        emit_item(item);
        if (item->child != NULL)
        {
            emit("\n");
            emit_tree(item->child);
        }
        emit("}\n");
    }
}

static const char untouched[] = "untouched";

static void emit_position(const char *name, const char *position, const char *base)
{
    if (position == NULL)
    {
        emit(" %s=NULL", name);
    }
    else if (position == untouched)
    {
        emit(" %s=untouched", name);
    }
    else
    {
        emit(" %s=%ld", name, (long)(position - base));
    }
}

static void finish_parse(cJSON *item, const char *end, const char *base)
{
    emit("\nresult=%s", (item == NULL) ? "NULL" : "item");
    emit_position("end", end, base);
    emit_position("error", cJSON_GetErrorPtr(), base);
    emit("\n");
    emit_tree(item);
    cJSON_Delete(item);
    emit("live=%d\n", live_blocks);
}

/* --- ways to parse ----------------------------------------------------------------------- */

/* A buffer of exactly this size, so that ASan sees any read beyond it. */
static char *exact_copy(const char *data, size_t length, int terminate)
{
    char *copy = (char*)malloc(length + (terminate ? 1 : 0));
    if (copy == NULL)
    {
        abort();
    }
    memcpy(copy, data, length);
    if (terminate)
    {
        copy[length] = '\0';
    }
    return copy;
}

static void parse_length_opts(const char *data, size_t length, int require)
{
    char *copy = exact_copy(data, length, 0);
    const char *end = untouched;
    cJSON *item = NULL;

    block_number = 0;
    emit("LengthOpts(%d): ", require);
    item = cJSON_ParseWithLengthOpts(copy, length, &end, require);
    finish_parse(item, end, copy);
    free(copy);
}

static void parse_opts(const char *data, size_t length, int require)
{
    char *copy = exact_copy(data, length, 1);
    const char *end = untouched;
    cJSON *item = NULL;

    block_number = 0;
    emit("Opts(%d): ", require);
    item = cJSON_ParseWithOpts(copy, &end, require);
    finish_parse(item, end, copy);
    free(copy);
}

static void parse_plain(const char *data, size_t length)
{
    char *copy = exact_copy(data, length, 1);
    cJSON *item = NULL;

    block_number = 0;
    emit("Parse: ");
    item = cJSON_Parse(copy);
    finish_parse(item, untouched, copy);
    free(copy);

    copy = exact_copy(data, length, 0);
    block_number = 0;
    emit("WithLength: ");
    item = cJSON_ParseWithLength(copy, length);
    finish_parse(item, untouched, copy);
    free(copy);
}

static void parse_every_way(const char *data, size_t length)
{
    parse_length_opts(data, length, 0);
    parse_length_opts(data, length, 1);
    parse_opts(data, length, 0);
    parse_opts(data, length, 1);
    parse_plain(data, length);
}

/* Fails each allocation in turn, until a run needs fewer. */
static void parse_with_failures(const char *data, size_t length)
{
    int allocations = 0;
    parse_length_opts(data, length, 0);
    allocations = block_number;
    for (fail_at = 0; fail_at < allocations; fail_at++)
    {
        emit("failing %d ", fail_at);
        parse_length_opts(data, length, 0);
    }
    fail_at = -1;
}

typedef cJSON_bool (*parse_function)(cJSON * const item, parse_buffer * const input_buffer);

static const struct
{
    const char *name;
    parse_function parse;
} parse_functions[] = {
    { "value", parse_value },
    { "number", parse_number },
    { "string", parse_string },
    { "array", parse_array },
    { "object", parse_object }
};

/* The private functions, to see offset and depth afterwards. */
static void parse_directly(const char *data, size_t length, size_t offset, size_t depth)
{
    size_t i = 0;
    for (i = 0; i < COUNT(parse_functions); i++)
    {
        char *copy = exact_copy(data, length, 0);
        cJSON *item = NULL;
        parse_buffer buffer;

        memset(&buffer, 0, sizeof(buffer));
        buffer.content = (const unsigned char*)copy;
        buffer.length = length;
        buffer.offset = offset;
        buffer.depth = depth;
        buffer.hooks = global_hooks;
        block_number = 0;
        emit("%s at %lu: ", parse_functions[i].name, (unsigned long)offset);
        item = cJSON_New_Item(&global_hooks);
        item->valueint = 77;
        emit("returned=%d", parse_functions[i].parse(item, &buffer));
        emit(" offset=%ld depth=%lu length=%lu\n", (long)buffer.offset, (unsigned long)buffer.depth, (unsigned long)buffer.length);
        emit_tree(item);
        cJSON_Delete(item);
        emit("live=%d\n", live_blocks);
        free(copy);
    }
}

/* --- inputs ---------------------------------------------------------------------------------- */

typedef struct
{
    const char *data;
    size_t length;
} input;

#define TEXT(literal) { literal, sizeof(literal) - 1 }

static const input numbers[] = {
    TEXT("0"), TEXT("-0"), TEXT("0.0"), TEXT("-0.0"), TEXT("-"), TEXT("--1"), TEXT("+1"), TEXT("1"), TEXT("01"), TEXT("-01"), TEXT("007"),
    TEXT("1."), TEXT("1.5"), TEXT("-1.5"), TEXT(".5"), TEXT("-.5"), TEXT("-."), TEXT("1e5"), TEXT("1E5"), TEXT("1e+5"), TEXT("1E-5"),
    TEXT("1e"), TEXT("1e+"), TEXT("1e+-5"), TEXT("1e5.5"), TEXT("1.5.5"), TEXT("1..5"), TEXT("1-2"), TEXT("1+1"), TEXT("1e5e5"), TEXT("-e5"), TEXT("1.e5"),
    TEXT("2147483646"), TEXT("2147483647"), TEXT("2147483648"), TEXT("2147483647.5"), TEXT("-2147483647"), TEXT("-2147483648"), TEXT("-2147483649"), TEXT("-2147483648.5"),
    TEXT("1e308"), TEXT("1.7976931348623157e308"), TEXT("1.7976931348623159e308"), TEXT("1e309"), TEXT("-1e309"), TEXT("1e99999999999"), TEXT("1e-99999999999"),
    TEXT("2.2250738585072014e-308"), TEXT("4.9406564584124654e-324"), TEXT("2.4703282292062327e-324"), TEXT("2.4703282292062328e-324"), TEXT("1e-400"),
    TEXT("0.1"), TEXT("0.30000000000000004"), TEXT("9007199254740993"), TEXT("123456789012345678901234567890"), TEXT("1e00000000000000000001"),
    TEXT("0x10"), TEXT("0X1p3"), TEXT("1p3"), TEXT("1,5"), TEXT("1_0"), TEXT("1f"), TEXT("Infinity"), TEXT("-Infinity"), TEXT("inf"), TEXT("NaN"), TEXT("-NaN"), TEXT("nan"),
    TEXT("1 2"), TEXT("1\0002"), TEXT("- 1"), TEXT("1.\0005")
};

static const input strings[] = {
    TEXT("\"\""), TEXT("\"a\""), TEXT("\"hello world\""), TEXT("\""), TEXT("\"a"), TEXT("\"\\"), TEXT("\"\\\""), TEXT("\"\\\\\""), TEXT("\"\\\\\\\""),
    TEXT("\"\\b\\f\\n\\r\\t\\\"\\\\\\/\""), TEXT("\"\\a\""), TEXT("\"\\x41\""), TEXT("\"\\B\""), TEXT("\"\\ \""), TEXT("\"\\0\""), TEXT("\"ok\\q\""), TEXT("\"\\'\""),
    TEXT("\"\\u0041\""), TEXT("\"\\u00e9\""), TEXT("\"\\u00E9\""), TEXT("\"\\u20ac\""), TEXT("\"\\u0000\""), TEXT("\"a\\u0000b\""), TEXT("\"\\u0001\""),
    TEXT("\"\\u007f\\u0080\\u07ff\\u0800\\uffff\\ufffe\\ud7ff\\ue000\""),
    TEXT("\"\\ud83d\\ude00\""), TEXT("\"\\uD83D\\uDE00\""), TEXT("\"\\ud800\\udc00\""), TEXT("\"\\udbff\\udfff\""), TEXT("\"x\\ud83d\\ude00y\""),
    TEXT("\"\\ud83d\""), TEXT("\"\\ud83dabcdef\""), TEXT("\"\\ud83d\\n12345\""), TEXT("\"\\ud83d\\u0041\""), TEXT("\"\\ud83d\\ud83d\""), TEXT("\"\\ud83d\\ue000\""),
    TEXT("\"\\udc00\""), TEXT("\"\\udfff\\ud800\""), TEXT("\"\\ud83d\\ude0\""), TEXT("\"\\ud83d\\u\""), TEXT("\"\\ud83d\\\""), TEXT("\"\\ud83d\\uzzzz\""),
    TEXT("\"\\u\""), TEXT("\"\\u1\""), TEXT("\"\\u12\""), TEXT("\"\\u123\""), TEXT("\"\\u123"), TEXT("\"\\uzzzz\""), TEXT("\"\\u00g0\""), TEXT("\"\\u 041\""), TEXT("\"\\u+041\""), TEXT("\"\\U0041\""),
    /* invalid digits still skip 6 bytes, which can split the next escape sequence */
    TEXT("\"\\u123\\\\\""), TEXT("\"\\u12\\\"34\""), TEXT("\"\\u123\\\\n\""), TEXT("\"\\u123\\\\u0041\""), TEXT("\"\\u\\\\\\\\\""), TEXT("\"\\u123\\\\\\\\\""), TEXT("\"\\u123\\\\\\\"\""),
    TEXT("\"tab\there\""), TEXT("\"line\nbreak\""), TEXT("\"nul\0inside\""), TEXT("\"\\\0\""), TEXT("\"\x01\x1f\x7f\""), TEXT("\"\xc3\xa9\xff\xfe\x80\""), TEXT("'a'"), TEXT("\"a\"b\"")
};

static const input documents[] = {
    TEXT(""), TEXT(" "), TEXT("\n\t\r "), TEXT("\0"), TEXT("\0\0"), TEXT("null"), TEXT("true"), TEXT("false"), TEXT("nul"), TEXT("tru"), TEXT("fals"), TEXT("nulll"), TEXT("truefalse"),
    TEXT("NULL"), TEXT("True"), TEXT("nullnull"), TEXT(" null "), TEXT("null x"), TEXT("\x0b\x0cnull"), TEXT("\x01null"), TEXT("\x80null"), TEXT("\xa0null"),
    TEXT("["), TEXT("]"), TEXT("{"), TEXT("}"), TEXT("[]"), TEXT("{}"), TEXT("[ ]"), TEXT("{ }"), TEXT("[ "), TEXT("{ "), TEXT("[}"), TEXT("{]"), TEXT(" [ ] "), TEXT("[] []"), TEXT("[]]"), TEXT("{}}"),
    TEXT("[,]"), TEXT("[1,]"), TEXT("[1, ]"), TEXT("[,1]"), TEXT("[1,,2]"), TEXT("[1 2]"), TEXT("[1,2"), TEXT("[1,2,"), TEXT("[1"), TEXT("[1 "), TEXT("[1}"), TEXT("[1:2]"),
    TEXT("[1,2,3]"), TEXT("[ 1 , 2 , 3 ]"), TEXT("[[]]"), TEXT("[[],[]]"), TEXT("[[[[1]]]]"), TEXT("[true,false,null,1,\"a\",[],{}]"), TEXT("[[1,[2,x]],3]"), TEXT("[\"a\",\"b\\q\"]"),
    TEXT("{\"a\":1}"), TEXT("{ \"a\" : 1 }"), TEXT("{\"a\":1,\"b\":2}"), TEXT("{\"a\":1,\"a\":2}"), TEXT("{\"\":0}"), TEXT("{\"\\u0041\\n\":1}"), TEXT("{\"a\\u0000b\":1}"),
    TEXT("{\"a\"}"), TEXT("{\"a\":}"), TEXT("{\"a\":1,}"), TEXT("{\"a\":1, }"), TEXT("{,}"), TEXT("{\"a\" 1}"), TEXT("{\"a\":1 \"b\":2}"), TEXT("{a:1}"), TEXT("{1:2}"), TEXT("{\"a\"::1}"),
    TEXT("{\"a\""), TEXT("{\"a\":"), TEXT("{\"a\": "), TEXT("{\"a\":1"), TEXT("{\"a\":1,"), TEXT("{\"a"), TEXT("{\"a\\q\":1}"), TEXT("{\"a\":\"b\\q\"}"), TEXT("{\"a\":x}"), TEXT("{\"a\":1]"), TEXT("{null:1}"),
    TEXT("{\"a\":{\"b\":{\"c\":[1,{\"d\":null}]}}}"), TEXT("{\"a\":[1,2,{\"b\":x}],\"c\":1}"),
    /* BOM: only skipped if at least 5 bytes are there */
    TEXT("\xef\xbb\xbf"), TEXT("\xef\xbb\xbf" "1"), TEXT("\xef\xbb\xbf" "12"), TEXT("\xef\xbb\xbf[]"), TEXT("\xef\xbb\xbf {}"), TEXT("\xef\xbb\xbf null"), TEXT("\xef\xbb\xbf\xef\xbb\xbf[]"), TEXT("\xef\xbb[]  "), TEXT(" \xef\xbb\xbf[]"), TEXT("[\xef\xbb\xbf" "1]"), TEXT("\xef\xbb\xbf    "),
    /* embedded NULs count as whitespace */
    TEXT("[1]\0"), TEXT("[1]\0garbage"), TEXT("[1]\0\0"), TEXT("[1] \0 "), TEXT("[1,\0" "2]"), TEXT("\0[1]"), TEXT("\0\0\0[1]"), TEXT("tr\0ue"), TEXT("nul\0"), TEXT("{\"a\"\0:\0" "1\0}"), TEXT("1\0"), TEXT("1\0x"),
    TEXT("/* c */ 1"), TEXT("// c\n1"), TEXT("[1]//"), TEXT("[1]x"), TEXT("[1] x")
};

/* --- fixed random numbers ---------------------------------------------------------------------- */

static uint64_t random_state = 0;

static uint32_t next_random(uint32_t limit)
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 7;
    random_state ^= random_state << 17;
    return (uint32_t)((random_state >> 32) % limit);
}

/* 1 to 4 changes: overwrite, insert or delete a byte, or copy a piece over another. */
static size_t mutate(char *data, size_t length, size_t capacity)
{
    static const char interesting[] = "{}[]\",:\\u0dD8eE+-.1 \n\0\xef\xff/tfn";
    uint32_t changes = 1 + next_random(4);

    while (changes-- > 0)
    {
        size_t position = (length == 0) ? 0 : next_random((uint32_t)length);
        char byte = next_random(2) ? (char)next_random(256) : interesting[next_random(sizeof(interesting) - 1)];
        switch (next_random(4))
        {
            case 0:
                if (length > 0)
                {
                    data[position] = byte;
                }
                break;
            case 1:
                if (length < capacity)
                {
                    memmove(data + position + 1, data + position, length - position);
                    data[position] = byte;
                    length++;
                }
                break;
            case 2:
                if (length > 0)
                {
                    memmove(data + position, data + position + 1, length - position - 1);
                    length--;
                }
                break;
            default:
                if (length > 0)
                {
                    size_t source = next_random((uint32_t)length);
                    size_t size = 1 + next_random(16);
                    size_t last = (source > position) ? source : position;
                    size = (size > (length - last)) ? (length - last) : size;
                    memmove(data + position, data + source, size);
                }
                break;
        }
    }
    return length;
}

/* --- tests ---------------------------------------------------------------------------------------- */

static void test_inputs(const char *group, const input *inputs, size_t count, int verbose)
{
    static const char *wrappers[][2] = { { "[", "]" }, { "{\"k\":", "}" }, { "[0,", ",0]" }, { "  ", "  " } };
    char wrapped[256];
    size_t i = 0;
    size_t j = 0;

    for (i = 0; i < count; i++)
    {
        const char *data = inputs[i].data;
        size_t length = inputs[i].length;

        begin_case(verbose, "%s %lu", group, (unsigned long)i);
        emit_bytes((const unsigned char*)data, length);
        emit("\n");
        parse_every_way(data, length);
        end_case();

        begin_case(0, "%s %lu, inside other text", group, (unsigned long)i);
        for (j = 0; j < COUNT(wrappers); j++)
        {
            size_t before = strlen(wrappers[j][0]);
            size_t after = strlen(wrappers[j][1]);
            memcpy(wrapped, wrappers[j][0], before);
            memcpy(wrapped + before, data, length);
            memcpy(wrapped + before + length, wrappers[j][1], after);
            parse_every_way(wrapped, before + length + after);
        }
        end_case();

        begin_case(0, "%s %lu, every truncation", group, (unsigned long)i);
        for (j = 0; j < length; j++)
        {
            parse_every_way(data, j);
        }
        end_case();

        begin_case(0, "%s %lu, each allocation failing", group, (unsigned long)i);
        parse_with_failures(data, length);
        end_case();

        /* the private functions expect to be called on a byte of the input */
        begin_case(0, "%s %lu, private functions", group, (unsigned long)i);
        for (j = 0; j < length; j++)
        {
            parse_directly(data, length, j, 0);
            parse_directly(data, length, j, CJSON_NESTING_LIMIT - 1);
            parse_directly(data, length, j, CJSON_NESTING_LIMIT);
        }
        end_case();
    }
}

static char *read_input(const char *path, size_t *length)
{
    FILE *file = fopen(path, "rb");
    char *data = (char*)malloc(65536);
    if ((file == NULL) || (data == NULL))
    {
        abort();
    }
    *length = fread(data, 1, 65536, file);
    if (*length == 65536)
    {
        abort();
    }
    fclose(file);
    return data;
}

static void test_files(const char *mode, int bulk)
{
    static const char *patterns[] = { "tests/inputs/*", "fuzzing/inputs/*", "tests/json-patch-tests/*", "tests/json-patch-tests/.[!.]*" };
    static char mutated[65536 + 16];
    glob_t files;
    size_t i = 0;
    size_t j = 0;

    for (i = 0; i < COUNT(patterns); i++)
    {
        if (glob(patterns[i], (i == 0) ? 0 : GLOB_APPEND, NULL, &files) != 0)
        {
            abort();
        }
    }
    printf("%s: %lu files\n", mode, (unsigned long)files.gl_pathc);
    for (i = 0; i < files.gl_pathc; i++)
    {
        const char *path = files.gl_pathv[i];
        size_t length = 0;
        char *data = read_input(path, &length);

        begin_case(0, "%s %s", mode, path);
        parse_every_way(data, length);
        end_case();
        if (!bulk)
        {
            free(data);
            continue;
        }

        begin_case(0, "%s, each allocation failing", path);
        parse_with_failures(data, length);
        end_case();

        if (length <= SMALL_FILE)
        {
            for (j = 0; j < length; j++)
            {
                begin_case(0, "%s, first %lu bytes", path, (unsigned long)j);
                parse_length_opts(data, j, 0);
                parse_opts(data, j, 1);
                end_case();
            }
        }

        random_state = 0x9E3779B97F4A7C15ULL + i;
        for (j = 0; j < MUTATIONS; j++)
        {
            size_t mutated_length = 0;
            memcpy(mutated, data, length);
            mutated_length = mutate(mutated, length, sizeof(mutated));
            begin_case(0, "%s, mutation %lu", path, (unsigned long)j);
            parse_length_opts(mutated, mutated_length, (int)(j % 2));
            parse_opts(mutated, mutated_length, 1);
            end_case();
        }
        free(data);
    }
    globfree(&files);
}

/* Random sequences of tokens, which get further into the parser than random bytes. */
static void test_tokens(const char *name, const input *tokens, uint32_t token_count, const char *quote, int count)
{
    char text[512];
    int i = 0;

    random_state = 0xD1B54A32D192ED03ULL;
    for (i = 0; i < count; i++)
    {
        uint32_t remaining = 1 + next_random(12);
        size_t length = strlen(quote);
        memcpy(text, quote, length);
        while (remaining-- > 0)
        {
            const input *token = &tokens[next_random(token_count)];
            memcpy(text + length, token->data, token->length);
            length += token->length;
        }
        memcpy(text + length, quote, strlen(quote));
        length += strlen(quote);
        begin_case(0, "%s %d", name, i);
        emit_bytes((const unsigned char*)text, length);
        emit("\n");
        parse_length_opts(text, length, i % 2);
        parse_opts(text, length, 1);
        end_case();
    }
}

static const input string_tokens[] = {
    TEXT("\\"), TEXT("\\\\"), TEXT("\\\""), TEXT("\\u"), TEXT("\\u0041"), TEXT("\\u0000"), TEXT("\\ud83d"), TEXT("\\ude00"), TEXT("\\uD800\\uDFFF"), TEXT("\\n"), TEXT("\\/"), TEXT("\\t"),
    TEXT("0"), TEXT("12"), TEXT("dc0"), TEXT("F"), TEXT("g"), TEXT("u"), TEXT("n"), TEXT("\xc3\xa9"), TEXT(" "), TEXT("\0")
};

static const input number_tokens[] = {
    TEXT("0"), TEXT("1"), TEXT("9"), TEXT("25"), TEXT("2147483647"), TEXT("000"), TEXT("."), TEXT("."), TEXT("-"), TEXT("+"), TEXT("e"), TEXT("E"), TEXT("e-30"), TEXT("e30")
};

static const input document_tokens[] = {
    TEXT("["), TEXT("]"), TEXT("["), TEXT("]"), TEXT("{"), TEXT("}"), TEXT("{\"k\":"), TEXT(","), TEXT(","), TEXT(":"), TEXT("\"a\""), TEXT("\"b\":"), TEXT("1"), TEXT("-2.5"), TEXT("true"), TEXT("null"), TEXT("false"),
    TEXT(" "), TEXT("\n"), TEXT("\0"), TEXT("nul"), TEXT("\""), TEXT("[]"), TEXT("{}")
};

static void test_nesting(void)
{
    static const struct
    {
        const char *name;
        const char *open[2];
        const char *close[2];
    } kinds[] = {
        { "arrays", { "[", "[" }, { "]", "]" } },
        { "objects", { "{\"a\":", "{\"a\":" }, { "}", "}" } },
        { "mixed", { "[", "{\"a\":" }, { "]", "}" } }
    };
    static const char *centers[] = { "", "1", "x", "[]", "{}" };
    static const int depths[] = { 1, 2, 998, 999, 1000, 1001, 1002, 3000 };
    static char text[30000];
    size_t i = 0;
    size_t j = 0;
    size_t k = 0;

    for (i = 0; i < COUNT(kinds); i++)
    {
        for (j = 0; j < COUNT(depths); j++)
        {
            for (k = 0; k < COUNT(centers); k++)
            {
                size_t opened = 0;
                int level = 0;
                text[0] = '\0';
                for (level = 0; level < depths[j]; level++)
                {
                    opened += (size_t)sprintf(text + opened, "%s", kinds[i].open[level % 2]);
                }
                opened += (size_t)sprintf(text + opened, "%s", centers[k]);
                begin_case(0, "%d nested %s around '%s', not closed", depths[j], kinds[i].name, centers[k]);
                parse_every_way(text, opened);
                end_case();
                for (level = depths[j] - 1; level >= 0; level--)
                {
                    opened += (size_t)sprintf(text + opened, "%s", kinds[i].close[level % 2]);
                }
                begin_case(0, "%d nested %s around '%s'", depths[j], kinds[i].name, centers[k]);
                parse_every_way(text, opened);
                end_case();
                {
                    cJSON *item = cJSON_ParseWithLength(text, opened);
                    printf("  parsed: %d\n", item != NULL);
                    cJSON_Delete(item);
                }
            }
        }
    }
}

static void test_arguments(void)
{
    static const char broken[] = "[1, oops]";
    static const char complete[] = "{\"a\":[true,\"b\",1.5]}";
    static const size_t lengths[] = { sizeof(complete) - 1, sizeof(complete), sizeof(complete) + 100, SIZE_MAX / 2, SIZE_MAX / 2 + 1, SIZE_MAX - 1, SIZE_MAX };
    const char *end = NULL;
    int require = 0;
    size_t i = 0;

    begin_case(1, "NULL and empty arguments");
    for (require = 0; require < 2; require++)
    {
        block_number = 0;
        end = untouched;
        finish_parse(cJSON_ParseWithLengthOpts(NULL, 5, &end, require), end, NULL);
        finish_parse(cJSON_ParseWithLengthOpts(NULL, 0, NULL, require), untouched, NULL);
        finish_parse(cJSON_ParseWithLengthOpts(broken, 0, &end, require), end, broken);
        finish_parse(cJSON_ParseWithLengthOpts(broken, 0, NULL, require), untouched, broken);

        /* a NULL string leaves the previous error in place, but only for the functions without a length */
        end = untouched;
        finish_parse(cJSON_ParseWithOpts(broken, &end, require), end, broken);
        end = untouched;
        finish_parse(cJSON_ParseWithOpts(NULL, &end, require), end, broken);
        finish_parse(cJSON_Parse(NULL), untouched, broken);
        finish_parse(cJSON_ParseWithLength(NULL, 1), untouched, broken);
        finish_parse(cJSON_ParseWithOpts(broken, NULL, require), untouched, broken);
        finish_parse(cJSON_ParseWithOpts("1", NULL, require), untouched, NULL);
    }
    end_case();

    /* a length beyond the buffer works as long as parsing stops in time */
    begin_case(1, "lengths beyond the document");
    for (i = 0; i < COUNT(lengths); i++)
    {
        block_number = 0;
        end = untouched;
        finish_parse(cJSON_ParseWithLengthOpts(complete, lengths[i], &end, 0), end, complete);
    }
    end_case();
}

static void test_private_functions(void)
{
    static const char *short_digits[] = { "", "1", "1g", "12", "123", "123g", "g" };
    unsigned value = 0;
    size_t i = 0;
    size_t j = 0;

    begin_case(0, "parse_hex4, all values");
    for (value = 0; value <= 0xFFFF; value++)
    {
        char digits[5];
        sprintf(digits, "%04x", value);
        emit("%u ", parse_hex4((const unsigned char*)digits));
        sprintf(digits, "%04X", value);
        emit("%u ", parse_hex4((const unsigned char*)digits));
    }
    end_case();
    begin_case(0, "parse_hex4, every byte at every position");
    for (i = 0; i < 4; i++)
    {
        for (value = 0; value < 256; value++)
        {
            unsigned char digits[4] = { 'f', 'f', 'f', 'f' };
            digits[i] = (unsigned char)value;
            emit("%u ", parse_hex4(digits));
        }
    }
    end_case();
    begin_case(1, "parse_hex4 stops at an invalid digit");
    for (i = 0; i < COUNT(short_digits); i++)
    {
        /* nothing after the first invalid digit may be read */
        char *copy = exact_copy(short_digits[i], strlen(short_digits[i]), 1);
        emit("%u ", parse_hex4((unsigned char*)copy));
        free(copy);
    }
    emit("\n");
    end_case();

    begin_case(1, "skip_utf8_bom");
    for (i = 0; i <= 7; i++)
    {
        for (j = 0; j < 2; j++)
        {
            char *copy = exact_copy("\xef\xbb\xbf[1]x", i, 0);
            parse_buffer buffer;
            memset(&buffer, 0, sizeof(buffer));
            buffer.content = (const unsigned char*)copy;
            buffer.length = i;
            buffer.offset = j;
            emit("length %lu offset %lu: same=%d", (unsigned long)i, (unsigned long)j, skip_utf8_bom(&buffer) == &buffer);
            emit(" offset=%lu\n", (unsigned long)buffer.offset);
            free(copy);
        }
    }
    {
        parse_buffer empty;
        cJSON item;
        memset(&empty, 0, sizeof(empty));
        memset(&item, 0, sizeof(item));
        emit("no buffer: %d %d %d\n", skip_utf8_bom(NULL) == NULL, parse_value(&item, NULL), parse_number(&item, NULL));
        emit("no content: %d %d %d\n", skip_utf8_bom(&empty) == NULL, parse_value(&item, &empty), parse_number(&item, &empty));
    }
    end_case();
}

static void test_long_values(void)
{
    static char text[20000];
    int length = 0;

    for (length = 1; length < 20000; length = (length * 3) + 1)
    {
        memset(text, '7', (size_t)length);
        begin_case(0, "%d digits", length);
        parse_every_way(text, (size_t)length);
        text[length / 2] = '.';
        parse_every_way(text, (size_t)length);
        end_case();
        memset(text, 'a', (size_t)length);
        text[0] = '"';
        text[length - 1] = '"';
        begin_case(0, "string of %d bytes", length);
        parse_every_way(text, (size_t)length);
        end_case();
    }
}

static void test_locale(const char *locale)
{
    if (setlocale(LC_NUMERIC, locale) == NULL)
    {
        fprintf(stderr, "locale %s is missing, is LOCPATH set?\n", locale);
        exit(3);
    }
    begin_case(1, "locale %s", locale);
    emit("decimal point ");
    emit_bytes((const unsigned char*)localeconv()->decimal_point, strlen(localeconv()->decimal_point));
    emit("\n");
    end_case();
    test_inputs(locale, numbers, COUNT(numbers), 1);
    test_tokens(locale, number_tokens, COUNT(number_tokens), "", 5000);
    test_files(locale, 0);
    setlocale(LC_NUMERIC, "C");
}

int main(void)
{
    wanted_case = getenv("DIFF_CASE");
    init_blocks();
    cJSON_InitHooks(&log_hooks);

    test_arguments();
    test_private_functions();
    test_inputs("number", numbers, COUNT(numbers), 1);
    test_inputs("string", strings, COUNT(strings), 1);
    test_inputs("document", documents, COUNT(documents), 1);
    test_nesting();
    test_long_values();
    test_files("file", 1);
    test_tokens("random string", string_tokens, COUNT(string_tokens), "\"", 20000);
    test_tokens("random number", number_tokens, COUNT(number_tokens), "", 10000);
    test_tokens("random document", document_tokens, COUNT(document_tokens), "", 20000);
    test_locale("de_DE.UTF-8");
    test_locale("ps_AF.UTF-8");

    cJSON_InitHooks(NULL);
    test_files("libc hooks", 0);
    printf("live blocks at the end: %d\n", live_blocks);
    return 0;
}
