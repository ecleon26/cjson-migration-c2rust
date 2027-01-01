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

## Printer slice (`scripts/diff/printer.c`)

Result: identical, 312,422 lines per side: 13,546 cases and 274,356 single numbers. Each case records the result, the whole output block (beyond the terminator too) and every hook call.

**Covers:**

- The 24 of the 43 input files that are valid JSON, hand-built trees and 4,000 random trees (fixed seed): all four functions, with libc, custom hooks, and custom hooks with `realloc`
- `cJSON_PrintBuffered` with sizes 0, 1, exact, one and two more, oversized and negative
- `cJSON_PrintPreallocated` at every length from 0 to 6 past the text, comparing the whole buffer (the 24 files, and trees of up to about 600 characters or 60 levels)
- Each `malloc` and `realloc` failing in turn
- 200,000 random doubles (fixed seed), and 1,636 special ones with 7 `valueint` values each. Again with `de_DE` and `ps_AF` (20,000 random)
- Every byte 1-255 in strings and keys, all 1,028 type values from -2 to 1,025, NULL strings and keys, raw items
- Up to 12,000 levels deep, and 50,000 elements
- The private functions on print buffers in every state, and `ensure` with sizes around `INT_MAX / 2`, `INT_MAX` and `SIZE_MAX`

**Memory errors in the C code** (`scripts/diff/c-errors/printer.c`): kept apart from the rest. C has to cause an ASan report and Rust must not. The output is identical.

| Case | ASan report for C | Rust |
|---|---|---|
| `prebuffer_0`, `ensure_empty` | `use-after-poison`, READ of size 1 in `ensure`, `cJSON.c:561` | None |
| `long_decimal_point` | `stack-buffer-overflow`, WRITE of size 27 in `print_number`, `cJSON.c:624` | None |

ASan rounds `malloc(0)` up to one byte, so the driver itself marks that byte as off limits. The second case uses a locale made for the test.

**C line coverage:** 100% of 11 of the 14 functions. 4 lines never run in this driver:

| `cJSON.c` | Function | Why |
|---|---|---|
| 576 | `update_offset` | NULL buffer: only called after a successful print |
| 631 | `print_number` | Text too long: only after the overflow above, so it runs in `c-errors` |
| 1294-1295 | `print` | Nothing can fail once `printed` is set |

**Planted bugs:** 46 of 46 caught. Bug 39 was missed at first, and led to the "format values" case.

| # | Bug planted in the Rust code | Caught |
|---|---|---|
| 1 | Sizes above half of `INT_MAX` start one too early | Yes |
| 2 | Buffer grows by half instead of doubling | Yes |
| 3 | Above half of `INT_MAX` only the needed size is allocated | Yes |
| 4 | `INT_MAX` itself rejected as needed size | Yes |
| 5 | No spare byte in `ensure` | Yes |
| 6 | Buffer grows although the text just fits | Yes |
| 7 | Offset at the end of the buffer accepted | Yes |
| 8 | `noalloc` ignored | Yes |
| 9 | `realloc` never used to grow | Yes |
| 10 | Buffer leaked when growing fails | Yes |
| 11 | Length kept when growing fails | Yes |
| 12 | One byte of an empty buffer copied, as in C | Yes, in `c-errors` |
| 13 | Byte at the offset not copied when growing | Yes |
| 14 | Equal numbers compared with `<` | Yes |
| 15 | Tolerance relative to the first number only | Yes |
| 16 | Tolerance not scaled | Yes |
| 17 | Infinity printed as a number | Yes |
| 18 | `valueint` ignored when choosing the format | Yes |
| 19 | 15 digits even if that loses precision | Yes |
| 20 | 16 digits instead of 17 | Yes |
| 21 | Decimal point of the locale kept | Yes |
| 22 | Numbers limited to 24 characters | Yes |
| 23 | Numbers of 26 characters accepted | Yes, in `c-errors` |
| 24 | Number written without its terminator | Yes |
| 25 | Slash escaped | Yes |
| 26 | Byte 31 not escaped | Yes |
| 27 | Uppercase hex digits | Yes |
| 28 | NULL string printed as `null` | Yes |
| 29 | String reserves one byte too many | Yes |
| 30 | Raw item without text printed as empty | Yes |
| 31 | Type not masked | Yes |
| 32 | No space after the comma in formatted arrays | Yes |
| 33 | Array does not raise the depth | Yes |
| 34 | Depth not lowered after an array | Yes |
| 35 | Array bracket left behind on failure is terminated | Yes |
| 36 | Opening brace reserves one byte too few | Yes |
| 37 | Space instead of a tab after the colon | Yes |
| 38 | Closing brace indented one tab too far | Yes |
| 39 | `format` counts only if it is 1 | Yes, after adding a case |
| 40 | First buffer of 255 bytes | Yes |
| 41 | Final block one byte larger | Yes |
| 42 | Buffer leaked when printing fails | Yes |
| 43 | `PrintBuffered` does not pass NULL to `free` after a failed allocation | Yes |
| 44 | `PrintBuffered` rejects size 0 | Yes |
| 45 | `PrintBuffered` always formats | Yes |
| 46 | `PrintPreallocated` may grow its buffer | Yes |

## Reproduce

Diff test:

```sh
scripts/diff-test.sh
```

C line coverage, from the repo root after `scripts/diff-test.sh` has made the locales. Use `slice=memory` or `slice=printer` for the other slices:

```sh
slice=parser
mkdir -p build/cov
(cd build/cov && gcc -std=gnu11 -O0 --coverage -DENABLE_LOCALES -I ../.. ../../scripts/diff/$slice.c -o c -lm)
LOCPATH=$PWD/build/locale build/cov/c > /dev/null
(cd build/cov && gcov -f c-$slice.gcda)
```

Planted bugs are not committed. To repeat one, copy the repo, make the edit in `rust/src/`, and run `scripts/diff-test.sh` in the copy: it must exit 1. On WSL, run it with `prlimit --core=1:1`: planted bugs can crash, and each crash dump goes to `%TEMP%\wsl-crashes` on the Windows drive.
