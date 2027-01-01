# Quirks kept from the C code

| ID | Function | Quirk | In Rust |
|---|---|---|---|
| Q1 | `cJSON_CreateNumber`, `cJSON_SetNumberHelper` | NaN passes both range checks and reaches `(int)NaN`, which is undefined in C. On x86 it gives `INT_MIN` | Returns `INT_MIN` explicitly on x86 and x86-64 (a plain `as` gives 0). Other targets use `as` and are untested |
| Q2 | `cJSON_SetNumberHelper` | No NULL check, and it sets the number whatever the item's type is | Same |
| Q3 | `cJSON_SetValuestring` | Returns NULL when the new string overlaps the old one, even for the item's own string, but only if the new one is not longer | Same |
| Q4 | `cJSON_IsBool`, `cJSON_SetValuestring` | Test single type bits instead of comparing the type, so an invalid type such as `True\|Number` counts as a bool | Same |
| Q5 | `cJSON_Version` | Returns a writable static buffer that every call fills again | Same |
| Q6 | `parse_hex4`, `parse_string` | Invalid hex digits in `\uXXXX` are not an error: the result is U+0000 and 6 bytes are skipped whatever they are, which can split the next escape sequence | Same |
| Q7 | `parse_string` | `\u0000` is accepted, so the C string ends early. Raw control characters and invalid UTF-8 are accepted too | Same |
| Q8 | `buffer_skip_whitespace` | Every byte up to 32 is whitespace, NUL included: `\0[1]` parses with `ParseWithLength` | Same |
| Q9 | `skip_utf8_bom` | The BOM is only skipped if the input has at least 5 bytes: BOM + `1` fails, BOM + `12` parses | Same |
| Q10 | `parse_number` | Accepts what `strtod` accepts and stops where it stops: `01`, `1.` and `-.5` are numbers, `1-2` parses as 1 | Same |
| Q11 | `parse_number` | Uses only the first byte of the locale's decimal point. With a two-byte one (`ps_AF`), `1.5` parses as 1 and stops at the point | Same |
| Q12 | `cJSON_ParseWithOpts`, `cJSON_Parse` | A NULL string leaves the error pointer of the previous call in place. The functions with a length reset it | Same |
| Q13 | `parse_string` | The error position is one past the start when a name or string has no opening quote: `{a:1}` reports the `:` | Same |
| Q14 | `compare_double`, `print_number` | The check for lost precision passes when the 15-digit text reads back as infinity: `DBL_MAX` prints as `1.79769313486232e+308`, which parses as infinity | Same |
| Q15 | `print_number` | NaN and infinities print as `null`, and -0 as `0` | Same |
| Q16 | `print_number` | Replaces only the first byte of the locale's decimal point. With a two-byte one (`ps_AF`), 1.5 prints as `1.`, byte `AB`, `5`: invalid JSON | Same |
| Q17 | `print_string_ptr` | A NULL key or string prints as `""`. Bytes from 127 up are copied as they are, valid UTF-8 or not | Same |
| Q18 | `print_value` | A raw item without text or an item of invalid type makes the whole print fail | Same |
| Q19 | `ensure` | Asks for one byte more than needed: `null` with its terminator does not fit in 5 bytes, only in 6 | Same |
| Q20 | `cJSON_PrintPreallocated` | On failure the buffer holds partial output, which may not be terminated | Same |
| Q21 | `cJSON_PrintBuffered` | If growing the buffer fails, the `free` hook is called with NULL | Same |
| Q22 | `print_value` | No nesting limit, unlike the parser: a deep enough hand-built tree overflows the stack | Same, at about twice the depth |

## Intentional differences

| ID | Function | In C | In Rust |
|---|---|---|---|
| I1 | `cJSON_ParseWithLength`, `cJSON_ParseWithLengthOpts` | A length beyond the real buffer does no harm if parsing stops before the end of the buffer | Undefined behaviour even then: `Parser::new` builds a slice from the caller's length. Callers must pass a length that is really readable |
| I2 | `ensure` | Without `realloc`, growing an empty buffer reads 1 byte from it: `cJSON_PrintBuffered` with size 0 and custom hooks (`cJSON.c:561`) | Copies nothing. Same output |
| I3 | `print_number` | `number_buffer` has 26 bytes. With a 3-byte decimal point, a number of 24 characters needs 27 (`cJSON.c:624`). No glibc locale has such a decimal point | Larger buffer and `snprintf`. Returns false for more than 25 characters, as C does if it survives |
