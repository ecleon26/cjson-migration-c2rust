# Porting rules

1. **Drop-in C ABI.** Same function names, signatures, struct layout, constants and limits as `cJSON.h` and `cJSON_Utils.h`.
2. **Same behaviour, quirks included.** If the C looks buggy, port it as is and note it in `docs/QUIRKS.md` (created with the first entry).
3. **Memory goes through the cJSON hooks** (`cJSON_InitHooks`), defaulting to libc `malloc`/`free`/`realloc`. No Rust allocator for anything a C caller can see or free.
4. **Numbers use libc** `strtod`/`sprintf`, including the locale's decimal point (as with `ENABLE_LOCALES=ON`, the CMake default). No Rust float parsing or formatting.
5. **Only dependency: the `libc` crate.** `panic = "abort"`, so a panic never unwinds into C.
6. **Keep `unsafe` small**, with a SAFETY comment on each block.
7. **Don't consult existing Rust ports of cJSON.**
8. **Don't reproduce memory errors.** Where the C has one, keep the visible result the same and record it in `docs/QUIRKS.md` as an intentional difference.

Upstream files are not edited. Tests run unmodified through `scripts/test-rust.sh`.
