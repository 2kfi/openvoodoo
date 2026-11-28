# Coverage

This file records what the current source implements. COM vtables keep the upstream method order and argument count. Unimplemented methods return `E_NOTIMPL` through a shared stub table.

| Area | Entry points | What works | What is not covered |
| --- | --- | --- | --- |
| Core rasterizer | `ov::Rasterizer`, `ov::Surface` | PAL8, L8, RGB555, RGB565, RGB888, ARGB8888 surfaces; blits with color keys and stretching; clipping; depth testing and writes; nearest/bilinear textures; fog; alpha, additive, and multiply blending; directional and point lights; points, lines, and triangles | Hardware acceleration, shaders, mipmap chains, multisampling |
| DirectDraw | `DirectDrawCreate`, `DirectDrawCreateEx`, `DirectDrawCreateClipper` | DirectDraw7 object, primary and back surfaces, palettes, clippers, display modes, locks, blits, flips, private data, DDCAPS driver/HEL enumeration, overlay color keys, position and show/hide state | Full DDraw1/2/3/4/5 semantics, overlay compositing and z-order, hardware caps beyond the shared DDCAPS prefix |
| Direct3D 7 | `Direct3DCreate7` | D3D7 object, device creation, 49-slot device vtable, FVF vertex decoding, draw primitives, vertex-buffer and indexed vertex-buffer draws, transforms, render states, textures, render-state state blocks | Mesh interfaces; state blocks do not capture transforms, viewport, lights or textures |
| Direct3D 8 | `Direct3DCreate8` | D3D8 object, 97-slot device vtable, 19-slot texture vtable, 14-slot vertex buffer vtable, device creation, display mode and caps, textures, vertex buffers, stream sources, draw primitives | Effects, state blocks, swap chains, volume and cube textures |
| Direct3D 9 | `Direct3DCreate9` | D3D9 object, 119-slot device vtable, 22-slot texture vtable, the same resource and draw path as D3D8, five-argument `SetStreamSource` | Most D3D9-only device methods, pixel shaders, queries, occlusion state |
| Glide | `grGlideInit`, `grSstWinOpen`, `grColorPackRGBA`, `grVertexLayout`, `grDrawPoint`, `grDrawLine`, `grDrawTriangle`, `grDrawVertexArray`, `grDrawVertexArrayLinear`, `guDrawTriangleWithClip`, plus state/query/utility entry points listed below | Classic `GrVertex` layout with two TMU entries, mapped resolution enums, packed width/height values, point/line/triangle/polygon vertex arrays, mutex-guarded singleton state, buffer clear, clip window and viewport, color/depth writes, alpha test, blend, cull, fog and TMU0 filter/clamp state, LFB read-back, Glide3 `grGet`/`grGetString`, screen/status queries, endian helpers | No `E_NOTIMPL` stubs existed in `src/glide.cpp`; the added entries are new lightweight coverage. Alpha writes cannot be isolated, depth functions other than less/always fall back to less, alpha blend factors share one RGB blend mode, W-buffer, textures, LFB locking, buffer swaps and non-classic vertex layouts are not covered |
| C ABI | `ov_*` from `include/ov/ov.h` | Surfaces, blits, rasterizer state and draws, INI-style config load/save | Stable ABI versioning beyond 0.1.0 |
| Rust | `rust/` crate | Safe wrappers around the C ABI, 2021 edition, no third-party dependencies | Lifetime pinning for textures passed to `set_texture` |

## Glide state and utility entry points

Added in `src/glide.cpp`: `grBufferClear`, `grBufferNumPending`, `grBufferSwap`, `grFinish`, `grSstIdle`, `grSstIsBusy`, `grSstVideoLine`, `grSstVRetraceOn`, `grSstScreenHeight`, `grSstScreenWidth`, `grSstStatus`, `grAlphaBlendFunction`, `grAlphaTestFunction`, `grAlphaTestReferenceValue`, `grClipWindow`, `grColorMask`, `grCullMode`, `grDepthBufferFunction`, `grDepthBufferMode`, `grDepthMask`, `grDisableAllEffects`, `grFogColorValue`, `grFogMode`, `grTexClampMode`, `grTexFilterMode`, `grGet`, `grGetString`, `grViewport`, `grLfbReadRegion`, `guEndianSwapBytes`, `guEndianSwapWords`.

These use the software rasterizer directly for clear, clipping, viewport, depth, alpha test, blend, cull and fog. `grGet` reports 16-bit depth and 32-bit RGBA for the ARGB8888 software target, plus fixed fog-table, texture-size and two-TMU capability values; other `pname` values return `FXFALSE`. `grBufferSwap`, `grFinish`, `grSstIdle`, `grSstVideoLine`, `grSstVRetraceOn` and `grSstStatus` report the synchronous backend (no pending buffers and never busy); they do not simulate retrace timing. `grVertexLayout` validates and records layout requests but still uses the fixed classic `GrVertex` layout. TMU1 filter/clamp settings are stored but cannot be applied without a second texture unit.

## Vtable sizes

`IDirect3D7` has 8 methods, `IDirect3D8` has 16, and `IDirect3D9` has 17. Device vtables have 49, 97, and 119 slots respectively. Texture vtables have 19 slots for D3D8 and 22 for D3D9. Vertex buffer vtables have 9 slots for D3D7 and 14 for D3D8/9.

## ABI notes

`D3DPRESENT_PARAMETERS`, `D3DVERTEXBUFFERDESC`, and `D3DVIEWPORT9` use the field order from the Wine reference headers. On 64-bit targets the COM methods use the platform calling convention. The Windows 32-bit build uses `__stdcall`.

New Glide entry points use the signatures and constant values from the Glide 2.x reference header. The pre-existing local `grVertexLayout` declaration keeps its `FxBool` return and `FxI32` mode instead of the reference header's `void` return and `FxU32` mode so the shipped ABI does not change.

The C rasterizer draw functions take ten floats per vertex: `x, y, z, w, nx, ny, nz, color bits, u, v`. The color bits are a little-endian `uint32_t` copied into the float slot.
