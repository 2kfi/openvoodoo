# Verification

`scripts/verify.sh` is the repeatable check for the clean-room C++/Rust compatibility layer.
Run it from anywhere; it resolves the repository root from the script location. Set
`OV_VERIFY_TMP` to isolate a run, for example
`OV_VERIFY_TMP=/tmp/opencode/ov-verify-final scripts/verify.sh`. All CMake build trees,
logs and generated check inputs go under that directory (default
`/tmp/opencode/ov-verify`), never into the source tree. Cargo still writes `rust/target`
unless `CARGO_TARGET_DIR` is also pointed inside `OV_VERIFY_TMP`.

## Prerequisites

- CMake, Ninja, `g++`, `clang++`, `cc`, `nm`, `ldd`
- Rust toolchain with `cargo` (fmt, clippy, test, release build)
- Git (for `git diff --check`)

## Commands

```sh
scripts/verify.sh            # full: GCC, Clang, ASan/UBSan, Rust, ABI/export checks
scripts/verify.sh --quick    # same, but skips ASan/UBSan build and test
```

`scripts/check_windows_exports.sh` is a separate Windows evidence gate: it
cross-compiles `libopenvoodoo.dll` with MinGW and inspects the PE export table
against `scripts/expected_exports.txt`. This is cross-compilation and export
inspection only; it does not run the DLL on Windows or exercise a runtime/GPU
path. Real MSVC x64 is gated separately by `.github/workflows/msvc-x64.yml` on
`windows-latest`: `cl.exe`/`link.exe`, CMake/Ninja configure and build, all 13
CTest targets, Rust MSVC release build, and DLL/EXE artifact upload.
MSVC x86/Win32 is unsupported: CMake rejects it at configure time.

Each check prints `PASS` or `FAIL` as it completes. A failing check prints its captured log.
The script continues through all checks, prints a summary, and exits nonzero if any check
failed. A clean run ends with `VERIFICATION PASSED`.

## Optional SwiftShader mode

The default, no-ICD configuration is the required green configuration: the Vulkan backend
is unavailable and the Vulkan-specific paths in the `backend` target skip or check the
no-device behavior. To exercise real Vulkan API and offscreen rendering tests with the
host-provided SwiftShader software ICD (not repo-bundled):

```sh
VK_ICD_FILENAMES=/opt/vscodium-bin/vk_swiftshader_icd.json \
  OV_VERIFY_TMP=/tmp/opencode/ov-verify-swiftshader scripts/verify.sh
```

SwiftShader is a software ICD, not a hardware GPU ICD. Hardware/driver-specific behavior
and performance remain unverified, and Vulkan Present is offscreen with explicit readback,
not WSI/window presentation.

## Checks

- **gcc/clang configure, build, ctest** — Debug builds with `g++` and `clang++`, then all 13
  registered CTest targets: `core`, `backend`, `input`, `d3d12`, `d3d10`, `d3d11`, `d3d7`,
  `d3d8`, `d3d9`, `ddraw`, `glide`, `app_corpus`, `panel`. The CXX compiler must be the C++
  driver: passing `gcc` or `clang` as `CMAKE_CXX_COMPILER` fails at link time on `operator new`
  and libstdc++ symbols.
- **asan/ubsan configure, build, ctest** — full mode only. Adds
  `-fsanitize=address,undefined -fno-omit-frame-pointer`, matching link flags, and
  `UBSAN_OPTIONS=halt_on_error=1`, then runs the same 13 CTest targets. UBSan errors fail the
  check immediately rather than being logged and ignored.
- **rust fmt/clippy/test/release build** — formatting, lint with `-D warnings`, unit tests,
  and an optimized build in `rust/`.
- **c header compile** — compiles a small C11 translation unit including `include/ov/ov.h`
  with `-Wall -Wextra -Werror`.
- **unmangled exports** — requires every expected DirectDraw, Direct3D 7/8/9/10/11/12,
  Glide, and `ov_version` symbol to appear as an exact, unmangled dynamic export. It does not
  require zero mangled symbols; the shared library legitimately exports C++ symbols too.
- **windows cross-compile exports** — `scripts/check_windows_exports.sh` builds
  `libopenvoodoo.dll` with the MinGW toolchain and checks its PE export table against
  `scripts/expected_exports.txt`. This is export inspection only, not Windows runtime execution.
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

## Baseline evidence (historical)

Baseline at `771166d`, before the 12 CTest targets were registered. These results are
historical evidence only, not a report of the final gate. The baseline ran one CTest target:

- GCC Debug build and `ctest`: `100% tests passed, 0 tests failed out of 1`.
- Clang Debug build and `ctest`: `100% tests passed, 0 tests failed out of 1`.
- ASan/UBSan build and `ctest`: `100% tests passed, 0 tests failed out of 1` (20.49 s).
- Rust: `cargo fmt --check` clean, `cargo clippy -- -D warnings` clean, 4 unit tests passed,
  release build succeeded.
- `nm -D --defined-only` found every unmangled export listed in `scripts/expected_exports.txt`;
  `ldd -r` reported no undefined symbols.

## Caps layout (corrected)

`docs/COVERAGE.md` and the regression tests agree: the DX5+ `ov::abi::Caps` prefix used by
DirectDraw 7 is 148 bytes, and `DDCAPS_DX3` (`ov::abi::Caps3`) is 332 bytes. Earlier notes
claiming a 140-byte DX5+ prefix were stale.
