# OpenVoodoo

<p align="center">
  <img src="assets/brand/logo-horizontal.svg" alt="OpenVoodoo" width="450">
</p>

<p align="center">
  <strong>An open, clean-room compatibility layer for legacy Windows graphics APIs.</strong><br>
  <em>Legacy graphics. Open by design.</em>
</p>

<p align="center">
  <a href="https://github.com/2kfi/openvoodoo/actions/workflows/msvc-x64.yml"><img src="https://github.com/2kfi/openvoodoo/actions/workflows/msvc-x64.yml/badge.svg" alt="MSVC CI"></a>
  <img src="https://img.shields.io/badge/license-MIT-blue.svg" alt="License: MIT">
  <img src="https://img.shields.io/badge/C%2B%2B-17-orange.svg" alt="C++17">
  <img src="https://img.shields.io/badge/Rust-2021-red.svg" alt="Rust 2021">
</p>

---

## Overview

**OpenVoodoo** is an independent, clean-room FOSS compatibility layer providing the public ABI surface of legacy graphics APIs: **DirectDraw (1-7)**, **Direct3D (7/8/9)**, **D3D10/11/12 output shims**, **Glide (2.x/3.x)**, **INI configuration**, a **stable C ABI**, a **Rust wrapper**, and a **Windows configuration panel**. 

> **Important Disclaimer**: OpenVoodoo is **not** dgVoodoo2, makes no equivalence or affiliation claims, and offers no universal compatibility guarantee. Wine headers and public API specifications served purely as signature references. No proprietary source code or assets are included.

---

## 🚀 Key Features

- **Multi-API Shim Layer**: Full COM vtable parity and arity-correct routing for DirectDraw 1 through 7, D3D7, D3D8, D3D9, D3D10, D3D11, D3D12, and Glide 2/3.
- **Robust Software Reference Backend**: High-fidelity software rasterizer supporting PAL8, L8, RGB555, RGB565, RGB888, and ARGB8888 surfaces with texture mapping, depth testing, fog, blending, and lighting.
- **External DXVK Integration**: Zero in-tree Vulkan dependencies. DXVK DLLs are user-supplied and dynamically checked via `OV_DXVK_DIR` or INI settings without bundling or direct redistribution.
- **Safe C ABI & Idiomatic Rust Wrapper**: Clean C interface (`include/ov/ov.h`) and fully tested Rust crate (`rust/`) wrapping core functionality.
- **Windows Game-Local Proxy Bundle**: Windows builds stage API-named copies (`ddraw.dll`, `d3d8.dll`, `d3d9.dll`, `d3d10.dll`, `d3d11.dll`, `d3d12.dll`, `glide2x.dll`, and `glide3x.dll`) beside the main module. These aliases make side-by-side deployment possible; they do not imply complete API or game compatibility. See [Windows installation](docs/WINDOWS_INSTALL.md).
- **Windows Profile Editor Panel**: Native Win32 configuration panel (`panel/`) with atomic file writes and safe persistent state management.

---

## Build & Test

Requirements: A C++17 compiler (GCC, Clang, or MSVC x64), CMake 3.16+, and Rust (2021 edition).

```sh
# Clone & build (Release)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure

# Run Rust tests
cd rust && cargo test
```

### MSVC (Windows x64-only)
```sh
cmake -S . -B build-msvc -G "Visual Studio 17 2022" -A x64
cmake --build build-msvc --config Release
ctest --test-dir build-msvc -C Release --output-on-failure
cmake --install build-msvc --config Release --prefix C:/OpenVoodoo
```

The build directory contains the game-local proxy DLL names. The install command places those aliases, `openvoodoo.dll`, and the control panel together under the chosen prefix. See [docs/WINDOWS_INSTALL.md](docs/WINDOWS_INSTALL.md) before copying a proxy into a game directory.

---

## Scope & Verification

- **Coverage & Status**: See `docs/COVERAGE.md` and `docs/FEATURE_MATRIX.md` for explicit implementation status (`Implemented`, `Approximated`, `Unsupported`, `Hardware-only`).
- **Verification Gates**: Rigorously tested via unit test suites, address/undefined sanitizers (ASan/UBSan), symbol export checks, and CI cross-compilation.

## License

Distributed under the **MIT License**. See `LICENSE` for details.
