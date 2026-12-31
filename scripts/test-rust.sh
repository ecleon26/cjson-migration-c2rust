#!/usr/bin/env bash
# Builds the Rust library and runs the unmodified upstream tests against it.
#
# Exit status: 0 all tests pass, 1 some tests fail, 2 the harness itself failed
# (build error, or a C implementation of cJSON found its way in).
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
out=$root/build/rust-tests
lib=$root/build/rust/debug/libcjson.a
jobs=${JOBS:-4}

# Same names and order as ctest in docs/BASELINE.md.
tests=(
    cJSON_test
    parse_examples parse_number parse_hex4 parse_string parse_array parse_object parse_value
    print_string print_number print_array print_object print_value
    misc_tests parse_with_opts compare_tests cjson_add readme_examples minify_tests
    json_patch_tests old_utils_tests misc_utils_tests
)

# Upstream's flags, minus those GCC does not support.
cflags=(
    -g -std=c89 -pedantic -Wall -Wextra -Werror -Wstrict-prototypes -Wwrite-strings -Wshadow
    -Winit-self -Wcast-align -Wformat=2 -Wmissing-prototypes -Wstrict-overflow=2 -Wcast-qual
    -Wundef -Wswitch-default -Wconversion -Wc++-compat -fstack-protector-strong
    -Wdouble-promotion -Wparentheses -Wformat-overflow -Wunused-macros -Wswitch-enum
    -DENABLE_LOCALES
)

die() {
    echo "harness error: $*" >&2
    exit 2
}
trap 'die "unexpected failure at line $LINENO"' ERR

# --- Rust library -----------------------------------------------------------

export CARGO_TARGET_DIR=$root/build/rust
cd "$root/rust"
cargo test --quiet --features test-internals </dev/null || die "layout checks failed"
cargo build --quiet --features test-internals </dev/null || die "cargo build failed"

# --- Test tree: upstream files copied as they are, plus the shim --------------

rm -rf "$out"
mkdir -p "$out/logs"
cp -a "$root/tests" "$out/tests"
cp "$root/cJSON.h" "$root/cJSON_Utils.h" "$root/test.c" "$out/"
cp "$root/scripts/shim/cJSON.c" "$out/cJSON.c"
diff -r "$root/tests" "$out/tests" || die "copied tests differ from upstream"
cd "$out"

# Every function in the public headers, and everything the shim declares.
public=$(sed -nE 's/^CJSON_PUBLIC\([^)]*\) *([A-Za-z0-9_]+)\(.*/\1/p' cJSON.h cJSON_Utils.h)
private=$(sed -nE 's/^extern [^(]*[ *]([a-z][A-Za-z0-9_]*)(\(.*)?;$/\1/p' cJSON.c)
printf '%s\n' $public $private | sort -u > symbols
missing=$(comm -23 symbols <(nm -g --defined-only "$lib" 2>/dev/null | awk 'NF == 3 { print $3 }' | sort -u))
[ -z "$missing" ] || die "not exported by the Rust library: $missing"

# --- Compile and link ---------------------------------------------------------

cc "${cflags[@]}" -Wno-error -Wno-switch-enum -c tests/unity/src/unity.c -o unity.o || die "unity does not compile"
cc "${cflags[@]}" -Wno-unused-macros -c cJSON.c -o shim.o || die "shim does not compile"

build() {
    local test=$1 source=tests/$1.c
    [ "$test" = cJSON_test ] && source=test.c
    # -y makes the linker report which file defines each symbol.
    cc "${cflags[@]}" -MD -c "$source" -o "$test.o" &&
        cc "$test.o" unity.o "$lib" -lgcc_s -lutil -lrt -lpthread -lm -ldl \
            $(sed 's/^/-Wl,-y,/' symbols) -o "tests/$test" > "logs/$test.link" 2>&1 ||
        { cat "logs/$test.link" >&2; return 1; }
}
pids=()
for test in "${tests[@]}"; do
    while [ "$(jobs -rp | wc -l)" -ge "$jobs" ]; do wait -n || true; done
    build "$test" &
    pids+=($!)
done
failed=0
for pid in "${pids[@]}"; do wait "$pid" || failed=1; done
[ "$failed" = 0 ] || die "a test does not compile or link"
echo "${#tests[@]}/${#tests[@]} tests compiled and linked against $lib"

# --- No C implementation ------------------------------------------------------

[ -z "$(nm --defined-only shim.o)" ] || die "the shim defines symbols"
for test in "${tests[@]}"; do
    included=$(tr -s ' \\' '\n' < "$test.d" | grep -E 'cJSON(_Utils)?\.c$' | xargs -r realpath | sort -u || true)
    [ -z "$included" ] || [ "$included" = "$out/cJSON.c" ] || die "$test includes a C implementation: $included"
    defined=$(nm -g --defined-only "$test.o" unity.o | awk 'NF == 3 { print $3 }' | sort -u | comm -12 - symbols)
    [ -z "$defined" ] || die "$test defines cJSON symbols in C: $defined"
    definitions=$(grep ': definition of ' "logs/$test.link") || die "$test does not use the library"
    # *.rcgu.o members are rustc output; C bundled into the archive would have another name.
    ! grep -vE '/libcjson\.a\(cjson[^)]*\.rcgu\.o\): definition of ' <<< "$definitions" ||
        die "$test takes cJSON symbols from something other than the Rust crate"
    ! ldd "tests/$test" | grep -i cjson || die "$test loads a cJSON shared library"
done
echo "no C implementation: every cJSON symbol is defined by the Rust crate in libcjson.a"

# --- Run ------------------------------------------------------------------------

cd tests
passed=0
number=0
for test in "${tests[@]}"; do
    number=$((number + 1))
    status=0
    # A core limit of 1 stops crash dumps even where core_pattern is a pipe, as on WSL.
    { timeout 60 prlimit --core=1 "./$test" > "../logs/$test.log" 2>&1; } 2> /dev/null || status=$?
    if [ "$status" = 0 ]; then
        passed=$((passed + 1))
        printf '%2d  PASS  %s\n' "$number" "$test"
    else
        reason=$(grep -a -m1 -oE 'not implemented: .*|:FAIL.*' "../logs/$test.log" || true)
        printf '%2d  FAIL  %-17s exit %-3d  %s\n' "$number" "$test" "$status" "$reason"
    fi
done
echo "passed $passed, failed $((number - passed)), total $number"
if [ "$passed" != "$number" ]; then exit 1; fi
