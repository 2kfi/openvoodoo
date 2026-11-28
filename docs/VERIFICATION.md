# Verification

`scripts/verify.sh` is the repeatable check for the clean-room C++/Rust compatibility layer.
Run it from anywhere; it resolves the repository root from the script location. All build
artifacts go under `/tmp/opencode/ov-verify`, never into the source tree.

## Prerequisites

- CMake, Ninja, `g++`, `clang++`, `cc`, `nm`, `ldd`
- Rust toolchain with `cargo` (fmt, clippy, test, release build)
- Git (for `git diff --check`)

## Commands

```sh
scripts/verify.sh            # full: GCC, Clang, ASan/UBSan, Rust, ABI/export checks
scripts/verify.sh --quick    # same, but skips ASan/UBSan build and test
```

Each check prints `PASS` or `FAIL` as it completes. A failing check prints its captured log.
The script continues through all checks, prints a summary, and exits nonzero if any check
failed. A clean run ends with `VERIFICATION PASSED`.

## Checks

- **gcc/clang configure, build, ctest** — Debug builds with `g++` and `clang++`, then the
  registered `core` CTest target. The CXX compiler must be the C++ driver: passing `gcc` or
  `clang` as `CMAKE_CXX_COMPILER` fails at link time on `operator new` and libstdc++ symbols.
- **asan/ubsan configure, build, ctest** — full mode only. Adds
  `-fsanitize=address,undefined -fno-omit-frame-pointer`, matching link flags, and
  `UBSAN_OPTIONS=halt_on_error=1`. UBSan errors fail the check immediately rather than being
  logged and ignored.
- **rust fmt/clippy/test/release build** — formatting, lint with `-D warnings`, unit tests,
  and an optimized build in `rust/`.
- **c header compile** — compiles a small C11 translation unit including `include/ov/ov.h`
  with `-Wall -Wextra -Werror`.
- **unmangled exports** — requires every expected DirectDraw, Direct3D 7/8/9/10/11/12,
  Glide, and `ov_version` symbol to appear as an exact, unmangled dynamic export. It does not
  require zero mangled symbols; the shared library legitimately exports C++ symbols too.
- **ldd -r** — relocates the shared library and fails on any `undefined symbol` line.
- **git diff --check** — catches whitespace errors in the working tree.

## Regression tests

`tests/test_core.cpp` now also asserts:

- ABI sizes and offsets for `Caps`, `D3DPresentParameters`, `D3DViewport`, `D3DSurfaceDesc9`,
  DXGI/D3D10/D3D11 swap-chain descriptors, and D3D12 resource/viewport descriptors.
- Exact GUID dwords and bytes for Direct3D 7/8/9, `IDirect3DDevice9`, and `ID3D11Device`.
- Vtable fill counts for D3D 7/8/9 objects, devices, textures, surfaces, and vertex buffers;
  the first unset slot must be null, and representative untouched slots use the stub matching
  their argument count.
- State-block behavior: render states are captured and restored, while transforms, lights, and
  bound textures are not. D3D7 uses handle-based blocks; D3D8 uses handle-based blocks; D3D9
  uses state-block objects.
- Deterministic rasterizer pixels through the public C ABI for opaque, additive-blended, and
  textured triangles.

## Baseline evidence

Baseline at `771166d` before these checks were added:

- GCC Debug build and `ctest`: `100% tests passed, 0 tests failed out of 1`.
- Clang Debug build and `ctest`: `100% tests passed, 0 tests failed out of 1`.
- ASan/UBSan build and `ctest`: `100% tests passed, 0 tests failed out of 1` (20.49 s).
- Rust: `cargo fmt --check` clean, `cargo clippy -- -D warnings` clean, 4 unit tests passed,
  release build succeeded.
- `nm -D --defined-only` found every unmangled export listed in `scripts/verify.sh`;
  `ldd -r` reported no undefined symbols.

## Known discrepancy

`docs/COVERAGE.md` describes the DX5+ `DDCAPS` prefix as 140 bytes. The actual
`ov::abi::Caps` layout is 148 bytes. The regression test asserts the real 148-byte layout;
updating the coverage doc is outside this verification task and should be handled separately.
