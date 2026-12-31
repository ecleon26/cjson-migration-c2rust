# Quirks kept from the C code

| ID | Function | Quirk | In Rust |
|---|---|---|---|
| Q1 | `cJSON_CreateNumber`, `cJSON_SetNumberHelper` | NaN passes both range checks and reaches `(int)NaN`, which is undefined in C. On x86 it gives `INT_MIN` | Returns `INT_MIN` explicitly on x86 and x86-64 (a plain `as` gives 0). Other targets use `as` and are untested |
| Q2 | `cJSON_SetNumberHelper` | No NULL check, and it sets the number whatever the item's type is | Same |
| Q3 | `cJSON_SetValuestring` | Returns NULL when the new string overlaps the old one, even for the item's own string, but only if the new one is not longer | Same |
| Q4 | `cJSON_IsBool`, `cJSON_SetValuestring` | Test single type bits instead of comparing the type, so an invalid type such as `True\|Number` counts as a bool | Same |
| Q5 | `cJSON_Version` | Returns a writable static buffer that every call fills again | Same |
