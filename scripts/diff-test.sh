#!/usr/bin/env bash
# Builds each driver in scripts/diff/ twice, against the original C and against the
# Rust library, runs both under AddressSanitizer and diffs what they print.
# The cases in scripts/diff/c-errors/ make the C code itself access memory it must not:
# there C has to cause an ASan report and Rust must not, with the same output otherwise.
#
# Exit status: 0 no difference, 1 a difference or a failed run, 2 build error.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
out=$root/build/diff
target=x86_64-unknown-linux-gnu
lib=$root/build/rust-asan/$target/release/libcjson.a

die() {
    echo "diff-test error: $*" >&2
    exit 2
}

rm -rf "$out"
mkdir -p "$out"

# Release code, as shipped. RUSTC_BOOTSTRAP lets the stable compiler accept -Zsanitizer.
(cd "$root/rust" && RUSTC_BOOTSTRAP=1 RUSTFLAGS="-Zsanitizer=address -g" CARGO_TARGET_DIR=$root/build/rust-asan \
    cargo build --quiet --release --features test-internals --target "$target" </dev/null) || die "cargo build failed"

# Locales with a comma, a two-byte and a three-byte decimal point. Made here as none may be installed.
export LOCPATH=$root/build/locale
mkdir -p "$LOCPATH"
for locale in de_DE ps_AF "$root/scripts/diff/c-errors/long_point.locale"; do
    compiled=$LOCPATH/$(basename "$locale" .locale).UTF-8
    [ -d "$compiled" ] || localedef -i "$locale" -f UTF-8 "$compiled" || die "cannot generate locale $locale"
done

flags=(-std=gnu11 -g -Wall -Wextra -Wno-unused-function -fsanitize=address -fno-omit-frame-pointer -DENABLE_LOCALES)
result=0

# build <source> <name> [flags]: makes <name>-c and <name>-rust
build() {
    local source=$1 name=$2
    shift 2
    # The include path decides which cJSON.c the driver gets.
    cc "${flags[@]}" "$@" -I "$root" "$source" -o "$out/$name-c" -lm || die "$name does not build against C"
    cc "${flags[@]}" "$@" -I "$root/scripts/shim" -idirafter "$root" -c "$source" -o "$out/$name-rust.o" ||
        die "$name does not build against Rust"
    ! nm --defined-only "$out/$name-rust.o" | grep -E ' cJSON_' || die "the Rust build of $name contains C code of cJSON"
    cc -fsanitize=address "$out/$name-rust.o" "$lib" -lgcc_s -lpthread -lm -ldl -o "$out/$name-rust" ||
        die "$name does not link against Rust"
}

# compare <name>: diffs <name>-c.out and <name>-rust.out
compare() {
    local name=$1
    if diff -u "$out/$name-c.out" "$out/$name-rust.out" > "$out/$name.diff"; then
        echo "$name: identical"
    else
        result=1
        echo "$name: DIFFERENT, $(grep -cE '^[-+][^-+]' "$out/$name.diff") changed lines, see $out/$name.diff"
        head -40 "$out/$name.diff"
    fi
}

names=()
for source in "$root"/scripts/diff/*.c; do
    names+=("$(basename "$source" .c)")
    build "$source" "${names[-1]}"
done
build "$root/scripts/diff/c-errors/printer.c" c-errors -fsanitize-recover=address

# rustc's ASan build needs about 1,200 bytes of stack for each level of a printed tree, the
# normal build 64 and C 128. So both sides get more than the usual 8 MB for the deepest trees.
ulimit -s 65536 || die "cannot raise the stack limit"

# All at once, from the repo root because drivers read the upstream test inputs.
cd "$root"
declare -A pids
for name in "${names[@]}"; do
    for side in c rust; do
        ASAN_OPTIONS=detect_leaks=1 timeout 300 "$out/$name-$side" > "$out/$name-$side.out" 2> "$out/$name-$side.err" &
        pids[$name-$side]=$!
    done
done
for name in "${names[@]}"; do
    for side in c rust; do
        status=0
        wait "${pids[$name-$side]}" || status=$?
        echo "$name-$side: exit $status, $(wc -l < "$out/$name-$side.out") lines"
        if [ "$status" != 0 ]; then
            result=1
            grep -m5 -A1 -E 'ERROR|SUMMARY|panicked|missing' "$out/$name-$side.err" || true
        fi
    done
    compare "$name"
done

echo "Memory errors in the C code:"
for case in $("$out/c-errors-c"); do
    for side in c rust; do
        status=0
        ASAN_OPTIONS=halt_on_error=0 timeout 60 "$out/c-errors-$side" "$case" \
            > "$out/$case-$side.out" 2> "$out/$case-$side.err" || status=$?
        reports=$(grep -c 'ERROR: AddressSanitizer' "$out/$case-$side.err" || true)
        echo "$case-$side: exit $status, $reports ASan report(s)"
        if [ "$status" != 0 ] || { [ "$side" = rust ] && [ -s "$out/$case-rust.err" ]; }; then
            result=1
            head -20 "$out/$case-$side.err"
        fi
    done
    if grep -q 'ERROR: AddressSanitizer' "$out/$case-c.err"; then
        # what, how much, and where in cJSON.c
        grep -m1 -oE 'AddressSanitizer: [a-z-]+' "$out/$case-c.err" | sed 's/^/    /'
        grep -m1 -oE '^(READ|WRITE) of size [0-9]+' "$out/$case-c.err" | sed 's/^/    /'
        grep -m1 -oE 'in [a-z_]+ [^ ]*cJSON\.c:[0-9]+' "$out/$case-c.err" | sed "s|$root/||; s/^/    /"
    else
        result=1
        echo "$case: C no longer causes a report"
    fi
    compare "$case"
done
exit "$result"
