# Baseline: cJSON v1.7.19 (C)

Recorded 2026-12-31. C source and tests are unmodified upstream.

| Item | Value |
|---|---|
| Upstream | https://github.com/DaveGamble/cJSON, tag `v1.7.19` |
| Upstream commit | `c859b25da02955fef659d658b8f324b5cde87be3` |
| Merge commit | `abf6234e683341579fd32ca798f890a3ad03ea58` |
| Merge conflicts | `README.md` (add/add), kept upstream's version |
| OS | Ubuntu 24.04.4 LTS on WSL2, kernel 6.6.87.2-microsoft-standard-WSL2 |
| Compiler | gcc 13.3.0 (Ubuntu 13.3.0-6ubuntu2~24.04.2) |
| Tools | cmake/ctest 3.28.3, GNU Make 4.3, git 2.43.0 |

## Summary

| Build | Compile | ctest passed | ctest failed | Unity cases |
|---|---|---|---|---|
| default | OK, 0 compiler warnings | 22/22 | 0 | 162 run, 0 failed, 1 ignored |
| sanitizers (**UBSan only, no ASan**) | OK, 0 compiler warnings | 22/22 | 0 | 162 run, 0 failed, 1 ignored |
| asan (ASan + leak detection) | OK, 0 compiler warnings | 22/22 | 0 | 162 run, 0 failed, 1 ignored |

## Commands

Run from the repo root in bash. `build/` is git-ignored.

```sh
set -o pipefail
mkdir -p build/logs

# default
cmake -S . -B build/default -DENABLE_CJSON_UTILS=ON -DENABLE_CJSON_TEST=ON 2>&1 | tee build/logs/default-configure.log
cmake --build build/default --verbose > build/logs/default-build.log 2>&1
ctest --test-dir build/default --output-on-failure 2>&1 | tee build/logs/default-ctest.log

# sanitizers
cmake -S . -B build/sanitizers -DENABLE_CJSON_UTILS=ON -DENABLE_CJSON_TEST=ON -DENABLE_SANITIZERS=ON 2>&1 | tee build/logs/sanitizers-configure.log
cmake --build build/sanitizers --verbose > build/logs/sanitizers-build.log 2>&1
ctest --test-dir build/sanitizers --output-on-failure 2>&1 | tee build/logs/sanitizers-ctest.log

# asan
cmake -S . -B build/asan -DENABLE_CJSON_UTILS=ON -DENABLE_CJSON_TEST=ON \
  -DCMAKE_C_FLAGS="-fsanitize=address -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address" \
  -DCMAKE_SHARED_LINKER_FLAGS="-fsanitize=address" > build/logs/asan-configure.log 2>&1
cmake --build build/asan --verbose -j4 > build/logs/asan-build.log 2>&1
ASAN_OPTIONS=detect_leaks=1 ctest --test-dir build/asan --output-on-failure 2>&1 | tee build/logs/asan-ctest.log
```

## Per-test results

Case counts are the same in all three builds.

| # | Test | Unity cases | default | sanitizers | asan |
|---|---|---|---|---|---|
| 1 | cJSON_test | n/a (demo program, exit code only) | Pass | Pass | Pass |
| 2 | parse_examples | 15 | Pass | Pass | Pass |
| 3 | parse_number | 6 | Pass | Pass | Pass |
| 4 | parse_hex4 | 2 | Pass | Pass | Pass |
| 5 | parse_string | 6 | Pass | Pass | Pass |
| 6 | parse_array | 4 | Pass | Pass | Pass |
| 7 | parse_object | 4 | Pass | Pass | Pass |
| 8 | parse_value | 7 | Pass | Pass | Pass |
| 9 | print_string | 3 | Pass | Pass | Pass |
| 10 | print_number | 6 (1 ignored) | Pass | Pass | Pass |
| 11 | print_array | 3 | Pass | Pass | Pass |
| 12 | print_object | 3 | Pass | Pass | Pass |
| 13 | print_value | 7 | Pass | Pass | Pass |
| 14 | misc_tests | 30 | Pass | Pass | Pass |
| 15 | parse_with_opts | 6 | Pass | Pass | Pass |
| 16 | compare_tests | 10 | Pass | Pass | Pass |
| 17 | cjson_add | 31 | Pass | Pass | Pass |
| 18 | readme_examples | 3 | Pass | Pass | Pass |
| 19 | minify_tests | 7 | Pass | Pass | Pass |
| 20 | json_patch_tests | 3 | Pass | Pass | Pass |
| 21 | old_utils_tests | 5 | Pass | Pass | Pass |
| 22 | misc_utils_tests | 1 | Pass | Pass | Pass |

## ASan result

No memory errors and no leaks reported in any of the 22 tests. The instrumentation was confirmed active: `libcjson.so` references `__asan_*` symbols, the test binaries load `libasan.so.8`, and a control program that leaks 7 bytes was reported.

## Warnings and failures (recorded, not fixed)

1. **AddressSanitizer was not enabled in the `sanitizers` build** (the `asan` build covers it). CMake's probe for `-fsanitize=address` failed and the flag was silently dropped, so the sanitizer build does **not** check memory errors or leaks. The probe compiles with the flag but links without it:

   ```
   -- Performing Test FLAG_SUPPORTED_fsanitizeaddress - Failed
   /usr/bin/ld: CMakeFiles/cmTC_fccc5.dir/src.c.o: in function `_sub_I_00099_0':
   src.c:(.text+0x18): undefined reference to `__asan_init'
   /usr/bin/ld: src.c:(.text+0x1d): undefined reference to `__asan_version_mismatch_check_v8'
   collect2: error: ld returned 1 exit status
   ```

2. `-fsanitize=integer` was also dropped, as GCC does not support it: `cc: error: unrecognized argument to '-fsanitize=' option: 'integer'`

   Sanitizer flags actually used: `-fsanitize=undefined -fsanitize=float-cast-overflow -fsanitize-address-use-after-scope -fno-sanitize-recover`

3. One case is ignored by upstream: `tests/print_number.c:105:print_number_should_print_non_number:IGNORE`

4. CMake configure warning, all builds:

   ```
   CMake Deprecation Warning at CMakeLists.txt:2 (cmake_minimum_required):
     Compatibility with CMake < 3.5 will be removed from a future version of
     CMake.
   ```

5. Warning flags unsupported by this GCC and dropped in all builds: `-Wcomma`, `-Wmissing-variable-declarations`, `-Wused-but-marked-unused`.
