#!/bin/sh
set -eu

repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
tmp=${OV_VERIFY_TMP:-/tmp/opencode/ov-verify}
log=$tmp/last-check.log
passes=0
failures=0
skips=0
quick=0

case ${1:-} in
  --quick) quick=1 ;;
  '') ;;
  *)
    printf 'usage: %s [--quick]\n' "$0" >&2
    exit 2
    ;;
esac

mkdir -p "$tmp"
rm -rf "$tmp/gcc" "$tmp/clang" "$tmp/asan"

pass() {
  passes=$((passes + 1))
  printf 'PASS %s\n' "$1"
}

fail() {
  failures=$((failures + 1))
  printf 'FAIL %s\n' "$1"
  if [ -s "$log" ]; then
    sed 's/^/    /' "$log" >&2
  fi
}

skip() {
  skips=$((skips + 1))
  printf 'SKIP %s\n' "$1"
}

run() {
  label=$1
  shift
  printf 'RUN  %s\n' "$label"
  if "$@" >"$log" 2>&1; then
    pass "$label"
  else
    fail "$label"
  fi
}

gcc_dir=$tmp/gcc
clang_dir=$tmp/clang
asan_dir=$tmp/asan

run 'gcc configure' cmake -S "$repo" -B "$gcc_dir" -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=g++
run 'gcc build' cmake --build "$gcc_dir"
run 'gcc ctest' ctest --test-dir "$gcc_dir" --output-on-failure

run 'clang configure' cmake -S "$repo" -B "$clang_dir" -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=clang++
run 'clang build' cmake --build "$clang_dir"
run 'clang ctest' ctest --test-dir "$clang_dir" --output-on-failure

if [ "$quick" -eq 1 ]; then
  skip 'asan/ubsan configure'
  skip 'asan/ubsan build'
  skip 'asan/ubsan ctest'
else
  run 'asan/ubsan configure' cmake -S "$repo" -B "$asan_dir" -G Ninja \
    -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=g++ \
    "-DCMAKE_CXX_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer" \
    -DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined \
    -DCMAKE_SHARED_LINKER_FLAGS=-fsanitize=address,undefined
  run 'asan/ubsan build' cmake --build "$asan_dir"
  printf 'RUN  asan/ubsan ctest\n'
  if UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir "$asan_dir" --output-on-failure >"$log" 2>&1; then
    pass 'asan/ubsan ctest'
  else
    fail 'asan/ubsan ctest'
  fi
fi

run 'rust fmt' sh -c 'cd "$1" && cargo fmt --check' sh "$repo/rust"
run 'rust clippy' sh -c 'cd "$1" && cargo clippy -- -D warnings' sh "$repo/rust"
run 'rust test' sh -c 'cd "$1" && cargo test' sh "$repo/rust"
run 'rust release build' sh -c 'cd "$1" && cargo build --release' sh "$repo/rust"

header_src=$tmp/header_check.c
cat >"$header_src" <<'EOF'
#include "ov/ov.h"

int main(void) {
  OVSurface *surface = ov_surface_create(4, 4, OV_FORMAT_ARGB8888);
  if (!surface)
    return 1;
  ov_surface_clear(surface, 0xff000000u);
  ov_surface_destroy(surface);
  return 0;
}
EOF
run 'c header compile' cc -std=c11 -Wall -Wextra -Werror -I"$repo/include" -fsyntax-only "$header_src"

lib=$gcc_dir/libopenvoodoo.so
expected=$repo/scripts/expected_exports.txt

printf 'RUN  unmangled exports\n'
: >"$log"
if [ -f "$lib" ]; then
  nm -D --defined-only "$lib" | awk '{print $3}' | sort -u >"$tmp/exports.txt"
  missing=0
  while IFS= read -r symbol; do
    if ! grep -Fqx "$symbol" "$tmp/exports.txt"; then
      printf 'missing: %s\n' "$symbol" >>"$log"
      missing=1
    fi
  done <"$expected"
  if [ "$missing" -eq 0 ]; then
    pass 'unmangled exports'
  else
    fail 'unmangled exports'
  fi
else
  printf 'missing shared library: %s\n' "$lib" >>"$log"
  fail 'unmangled exports'
fi

printf 'RUN  ldd -r\n'
if ldd -r "$lib" >"$log" 2>&1 && ! grep -q 'undefined symbol' "$log"; then
  pass 'ldd -r'
else
  fail 'ldd -r'
fi

run 'git diff --check' git -C "$repo" diff --check

printf '\nSummary: %d passed, %d failed, %d skipped\n' "$passes" "$failures" "$skips"
if [ "$failures" -ne 0 ]; then
  exit 1
fi
printf 'VERIFICATION PASSED\n'
