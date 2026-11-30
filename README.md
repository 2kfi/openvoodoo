# OpenVoodoo

<p align="center">
  <img src="assets/brand/logo-horizontal.svg" alt="OpenVoodoo" width="420">
</p>

<p align="center"><strong>An open compatibility layer for legacy graphics APIs.</strong><br>Legacy graphics. Open by design.</p>

OpenVoodoo is an open compatibility layer for legacy graphics APIs. This tree is a small clean-room implementation with an API surface that includes DirectDraw, Direct3D 7/8/9, D3D10/11/12 output shims, Glide 2.x/3.x, configuration, a stable C ABI, and a Rust wrapper. It builds as a C++17 static library and shared library. It is not dgVoodoo2 and makes no equivalence claim.

Wine headers and upstream dgVoodoo2 were used as ABI and signature references only. No upstream source code is included. No third-party binaries are bundled; DXVK prebuilt DLLs are user-supplied and only inspected for presence and PE headers. See `docs/DXVK.md`.

## Build and test

Requirements: a C++17 compiler, CMake 3.16 or newer, and Rust with 2021 edition support.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
cd rust && cargo test
```

The CMake build produces `build/libov_core.a` and `build/libopenvoodoo.so`. On Windows, MSVC produces `openvoodoo.dll` while MinGW-w64 cross builds produce `libopenvoodoo.dll`. The shared library exports `DirectDrawCreate`, `DirectDrawCreateEx`, `DirectDrawCreateClipper`, `Direct3DCreate7`, `Direct3DCreate8`, `Direct3DCreate9`, the D3D10/11/12 creation entry points, the Glide 2.x/3.x entry points, and the `ov_*` C ABI.

MSVC support is x64-only. Win32/x86 is unsupported: CMake rejects it at configure time because the 32-bit ABI layout assertions and undecorated stdcall export aliases are not implemented. Always pass `-A x64` with a Visual Studio generator.

For MSVC/Visual Studio on Windows, use a Developer Command Prompt (or a Visual Studio generator):

```sh
cmake -S . -B build-msvc -G "Visual Studio 17 2022" -A x64
cmake --build build-msvc --config Release
ctest --test-dir build-msvc -C Release --output-on-failure
```

MSVC x64 compile, link, all discovered CTest tests, and `cargo build --release` are configured in `.github/workflows/msvc-x64.yml` on `windows-latest` with Ninja and `cl.exe`; the Visual Studio generator above is for local VS 2022 installations. Record a specific workflow run URL/ID and its logs/artifacts before claiming that verification completed. No Windows runtime or GPU validation is claimed.

## Usage

Link against `libopenvoodoo.so` for the compatibility entry points, or against `libov_core.a` for direct C++ use. Rust users can add this repository as a path dependency:

```toml
[dependencies]
ov = { path = "../rust" }
```

The C ABI is declared in `include/ov/ov.h`. It covers surface creation, blitting, software rasterization, and INI-style configuration. The Rust crate wraps the same ABI.

## Scope

The rasterizer uses a software reference backend. There is no in-tree Vulkan backend; `createBestBackend` always selects Software. DXVK prebuilt DLLs can be configured with `OV_DXVK_DIR` or `[dxvk] directory` and are launched explicitly by the user; this tree never loads, bundles or downloads them.

The software rasterizer supports PAL8, L8, RGB555, RGB565, RGB888, and ARGB8888 surfaces, clipping, depth testing, textures, fog, blending, and lighting. COM vtables have the correct sizes and argument counts for the supported interfaces; methods outside the supported subset return `E_NOTIMPL`.

No hardware, GPU or WSI validation is claimed. A user-supplied DXVK setup is not validated here; see `docs/DXVK.md` for configuration and explicit launch steps.

See `docs/COVERAGE.md` for implemented areas and limits and `docs/FEATURE_MATRIX.md` for the per-slot/per-export status inventory. Neither claims dgVoodoo2 equivalence. A Windows-first profile editor is in `panel/`; see `panel/README.md` for its build, config format, provenance, and Win32 rationale.

## License

MIT. See `LICENSE`.
