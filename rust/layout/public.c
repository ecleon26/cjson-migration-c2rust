/* Prints the layout and constants of cJSON.h. Compared with the Rust types by src/layout.rs. */
#include <stdio.h>
#include "../../cJSON.h"
#include "print_layout.h"

int main(void)
{
    TYPE(cJSON);
    FIELD(cJSON, next);
    FIELD(cJSON, prev);
    FIELD(cJSON, child);
    FIELD(cJSON, type);
    FIELD(cJSON, valuestring);
    FIELD(cJSON, valueint);
    FIELD(cJSON, valuedouble);
    FIELD(cJSON, string);
    TYPE(cJSON_Hooks);
    FIELD(cJSON_Hooks, malloc_fn);
    FIELD(cJSON_Hooks, free_fn);
    TYPE(cJSON_bool);
    CONSTANT(CJSON_VERSION_MAJOR);
    CONSTANT(CJSON_VERSION_MINOR);
    CONSTANT(CJSON_VERSION_PATCH);
    CONSTANT(cJSON_Invalid);
    CONSTANT(cJSON_False);
    CONSTANT(cJSON_True);
    CONSTANT(cJSON_NULL);
    CONSTANT(cJSON_Number);
    CONSTANT(cJSON_String);
    CONSTANT(cJSON_Array);
    CONSTANT(cJSON_Object);
    CONSTANT(cJSON_Raw);
    CONSTANT(cJSON_IsReference);
    CONSTANT(cJSON_StringIsConst);
    CONSTANT(CJSON_NESTING_LIMIT);
    CONSTANT(CJSON_CIRCULAR_LIMIT);
    return 0;
}
