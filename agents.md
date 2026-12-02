# OpenVoodoo — agent context

This file is a concise orientation for coding agents. It is not a substitute for the
current source, feature matrix, or verification guide. If this summary conflicts
with implementation or current documentation, the implementation and the linked
source-of-truth documents win.

## Project shape

OpenVoodoo is an independent, clean-room compatibility layer for legacy Windows
graphics interfaces. It brings DirectDraw 1–7, Direct3D 7/8/9/10/11/12 shims, and a
Glide 2.x-shaped interface into one C++17 codebase. The project also provides a C
API, a Rust 2021 wrapper, configuration support, and a native Win32 Control Panel.

This is not a claim of complete API compatibility or parity with dgVoodoo2.
OpenVoodoo is not affiliated with dgVoodoo2, Microsoft, 3dfx, or graphics hardware
vendors. Public specifications and headers may be used as ABI references; do not
copy proprietary implementation code or assets.

## Current rendering and integration status

- **Software renderer:** the only working, selectable production backend. It is
  the reference path for current surface, rasterizer, and shim development.
- **Vulkan runtime:** optional native device discovery. It loads the system
  loader, creates an instance, enumerates physical devices, and inspects
  properties, queue families, extensions, and selected features. It does not
  create a logical device, surface, swapchain, graphics pipeline, renderer, or
  presentable frame. `BackendKind::Vulkan` is unavailable; automatic selection
  remains Software.
- **OpenGL input translator:** opt-in translation of supported legacy state and
  vertex inputs into compatibility-profile calls. It is not a renderer backend
  and is not connected to the backend factory or API shims.
- **DXVK:** a separate upstream Direct3D-to-Vulkan project. The PowerShell helper
  can download and stage upstream DXVK DLLs game-locally; the C++ validator and
  Control Panel only inspect configured files. DXVK is not an OpenVoodoo backend.
- **Control Panel:** native Win32 profile/configuration editor and status
  inventory. It does not start rendering or control a GPU.

## Coverage snapshot

The feature matrix currently contains 1,437 rows:

| Status | Count | Meaning |
| --- | ---: | --- |
| Implemented | 705 | Source performs the described shim operation |
| Approximated | 283 | Simplified, software-only, fixed-value, or otherwise incomplete |
| Unsupported | 420 | Stubbed or explicitly unsupported |
| Hardware-only | 29 | Correct semantics require GPU, driver, or WSI support not implemented here |

These counts are a source/ABI inventory, not a compatibility score or evidence
that a particular game works. Consult `docs/FEATURE_MATRIX.md` and the
API-specific matrices for the actual per-method status.

## Known boundaries

- DirectDraw 5 shares the DirectDraw 4 vtable; DirectDraw 1–4 surface/palette
  interfaces are not all represented as separate version-specific surfaces.
- Direct3D 8 exact ABI parity remains unverified.
- Direct3D 10 and 11 are partial shims; shader execution and real window-system
  presentation are not implemented.
- Direct3D 12 is a CPU-side output shim. It does not execute GPU command lists,
  compile shaders, create a DXGI swapchain, or provide a GPU timeline.
- Glide is shaped around the 2.x ABI and is not an exact Glide 3.x implementation.
- No physical-GPU, driver, WSI, or game-compatibility validation is implied by
  CI success. Fake backends prove routing/state translation only; SwiftShader is
  a software ICD, not a physical GPU.

## Verification facts

The CMake project registers 15 CTest targets. The portable verification script
runs the full suite alongside GCC/Clang, ASan/UBSan, Rust, C-header, export, and
link checks. MSVC x64 CI runs all 15 CTest targets. MSVC Win32 CI runs 14 and
explicitly excludes the `d3d12` runtime test. Vulkan-enabled x86/x64 CI builds
the optional runtime and runs its GPU-independent mocked discovery tests.

These checks establish build, test, ABI/export, and mocked discovery behaviour.
They do not establish that a game launches or renders correctly on Windows.

## Claims the project does not make

- dgVoodoo2 equivalence, affiliation, or endorsement.
- Universal compatibility, complete API coverage, or guaranteed game support.
- Perfect emulation or guaranteed performance.
- Hardware acceleration, physical-GPU rendering, driver compatibility, or WSI
  presentation validation.
- Real Vulkan rendering or presentation in the current discovery-only runtime.

## Agent workflow

1. Read `AGENTS.md` before making changes.
2. Read `README.md`, `docs/COVERAGE.md`, `docs/FEATURE_MATRIX.md`, and
   `docs/VERIFICATION.md` before making product or capability claims.
3. Inspect the relevant source and tests. Documentation can lag implementation.
4. Keep feature labels aligned with the four statuses in the feature matrix.
5. Fake-backend tests prove only the paths they explicitly exercise; never
   describe them as GPU or window-system validation.
6. Check `AGENTS-BRANDING.md` before changing visual identity or promotional
   copy.
7. Report exactly which checks ran and which did not. Do not claim unrun checks
   passed.
