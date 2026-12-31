# Defects in the port

| ID | Function | Symptom | Root cause | Category | Found by | Fix commit |
|---|---|---|---|---|---|---|
| D1 | `cJSON_GetStringValue`, `cJSON_GetNumberValue`, `cJSON_IsBool` | 3 × `error[E0308]: mismatched types` (`bool` / `i32`) | Mixed Rust `bool` with C's `int`-based `cJSON_bool`: the shared type check returned `cJSON_bool` but was used as a condition, and `IsBool` returned a `bool` | Compile error, type mapping | First `cargo build` | `249c4bd` (fixed before the raw commit, which had to compile) |

## Memory slice: differential test

No behavioural defects: `scripts/diff-test.sh` was identical on its first run against the raw commit (3,125 lines each).

Observed, not counted as a defect: `cJSON_SetNumberHelper(NULL, 1)` crashes in both, but in a Rust **debug** build it ends with SIGABRT (rustc's own NULL check) instead of SIGSEGV. The release build, which the script tests, matches C.
