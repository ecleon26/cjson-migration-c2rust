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

## Reproduce

Diff test:

```sh
scripts/diff-test.sh
```

C line coverage, from the repo root (memory slice shown):

```sh
mkdir -p build/cov && cd build/cov
gcc -std=gnu11 -O0 --coverage -DENABLE_LOCALES -I ../.. ../../scripts/diff/memory.c -o m -lm
./m > /dev/null && gcov -f m-memory.gcda | grep -A1 "^Function 'cJSON_"
```

Planted bugs are not committed. To repeat one, copy the repo, make the edit in `rust/src/`, and run `scripts/diff-test.sh` in the copy: it must exit 1.
