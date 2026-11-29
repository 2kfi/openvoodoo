#!/bin/sh
set -eu

repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
tmp=${OV_WIN_EXPORTS_TMP:-${TMPDIR:-/tmp}/ov-win-exports}
build=$tmp/build
expected=$repo/scripts/expected_exports.txt
toolchain=$repo/cmake/mingw-w64-x86_64.cmake

mkdir -p "$tmp"
rm -rf "$build"

printf 'CONFIGURE windows cross build\n'
if ! cmake -S "$repo" -B "$build" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$toolchain" -DCMAKE_BUILD_TYPE=Release; then
  printf 'WINDOWS EXPORTS FAILED: configure\n' >&2
  exit 1
fi

printf 'BUILD openvoodoo.dll\n'
if ! cmake --build "$build" --target openvoodoo; then
  printf 'WINDOWS EXPORTS FAILED: build\n' >&2
  exit 1
fi

dll=$build/libopenvoodoo.dll
if [ ! -f "$dll" ]; then
  printf 'WINDOWS EXPORTS FAILED: missing DLL: %s\n' "$dll" >&2
  exit 1
fi

printf 'INSPECT PE exports\n'
x86_64-w64-mingw32-objdump -p "$dll" >"$tmp/objdump.txt"
awk '
  /^\[Ordinal\/Name Pointer\] Table/ { section = 1; next }
  section && /^[[:space:]]*$/ { section = 0 }
  section && /^[[:space:]]*\[[[:space:]]*[0-9]+[[:space:]]*\]/ { print $NF }
' "$tmp/objdump.txt" | sort -u >"$tmp/exports.txt"

missing=0
while IFS= read -r symbol; do
  [ -n "$symbol" ] || continue
  if ! grep -Fqx "$symbol" "$tmp/exports.txt"; then
    printf 'MISSING export: %s\n' "$symbol" >&2
    missing=$((missing + 1))
  fi
done <"$expected"

printf 'CHECK D3D8-D3D12 exports\n'
for symbol in Direct3DCreate8 Direct3DCreate9 D3D10CreateDevice \
  D3D10CreateDeviceAndSwapChain D3D11CreateDevice D3D11CreateDeviceAndSwapChain \
  D3D12CreateDevice D3D12GetDebugInterface; do
  if grep -Fqx "$symbol" "$tmp/exports.txt"; then
    printf '  found: %s\n' "$symbol"
  else
    printf 'MISSING required D3D export: %s\n' "$symbol" >&2
    missing=$((missing + 1))
  fi
done

if [ "$missing" -ne 0 ]; then
  printf 'WINDOWS EXPORTS FAILED: %d missing export(s)\n' "$missing" >&2
  exit 1
fi

printf 'WINDOWS EXPORTS PASSED (%s expected exports present)\n' "$(wc -l <"$expected" | tr -d ' ')"
