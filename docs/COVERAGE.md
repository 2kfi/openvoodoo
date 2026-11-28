# Coverage

This file records what the current source implements. COM vtables keep the upstream method order and argument count. Unimplemented methods return `E_NOTIMPL` through a shared stub table.

| Area | Entry points | What works | What is not covered |
| --- | --- | --- | --- |
| Core rasterizer | `ov::Rasterizer`, `ov::Surface` | PAL8, L8, RGB555, RGB565, RGB888, ARGB8888 surfaces; blits with color keys and stretching; clipping; depth testing and writes; nearest/bilinear textures; fog; alpha, additive, and multiply blending; directional and point lights; points, lines, and triangles | Hardware acceleration, shaders, mipmap chains, multisampling |
| DirectDraw | `DirectDrawCreate`, `DirectDrawCreateEx`, `DirectDrawCreateClipper` | DirectDraw7 object, primary and back surfaces, palettes, clippers, display modes, locks, blits, flips, private data, DDCAPS driver/HEL enumeration, overlay color keys, position and show/hide state | Full DDraw1/2/3/4/5 semantics, overlay compositing and z-order, hardware caps beyond the shared DDCAPS prefix |
| Direct3D 7 | `Direct3DCreate7` | D3D7 object, device creation, 49-slot device vtable, FVF vertex decoding, draw primitives, vertex-buffer and indexed vertex-buffer draws, transforms, render states, textures, render-state state blocks | Mesh interfaces; state blocks do not capture transforms, viewport, lights or textures |
| Direct3D 8 | `Direct3DCreate8` | D3D8 object, 97-slot device vtable, 19-slot texture vtable, 14-slot vertex buffer vtable, device creation, display mode and caps, textures, vertex buffers, stream sources, draw primitives | Effects, state blocks, swap chains, volume and cube textures |
| Direct3D 9 | `Direct3DCreate9` | D3D9 object, 119-slot device vtable, 22-slot texture vtable, the same resource and draw path as D3D8, five-argument `SetStreamSource` | Most D3D9-only device methods, pixel shaders, queries, occlusion state |
| Direct3D 11 | `D3D11CreateDevice`, `D3D11CreateDeviceAndSwapChain` | 43-slot device, 115-slot immediate context and 18-slot swapchain vtables; COM identity and reference counting; buffer and 2D texture resources; render-target and shader-resource views; blend, depth-stencil, rasterizer and sampler state objects; `Map`/`Unmap`, `UpdateSubresource`, vertex-buffer binding, primitive topology, render targets, viewports, `ClearRenderTargetView`, `Draw` (points, lines, triangles), `Flush`, `Present`, `GetBuffer` and desc getters. Software output uses `ov::Surface` and `ov::Rasterizer`; `Present` swaps the front and back surfaces | Depth/stencil buffers and clears, index buffers, shaders, input layouts, UAVs, queries, deferred and compute contexts, multisampling, GPU acceleration and effects; all remaining methods return `E_NOTIMPL` |
| Glide | `grGlideInit`, `grSstWinOpen`, `grColorPackRGBA`, `grVertexLayout`, `grDrawPoint`, `grDrawLine`, `grDrawTriangle`, `grDrawVertexArray`, `grDrawVertexArrayLinear`, `guDrawTriangleWithClip` | Classic `GrVertex` layout with two TMU entries, mapped resolution enums, packed width/height values, point/line/triangle/polygon vertex arrays, mutex-guarded singleton state | Non-classic vertex layouts, Glide3 extensions |
| C ABI | `ov_*` from `include/ov/ov.h` | Surfaces, blits, rasterizer state and draws, INI-style config load/save | Stable ABI versioning beyond 0.1.0 |
| Rust | `rust/` crate | Safe wrappers around the C ABI, 2021 edition, no third-party dependencies | Lifetime pinning for textures passed to `set_texture` |

## Vtable sizes

`IDirect3D7` has 8 methods, `IDirect3D8` has 16, and `IDirect3D9` has 17. Device vtables have 49, 97, and 119 slots respectively. Texture vtables have 19 slots for D3D8 and 22 for D3D9. Vertex buffer vtables have 9 slots for D3D7 and 14 for D3D8/9. The D3D11 device vtable has 43 slots, the immediate context 115, the swapchain 18, resources 11, views 9 and state objects 8.

## ABI notes

`D3DPRESENT_PARAMETERS`, `D3DVERTEXBUFFERDESC`, and `D3DVIEWPORT9` use the field order from the Wine reference headers. On 64-bit targets the COM methods use the platform calling convention. The Windows 32-bit build uses `__stdcall`.

The C rasterizer draw functions take ten floats per vertex: `x, y, z, w, nx, ny, nz, color bits, u, v`. The color bits are a little-endian `uint32_t` copied into the float slot.

D3D11 GUIDs, enums and structure layouts were transcribed from the locally installed MinGW-w64 headers (`d3d11.h`, `d3dcommon.h`, `dxgi.h`, `dxgiformat.h`, `dxgicommon.h`). Vtable slot counts and argument counts were taken from Wine's `d3d11.idl` and `dxgi.idl` and cross-checked against those headers. Only the methods listed above have implementations; every other slot points at an arity-correct stub returning `E_NOTIMPL`. The two creation exports use the unmangled C ABI and take pointer-sized stand-ins for the Windows interface, enum and `HMODULE` parameters.
