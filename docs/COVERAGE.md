# Coverage

This file records what the current source implements. COM vtables keep the upstream method order and argument count. Unimplemented methods return `E_NOTIMPL` through a shared stub table.

| Area | Entry points | What works | What is not covered |
| --- | --- | --- | --- |
| Core rasterizer | `ov::Rasterizer`, `ov::Surface` | PAL8, L8, RGB555, RGB565, RGB888, ARGB8888 surfaces; blits with color keys and stretching; clipping; depth testing and writes; nearest/bilinear textures; fog; alpha, additive, and multiply blending; directional and point lights; points, lines, and triangles | Hardware acceleration, shaders, mipmap chains, multisampling |
| DirectDraw | `DirectDrawCreate`, `DirectDrawCreateEx`, `DirectDrawCreateClipper` | DirectDraw7 object, primary and back surfaces, palettes, clippers, display modes, locks, blits, flips, private data, DDCAPS driver/HEL enumeration, overlay color keys, position and show/hide state | Full DDraw1/2/3/4/5 semantics, overlay compositing and z-order, hardware caps beyond the shared DDCAPS prefix |
| Direct3D 7 | `Direct3DCreate7` | D3D7 object, device creation, 49-slot device vtable, FVF vertex decoding, draw primitives, vertex-buffer and indexed vertex-buffer draws, transforms, render states, textures, render-state state blocks | Mesh interfaces; state blocks do not capture transforms, viewport, lights or textures |
| Direct3D 8 | `Direct3DCreate8` | D3D8 object, 97-slot device vtable, 19-slot texture vtable, 14-slot vertex buffer vtable, device creation, display mode and caps, textures, vertex buffers, stream sources, draw primitives | Effects, state blocks, swap chains, volume and cube textures |
| Direct3D 9 | `Direct3DCreate9` | D3D9 object, 119-slot device vtable, 22-slot texture vtable, the same resource and draw path as D3D8, five-argument `SetStreamSource` | Most D3D9-only device methods, pixel shaders, queries, occlusion state |
| D3D12 output shim | `D3D12CreateDevice`, `D3D12GetDebugInterface` | Unmangled C exports, device/debug COM identity and refcounts, 44-slot device vtable, queue/allocator/list/heap/resource vtables with verified slots and arities, committed buffer/Texture2D resources, RTV heap handles, `Map`/`Unmap`, minimal command recording (`Close`, `Reset`, topology, viewport, vertex buffers, render targets, clear, draw) and software `ExecuteCommandLists` | GPU execution, fences and synchronization, swap chains and DXGI, pipeline-state objects, root signatures and descriptor tables, bundles, copy/resolve commands, SRV/UAV/sampler views, queries, multiple heaps/resources per draw, most device/list methods are `E_NOTIMPL` stubs |
| Glide | `grGlideInit`, `grSstWinOpen`, `grColorPackRGBA`, `grVertexLayout`, `grDrawPoint`, `grDrawLine`, `grDrawTriangle`, `grDrawVertexArray`, `grDrawVertexArrayLinear`, `guDrawTriangleWithClip` | Classic `GrVertex` layout with two TMU entries, mapped resolution enums, packed width/height values, point/line/triangle/polygon vertex arrays, mutex-guarded singleton state | Non-classic vertex layouts, Glide3 extensions |
| C ABI | `ov_*` from `include/ov/ov.h` | Surfaces, blits, rasterizer state and draws, INI-style config load/save | Stable ABI versioning beyond 0.1.0 |
| Rust | `rust/` crate | Safe wrappers around the C ABI, 2021 edition, no third-party dependencies | Lifetime pinning for textures passed to `set_texture` |

## Vtable sizes

`IDirect3D7` has 8 methods, `IDirect3D8` has 16, and `IDirect3D9` has 17. Device vtables have 49, 97, and 119 slots respectively. Texture vtables have 19 slots for D3D8 and 22 for D3D9. Vertex buffer vtables have 9 slots for D3D7 and 14 for D3D8/9.

The D3D12 shim uses `ID3D12Device` (44 slots), `ID3D12CommandQueue` (19), `ID3D12CommandAllocator` (9), `ID3D12GraphicsCommandList` (60), `ID3D12DescriptorHeap` (11), `ID3D12Resource` (15), and `ID3D12Debug` (4). Slot order and argument counts were cross-checked against Wine `d3d12.idl`/`d3d12sdklayers.idl` and the installed MinGW headers. Unimplemented slots keep their real arity in the shared stub table and return `E_NOTIMPL`.

## ABI notes

`D3DPRESENT_PARAMETERS`, `D3DVERTEXBUFFERDESC`, and `D3DVIEWPORT9` use the field order from the Wine reference headers. On 64-bit targets the COM methods use the platform calling convention. The Windows 32-bit build uses `__stdcall`.

D3D12 GUIDs, enums (`D3D12_SDK_VERSION = 602`, `DXGI_FORMAT_R8G8B8A8_UNORM = 0x1c`, `D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST = 4`) and struct field order follow the same sources. Struct-return vtable arities include the hidden result pointer used by the MinGW vtable. The two `D3D12*` exports are `extern "C"` so they stay unmangled in `libopenvoodoo.so`. Resource creation accepts only default/upload heaps, 4-byte buffers and R8G8B8A8 Textures2D; for buffers, `Width` is interpreted as a count of 4-byte elements, not bytes. There is no real GPU acceleration, pipeline state, root signature or swap-chain support: recorded commands replay through the existing software rasterizer.

The C rasterizer draw functions take ten floats per vertex: `x, y, z, w, nx, ny, nz, color bits, u, v`. The color bits are a little-endian `uint32_t` copied into the float slot. The D3D12 vertex-buffer path uses the same layout and stride.
