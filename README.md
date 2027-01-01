<h1 align="center">OpenVoodoo</h1>

<p align="center">
  <img src="assets/brand/logo-horizontal.svg" alt="OpenVoodoo" width="440">
</p>

<p align="center">
  <strong>A source-available compatibility layer for legacy graphics APIs.</strong><br>
  <em>Legacy graphics. Source visible by design.</em>
</p>

<p align="center">
  <a href="https://github.com/2kfi/openvoodoo/releases/latest"><img src="https://img.shields.io/github/v/release/2kfi/openvoodoo?display_name=tag&color=59D6F5" alt="Latest release"></a>
  <a href="https://github.com/2kfi/openvoodoo/actions/workflows/msvc-x64.yml"><img src="https://github.com/2kfi/openvoodoo/actions/workflows/msvc-x64.yml/badge.svg" alt="Windows CI"></a>
  <img src="https://img.shields.io/badge/C%2B%2B-17-568CFA" alt="C++17">
  <img src="https://img.shields.io/badge/source-available-78CDAA" alt="Source-available">
</p>

---

## The past is still running.

Every generation of PC graphics leaves something behind.

New APIs arrive. Hardware changes. Drivers evolve. Operating systems move forward. But software built on yesterday's interfaces does not simply disappear. It remains in games, applications, tools, archives, and in the work of people who still care about making that software run.

The compatibility layer is where those generations meet.

**OpenVoodoo is an independent, clean-room project published as source-available software:** a shared C++ foundation for legacy Windows graphics interfaces, backed by explicit ABI work, a software reference renderer, developer libraries, and practical Windows deployment tools.

This is not a promise that every old application already works. It is a project to make the compatibility problem understandable, testable, and progressively more complete.

## One foundation. Multiple graphics generations.

OpenVoodoo brings several legacy graphics interfaces into one codebase instead of treating each API as an isolated project.

| Interface | What the codebase provides | Current boundary |
| --- | --- | --- |
| **DirectDraw 1–7** | Version-shaped COM interfaces, surfaces, palettes, clippers, display state, locks, blits, flips, and related operations | Partial implementation; several methods remain approximated or unsupported |
| **Direct3D 7** | Device and resource interfaces, vertex processing, transforms, render state, lighting, and draw paths | Partial implementation; some interfaces and methods remain unsupported |
| **Direct3D 8** | Device, texture and vertex-buffer interfaces, draw paths, and state-block handling | Partial implementation; exact ABI parity is **unverified** |
| **Direct3D 9** | Device and resource interfaces, state management, draw paths, and lightweight query handling | Partial implementation; many D3D9-specific methods and shader behaviour are not implemented |
| **Direct3D 10 and 11** | Device/resource interfaces, target-aware RTV binding, clear/draw/Present routing, swapchain resizing, and Windows GDI presentation for software-rendered frames | Partial shims; shaders are not executed, no GPU acceleration or DXGI/WSI presentation is implemented |
| **Direct3D 12** | Device and command interfaces, CPU-side resource representations, command recording, and synchronous CPU replay | Output shim only; no GPU execution, DXGI swapchain, or hardware presentation |
| **Glide 2.x-shaped API** | Classic entry points, vertex operations, state handling, and software-backed rendering | Not an exact Glide 3.x ABI; several texture, LFB, and context behaviours are incomplete |

The names describe the interfaces the project works with, not a claim of complete API coverage. OpenVoodoo keeps a per-method status inventory so implemented behaviour, approximations, unsupported calls, and hardware-dependent gaps remain visible.

See [Coverage](docs/COVERAGE.md) and the detailed [Feature Matrix](docs/FEATURE_MATRIX.md).

## A renderer you can develop and test.

At the centre of the current working rendering path is a CPU software reference backend.

It gives the project a deterministic place to develop resource handling, state translation, and drawing behaviour without requiring a particular GPU or driver.

The software surface and rasterizer layer includes:

- **Surface formats:** PAL8, L8, RGB555, RGB565, RGB888, and ARGB8888.
- **2D operations:** blitting, clipping, stretching, and source/destination colour keys.
- **Geometry:** points, lines, and triangles.
- **Rasterization state:** transforms, viewports, scissor regions, depth testing, and depth writes.
- **Texture handling:** nearest and bilinear sampling.
- **Effects and lighting:** fog, alpha/additive/multiply blending, materials, and directional or point lights.

The backend contract keeps API shims separate from rendering implementations. It defines shared resource and state operations, independently addressable render-target surfaces, capability reporting, optional window/presentation descriptors, resize, and readback. On Windows, the Software backend can copy its CPU-rendered output to an HWND client area through GDI; this is native window presentation, not hardware acceleration or a GPU/WSI path.

**Software is the only selectable, working renderer in this release.** It is a foundation for compatibility work, not a claim of hardware acceleration.

## Building toward native Vulkan.

Version 0.2.0 introduces an optional native Vulkan runtime.

It can load the system Vulkan loader dynamically, create an instance, enumerate physical devices, inspect device properties, queue families, extensions and selected features, and report deterministic discovery results with rejection diagnostics.

That is important infrastructure. It is not yet a Vulkan rendering backend.

The runtime does **not** create a logical device, window surface, swapchain, graphics pipeline, or presentable frame. `BackendKind::Vulkan` remains unavailable, and automatic backend selection continues to choose Software.

The default build has no Vulkan SDK or loader development dependency:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DOV_ENABLE_VULKAN=OFF
cmake --build build -j
ctest --test-dir build --output-on-failure
```

To build the optional discovery runtime, install the official Khronos Vulkan-Headers CMake package at exactly version `1.3.290`, then configure:

```sh
cmake -S . -B build-vulkan -DCMAKE_BUILD_TYPE=Release -DOV_ENABLE_VULKAN=ON
cmake --build build-vulkan -j
ctest --test-dir build-vulkan -R '^vulkan_runtime$' --output-on-failure
```

The runtime resolves the architecture-matched system loader at runtime. Discovery tests use an injected provider and do not prove physical-GPU, driver, WSI, rendering, or presentation support. See [Native Vulkan runtime](docs/VULKAN_RUNTIME.md).

## Translation tools and integration surfaces.

### OpenGL input translator

The project also includes an opt-in translator that maps supported legacy state and vertex inputs into OpenGL compatibility-profile commands.

It uses a dynamically resolved function table and does not require a link-time OpenGL dependency. The host must create and make a compatible GL context current and own window-system integration and buffer swapping. This translator is not automatically selected and is not wired into the backend factory or API shims.

See [OpenGL input translation](docs/OPENGL_INPUT.md).

### C ABI and Rust wrapper

The core exposes a C interface under the `ov_` prefix for surfaces, blitting, rasterizer operations, and configuration. A Rust 2021 wrapper provides safe-facing types over that C API and currently has no third-party crate dependencies.

The core is C++17 and uses CMake. The Rust wrapper lives in `rust/`.

### Windows Control Panel

The repository includes a native Win32 profile editor. It reads and writes the project's INI configuration through the public C ABI, provides profile and path fields, and presents a source/ABI status view.

The panel is a configuration editor. It does not load a game DLL, start a rendering backend, or control the GPU. Some stored display and renderer preferences are not active runtime features.

See [Control Panel documentation](panel/README.md).

### Game-local Windows DLLs

Windows builds stage the shared implementation under legacy API DLL names:

`ddraw.dll`, `d3d8.dll`, `d3d9.dll`, `d3d10.dll`, `d3d11.dll`, `d3d12.dll`, `glide2x.dll`, and `glide3x.dll`.

These are deployment aliases of the same module, not separate API-specific renderers. Put only the matching architecture beside the target game executable: a 32-bit game needs Win32 DLLs even on 64-bit Windows.

The v0.2.0 release workflow packages a Win32 archive without the `d3d12.dll` alias; the x64 archive includes it. The Win32 CI test run also excludes the D3D12 runtime test because that target is not supported in the current x86 validation path.

Back up any existing game-local DLL before replacing it. Never overwrite DLLs in Windows system directories. See [Windows installation](docs/WINDOWS_INSTALL.md).

### Optional DXVK installer

OpenVoodoo includes a PowerShell helper for managing external, game-local DXVK deployments. It downloads an official upstream release, detects the target game's x86/x64 architecture, installs the selected DLL set beside the executable, backs up conflicting files, and supports rollback.

DXVK remains a separate upstream Direct3D-to-Vulkan project. OpenVoodoo does not bundle DXVK, load it as a renderer, or route its own backend calls through it. DXVK supports Direct3D 8, 9, 10, and 11; it does not implement Direct3D 12.

```powershell
# Install DXVK for a D3D9 game (architecture is detected from the game executable).
.\scripts\install_dxvk.ps1 -GameExe "C:\Games\Legacy\game.exe" -Api D3D9 -Hud

# Pin a specific DXVK release.
.\scripts\install_dxvk.ps1 -GameExe "C:\Games\Legacy\game.exe" -Api D3D11 -Version "3.2"

# Roll back the managed installation.
.\scripts\install_dxvk.ps1 -GameExe "C:\Games\Legacy\game.exe" -Uninstall
```

See [DXVK setup and limitations](docs/DXVK.md).

## Build from source.

### Requirements

- C++17 compiler: GCC, Clang, or MSVC.
- CMake 3.16 or newer.
- Rust 2021 toolchain for the Rust wrapper and Rust tests.
- Vulkan-Headers 1.3.290 only when `OV_ENABLE_VULKAN=ON`.

### Linux and other CMake platforms

```sh
git clone https://github.com/2kfi/openvoodoo.git
cd openvoodoo

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure

cd rust
cargo test
```

### Windows with MSVC

Build the architecture that matches the game executable.

```powershell
# 64-bit game
cmake -S . -B build-msvc-x64 -G "Visual Studio 17 2022" -A x64
cmake --build build-msvc-x64 --config Release
ctest --test-dir build-msvc-x64 -C Release --output-on-failure

# 32-bit game
cmake -S . -B build-msvc-x86 -G "Visual Studio 17 2022" -A Win32
cmake --build build-msvc-x86 --config Release
ctest --test-dir build-msvc-x86 -C Release --exclude-regex "^d3d12$" --output-on-failure
```

For installation prefixes, DLL selection, and safe game-local deployment, follow [Windows installation](docs/WINDOWS_INSTALL.md).

## Engineering, verification, and boundaries.

OpenVoodoo is developed as a clean-room project. Public specifications and reference headers are used for interface and ABI work; proprietary compatibility-layer source code and assets are not included.

The project has automated tests for core surfaces and rasterizer behaviour, API shims, the backend contract, Vulkan discovery logic, OpenGL input translation, the C ABI, Rust wrapper, and Control Panel core. CI also covers compiler builds, Windows x64 and Win32, cross-compiled exports, and sanitizer checks.

These are source, ABI, build, and test checks. They are not a guarantee that a particular game works. No universal compatibility, hardware acceleration, GPU/driver/WSI validation, or dgVoodoo2 equivalence is claimed.

Status labels mean:

| Label | Meaning |
| --- | --- |
| **Implemented** | The source performs the described shim operation |
| **Approximated** | The operation is simplified, software-only, fixed-value, or otherwise incomplete |
| **Unsupported** | The call is stubbed or explicitly returns an unsupported result |
| **Hardware-only** | Correct behaviour requires GPU, driver, or window-system support that is not implemented |

For implementation details, start with:

- [Coverage](docs/COVERAGE.md)
- [Feature Matrix](docs/FEATURE_MATRIX.md)
- [Backend contract](docs/BACKEND_CONTRACT.md)
- [Verification guide](docs/VERIFICATION.md)
- [Native Vulkan runtime](docs/VULKAN_RUNTIME.md)

## Project identity.

OpenVoodoo is independent. It is not dgVoodoo2, does not claim to be an equivalent replacement, and is not affiliated with or endorsed by dgVoodoo2 or any graphics API or hardware vendor.

**Legacy graphics. Source visible by design.**

Distributed under the custom source-available terms in [LICENSE](LICENSE). This is not the standard MIT License or an OSI-approved open-source license. See [Source availability and repository visibility](docs/SOURCE_AVAILABILITY_AND_TRACKING.md). Maintained by **2kfi**.
