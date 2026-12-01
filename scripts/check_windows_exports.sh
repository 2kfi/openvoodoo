#!/bin/sh
set -eu

repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
tmp=${OV_WIN_EXPORTS_TMP:-${TMPDIR:-/tmp}/ov-win-exports}
arch=${1:-x64}
case "$arch" in
  x64) expected=$repo/scripts/expected_exports.txt ;;
  x86) expected=$repo/scripts/expected_exports-x86.txt ;;
esac
case "$arch" in
  x64)
    toolchain=$repo/cmake/mingw-w64-x86_64.cmake
    objdump=x86_64-w64-mingw32-objdump
    ;;
  x86)
    toolchain=$repo/cmake/mingw-w64-i686.cmake
    objdump=i686-w64-mingw32-objdump
    ;;
  *)
    printf 'usage: %s [x64|x86]\n' "$0" >&2
    exit 2
    ;;
esac
build=$tmp/build-$arch

mkdir -p "$tmp"
rm -rf "$build"

printf 'CONFIGURE Windows %s cross build\n' "$arch"
if ! cmake -S "$repo" -B "$build" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$toolchain" -DCMAKE_BUILD_TYPE=Release; then
  printf 'WINDOWS EXPORTS FAILED: configure\n' >&2
  exit 1
fi

printf 'BUILD %s openvoodoo.dll\n' "$arch"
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
$objdump -p "$dll" >"$tmp/objdump-$arch.txt"
awk '
  /^\[Ordinal\/Name Pointer\] Table/ { section = 1; next }
  section && /^[[:space:]]*$/ { section = 0 }
  section && /^[[:space:]]*\[[[:space:]]*[0-9]+[[:space:]]*\]/ { print $NF }
' "$tmp/objdump-$arch.txt" | sort -u >"$tmp/exports-$arch.txt"

missing=0
while IFS= read -r symbol; do
  [ -n "$symbol" ] || continue
  if ! grep -Fqx "$symbol" "$tmp/exports-$arch.txt"; then
    printf 'MISSING export: %s\n' "$symbol" >&2
    missing=$((missing + 1))
  fi
done <"$expected"

printf 'CHECK D3D8-D3D11 exports\n'
for symbol in Direct3DCreate8 Direct3DCreate9 D3D10CreateDevice \
  D3D10CreateDeviceAndSwapChain D3D11CreateDevice D3D11CreateDeviceAndSwapChain; do
  if grep -Fqx "$symbol" "$tmp/exports-$arch.txt"; then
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

printf 'WINDOWS %s EXPORTS PASSED (%s expected exports present)\n' "$arch" "$(wc -l <"$expected" | tr -d ' ')"
