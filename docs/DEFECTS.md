# Defects in the port

| ID | Function | Symptom | Root cause | Category | Found by | Fix commit |
|---|---|---|---|---|---|---|
| D1 | `cJSON_GetStringValue`, `cJSON_GetNumberValue`, `cJSON_IsBool` | 3 × `error[E0308]: mismatched types` (`bool` / `i32`) | Mixed Rust `bool` with C's `int`-based `cJSON_bool`: the shared type check returned `cJSON_bool` but was used as a condition, and `IsBool` returned a `bool` | Compile error, type mapping | First `cargo build` | `249c4bd` (fixed before the raw commit, which had to compile) |
| D2 | Parser module | `error[E0425]: cannot find type c_int in this scope` | `c_int` missing from the `libc` import | Compile error, import | First `cargo build` after the raw commit | `5adf704` |
| D3 | `skip_utf8_bom` | `error[E0596]: cannot borrow parser as mutable, as it is immutable for the pattern guard` | Called a method that changes the parser inside a match guard, where bindings are read-only | Compile error, borrowing | First `cargo build` after the raw commit | `7825c0b` |
| D4 | `ensure` | Growing a buffer without `realloc` copied `offset` bytes instead of `offset + 1`, or crashed for offset `SIZE_MAX`, when the buffer claimed length 0 | The guard against the C's read from an empty buffer (I2) covered every buffer with length 0, not just offset 0 | Logic, private calls only | `scripts/diff-test.sh` | `af463c1` |

## Memory slice: differential test

No behavioural defects: `scripts/diff-test.sh` was identical on its first run against the raw commit (3,125 lines each).

Observed, not counted as a defect: `cJSON_SetNumberHelper(NULL, 1)` crashes in both, but in a Rust **debug** build it ends with SIGABRT (rustc's own NULL check) instead of SIGSEGV. The release build, which the script tests, matches C.

## Parser slice: differential test

No behavioural defects: `scripts/diff-test.sh` was identical on its first run against the parser (120,226 lines each, 121,683 after three hidden input files were added). The Rust debug build also gives the same output, without a panic.

## Printer slice: differential test

The raw commit built without errors. The diff test found D4, and is identical since (312,422 lines each). Release and debug builds without ASan give the same output.

Observed, not counted as a defect: the ASan build of Rust overflowed the usual 8 MB stack on a tree 12,000 levels deep. rustc's ASan instrumentation takes about 1,200 bytes of stack a level. The normal release build takes 64 (C: 128) and passes with 8 MB. `scripts/diff-test.sh` now gives both sides 64 MB.
