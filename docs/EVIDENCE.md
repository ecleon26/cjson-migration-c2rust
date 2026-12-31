# Evidence that the port matches the C code

`scripts/diff-test.sh` builds each driver in `scripts/diff/` against the original C and against Rust, runs both under ASan with leak detection, and diffs the output. A slice also has to pass two checks of the driver itself: planted bugs must show up as differences, and the driver must reach the C code it claims to test.

## Memory slice (`scripts/diff/memory.c`)

Result: identical, 3,125 lines per side.

**Covers:** the 34 functions of the slice. NULL arguments, 10 hook combinations, every hook call with size and order, allocation failure at the 1st, 2nd and 3rd call, all 1,024 type values, numbers around `INT_MIN`/`INT_MAX`, infinities, NaNs, 256 overlap layouts in `cJSON_SetValuestring`, delete order, deep and long trees, and one call that crashes in C.

**C line coverage:** 100% of all 34 functions.

**Planted bugs:** 19 of 19 caught.

| # | Bug planted in the Rust code | Caught |
|---|---|---|
| 1 | NaN converts to 0 instead of `INT_MIN` | Yes |
| 2 | New item not zeroed | Yes |
| 3 | `cJSON_strdup` one byte short | Yes |
| 4 | `realloc` kept with custom hooks | Yes |
| 5 | `realloc` never set | Yes |
| 6 | Overlap check off by one, new string first | Yes |
| 7 | Overlap check off by one, old string first | Yes |
| 8 | Equal-length `SetValuestring` reallocates | Yes |
| 9 | Old valuestring leaked | Yes |
| 10 | `cJSON_Is*` does not mask the type | Yes |
| 11 | `cJSON_IsBool` compares instead of testing bits | Yes |
| 12 | `cJSON_CreateBool` accepts only 1 as true | Yes |
| 13 | Constant name freed | Yes |
| 14 | Children of a reference freed | Yes |
| 15 | Item leaked when copying its string fails | Yes |
| 16 | `cJSON_free` bypasses the hooks | Yes |
| 17 | `cJSON_SetNumberHelper` checks for NULL | Yes |
| 18 | `cJSON_SetValuestring` accepts references | Yes |
| 19 | String reference created without its flag | Yes |

## Parser slice (`scripts/diff/parser.c`)

Result: identical, 121,683 lines per side, 111,763 cases. Each case records the result, `return_parse_end`, error position, full tree (with every byte of each string block) and every hook call. Bulk cases print a hash of that record.

**Covers:**

- All 43 files in `tests/inputs`, `fuzzing/inputs` and `tests/json-patch-tests`, with each allocation failing in turn
- Every truncation of the 42 files up to 5,000 bytes, and 400 mutations of each file (fixed seed)
- 256 hand-picked numbers, strings and documents: every entry point, every truncation, each allocation failing, and the private functions at every offset, checking offset and depth
- 50,000 random token sequences (fixed seed)
- Nesting from 1 to 3,000, including 999, 1,000 and 1,001
- Exact-size buffers without a terminator, and lengths up to `SIZE_MAX`
- Numbers and files with a comma locale (`de_DE`) and a two-byte decimal point (`ps_AF`)

**C line coverage:** 100% of 11 of the 14 functions. 3 lines never run, and none can be reached through the public API:

| `cJSON.c` | Function | Why it cannot run |
|---|---|---|
| 790 | `utf16_literal_to_utf8` | Code points above 0x10FFFF: a surrogate pair cannot encode one |
| 879 | `parse_string` | Repeats the loop condition |
| 1089 | `buffer_skip_whitespace` | NULL buffer: no caller passes one |

**Planted bugs:** 32 of 32 caught.

| # | Bug planted in the Rust code | Caught |
|---|---|---|
| 1 | Byte 32 is not whitespace | Yes |
| 2 | Offset not stepped back when only whitespace is left | Yes |
| 3 | BOM skipped in inputs under 5 bytes | Yes |
| 4 | `ParseWithOpts(NULL)` resets the error | Yes |
| 5 | `valueint` not set for `true` | Yes |
| 6 | Nesting limit one too high | Yes |
| 7 | Depth restored on failure | Yes |
| 8 | Depth not lowered on success | Yes |
| 9 | Decimal point of the locale ignored | Yes |
| 10 | `E` not part of a number | Yes |
| 11 | Number buffer one byte too large | Yes |
| 12 | Offset moves past everything that looks like a number | Yes |
| 13 | Invalid hex digits rejected | Yes |
| 14 | Any surrogate accepted as second half | Yes |
| 15 | U+DBFF not a first half | Yes |
| 16 | Second half not checked for `\u` | Yes |
| 17 | `\u` literal may run past the closing quote | Yes |
| 18 | Escaped slash rejected | Yes |
| 19 | Offset kept when a string does not end | Yes |
| 20 | String buffer leaked on a bad escape | Yes |
| 21 | String buffer size ignores escapes | Yes |
| 22 | Head's `prev` not set | Yes |
| 23 | Item's `prev` not set | Yes |
| 24 | Name also left in `valuestring` | Yes |
| 25 | No check for input after a comma in an object | Yes |
| 26 | Offset not stepped back when input ends after a bracket | Yes |
| 27 | Array may end with a brace | Yes |
| 28 | Children leaked on failure | Yes |
| 29 | Error position not limited to the input | Yes |
| 30 | `return_parse_end` not set on failure | Yes |
| 31 | Whitespace before the terminator rejected | Yes |
| 32 | Document item leaked on failure | Yes |

## Reproduce

Diff test:

```sh
scripts/diff-test.sh
```

C line coverage, from the repo root after `scripts/diff-test.sh` has made the locales. Use `slice=memory` for the other slice:

```sh
slice=parser
mkdir -p build/cov
(cd build/cov && gcc -std=gnu11 -O0 --coverage -DENABLE_LOCALES -I ../.. ../../scripts/diff/$slice.c -o c -lm)
LOCPATH=$PWD/build/locale build/cov/c > /dev/null
(cd build/cov && gcov -f c-$slice.gcda)
```

Planted bugs are not committed. To repeat one, copy the repo, make the edit in `rust/src/`, and run `scripts/diff-test.sh` in the copy: it must exit 1.
