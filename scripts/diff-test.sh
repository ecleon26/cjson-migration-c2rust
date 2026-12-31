#!/usr/bin/env bash
# Builds each driver in scripts/diff/ twice, against the original C and against the
# Rust library, runs both under AddressSanitizer and diffs what they print.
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

# Locales with a comma and with a two-byte decimal point. Made here as none may be installed.
export LOCPATH=$root/build/locale
mkdir -p "$LOCPATH"
for locale in de_DE ps_AF; do
    [ -d "$LOCPATH/$locale.UTF-8" ] || localedef -i "$locale" -f UTF-8 "$LOCPATH/$locale.UTF-8" ||
        die "cannot generate locale $locale"
done

flags=(-std=gnu11 -g -Wall -Wextra -Wno-unused-function -fsanitize=address -fno-omit-frame-pointer -DENABLE_LOCALES)
result=0
declare -A pids

for source in "$root"/scripts/diff/*.c; do
    name=$(basename "$source" .c)

    # The include path decides which cJSON.c the driver gets.
    cc "${flags[@]}" -I "$root" "$source" -o "$out/$name-c" -lm || die "$name does not build against C"
    cc "${flags[@]}" -I "$root/scripts/shim" -idirafter "$root" -c "$source" -o "$out/$name-rust.o" ||
        die "$name does not build against Rust"
    ! nm --defined-only "$out/$name-rust.o" | grep -E ' cJSON_' || die "the Rust build of $name contains C code of cJSON"
    cc -fsanitize=address "$out/$name-rust.o" "$lib" -lgcc_s -lpthread -lm -ldl -o "$out/$name-rust" ||
        die "$name does not link against Rust"

    # Both at once, from the repo root because drivers read the upstream test inputs.
    cd "$root"
    for side in c rust; do
        ASAN_OPTIONS=detect_leaks=1 timeout 120 "$out/$name-$side" > "$out/$name-$side.out" 2> "$out/$name-$side.err" &
        pids[$side]=$!
    done
    for side in c rust; do
        status=0
        wait "${pids[$side]}" || status=$?
        echo "$name-$side: exit $status, $(wc -l < "$out/$name-$side.out") lines"
        if [ "$status" != 0 ]; then
            result=1
            grep -m5 -A1 -E 'ERROR|SUMMARY|panicked|missing' "$out/$name-$side.err" || true
        fi
    done
    if diff -u "$out/$name-c.out" "$out/$name-rust.out" > "$out/$name.diff"; then
        echo "$name: identical"
    else
        result=1
        echo "$name: DIFFERENT, $(grep -cE '^[-+][^-+]' "$out/$name.diff") changed lines, see $out/$name.diff"
        head -40 "$out/$name.diff"
    fi
done
exit "$result"
