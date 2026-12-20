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
against `scripts/expected_exports.txt` (x64) or `scripts/expected_exports-x86.txt`
(Win32). Pass `x64` or `x86` to select the matching MinGW toolchain; both manifests
include the D3D12 exports. This is cross-compilation and export inspection only;
it does not run the DLL on Windows or exercise a runtime/GPU path. MSVC x64 and Win32 are gated as separate jobs in `.github/workflows/msvc-x64.yml` on
`windows-latest`: compiler/linker configure and build, all 15 CTest targets on x64, and 14
on Win32 (the `d3d12` test is explicitly excluded), proxy-alias verification in both build
and install prefixes, and artifact upload. Rust MSVC is currently built in the x64 job. MinGW PE export checks run separately for x64 and x86. These are
compile/link/test/export and packaging checks, not runtime game compatibility tests.

Each check prints `PASS` or `FAIL` as it completes. A failing check prints its captured log.
The script continues through all checks, prints a summary, and exits nonzero if any check
failed. A clean run ends with `VERIFICATION PASSED`.

## DXVK configuration mode

There is no selectable in-tree Vulkan rendering backend and no optional SwiftShader
test mode. The optional Vulkan runtime performs device discovery only. The required
green configuration keeps `createBestBackend` on the Software reference backend and
reports that Vulkan rendering is unavailable. No environment variable can select
Vulkan as a rendering backend. Mocked discovery tests do not validate a physical
GPU, Vulkan ICD, window-system integration, rendering or presentation.

`OV_DXVK_DIR` and `[dxvk] directory` are only inputs to file/PE-header
inspection; see [DXVK.md](DXVK.md). The `backend` target covers valid, missing,
incomplete and non-PE directories, INI resolution and no implicit launch using
synthetic files. No real DXVK DLL, GPU, driver, WSI or Windows runtime is used
or required by the gate. Setting `OV_DXVK_DIR` does not change backend selection
and does not need a different verification command.

## Checks

- **gcc/clang configure, build, ctest** — Debug builds with `g++` and `clang++`, then all 15
  registered CTest targets: `core`, `backend`, `vulkan_runtime`, `input`, `opengl_input`, `d3d12`, `d3d10`,
  `d3d11`, `d3d7`, `d3d8`, `d3d9`, `ddraw`, `glide`, `app_corpus`, `panel`. The CXX compiler must be the C++
  driver: passing `gcc` or `clang` as `CMAKE_CXX_COMPILER` fails at link time on `operator new`
  and libstdc++ symbols.
- **dxvk validation** — part of the `backend` target: synthetic PE-header files verify an
  accepted directory, a missing directory, missing required DLLs, a non-PE DLL, optional
  `d3d9.dll`, INI resolution and no implicit launch. No real third-party DLL is involved.
- **opengl input** — the `opengl_input` target exercises the dependency-free OpenGL input
  translation backend; see [OPENGL_INPUT.md](OPENGL_INPUT.md).
- **asan/ubsan configure, build, ctest** — full mode only. Adds
  `-fsanitize=address,undefined -fno-omit-frame-pointer`, matching link flags, and
  `UBSAN_OPTIONS=halt_on_error=1`, then runs the same 15 CTest targets. UBSan errors fail the
  check immediately rather than being logged and ignored.
- **rust fmt/clippy/test/release build** — formatting, lint with `-D warnings`, unit tests,
  and an optimized build in `rust/`.
- **c header compile** — compiles a small C11 translation unit including `include/ov/ov.h`
  with `-Wall -Wextra -Werror`.
- **unmangled exports** — requires every architecture's expected DirectDraw, Direct3D,
  Glide, and C ABI symbols to appear as exact, unmangled dynamic exports. D3D12
  exports are expected on both architectures. It does not require zero mangled
  symbols; the shared library legitimately exports C++ symbols too.
- **windows cross-compile exports** — `scripts/check_windows_exports.sh` builds
  `libopenvoodoo.dll` with the MinGW toolchain and checks its PE export table against
  `scripts/expected_exports.txt`. This is export inspection only, not Windows runtime execution.
- **ldd -r** — relocates the shared library and fails on any `undefined symbol` line.
- **git diff --check** — catches whitespace errors in the working tree.

## Regression tests

- **Software render targets** — `tests/test_backend.cpp` exercises independent explicit target
  handles, target-specific clear/draw/surface access, Present exchange, resize and invalidation.
  On Windows it also creates an HWND and checks the CPU GDI presentation path; this is not a
  GPU or Vulkan WSI test.
- **D3D10/D3D11 target routing** — `tests/test_d3d10.cpp` and `tests/test_d3d11.cpp`
  cover offscreen RTV selection, swapchain Present, resize validation, mapped-buffer rejection
  and resource lifetime. D3D11 also checks render-target binding and the unsupported multi-RTV
  shader-output case.
- **Core ABI/regressions** — `tests/test_core.cpp` exercises D3D10/D3D11 swapchain and
  resource behavior alongside the shared ABI and renderer checks.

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
