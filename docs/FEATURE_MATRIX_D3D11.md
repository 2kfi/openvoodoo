# D3D11 compatibility matrix

Scope: `src/d3d11.cpp`, `tests/test_d3d11.cpp`. Slot numbers are zero-based
indices into the COM vtables declared by MinGW-w64 `d3d11.h` / `dxgi.h` and
`include/ov/compat/d3d11_abi.h`. All 43 device, 115 immediate-context, 18
swapchain, 11 resource, 9 view and 8 state slots are populated with
arity-correct functions; unimplemented slots return `E_NOTIMPL` and are listed
below.

## Backend selection and presentation

- `ov::createBestBackend` is resolved through a weak symbol. If no backend
  implementation is linked, the shim uses its own `SoftwareBackend`, which
  implements `ov::Backend` on top of `Rasterizer`/`Surface`.
- `D3D_DRIVER_TYPE_SOFTWARE` always selects the in-shim software backend even
  when a hardware backend is linked.
- `D3D11CreateDeviceAndSwapChain` calls `Backend::initialize` with the swapchain
  size. Clear, draw and present always go through `ov::Backend`.
- Hardware path (`kind() != BackendKind::Software`): `IDXGISwapChain::Present`
  calls `Backend::present()` only. It does not call `frontSurface()`, swap
  `Surface` objects or copy pixels through `ov::Surface`. A hardware backend
  may return null from `frontSurface()`; the shim does not require a CPU mirror.
- Software fallback: `Present` swaps the backend's `Surface` with the
  swapchain's front `Surface` (the historical behavior). This is a documented
  software fallback, not the hardware path.
- The `Backend` contract has no render-target binding method. An RTV created
  for the swapchain backbuffer targets the backend's current output. Offscreen
  RTVs are emulated only in the software fallback by clearing the local
  mirror after `Backend::clear`.

## Mapped resources and state

| D3D11 concept | Mapping |
| --- | --- |
| Buffers | CPU byte vector plus `Backend::createBuffer`/`updateBuffer` handle. `Map(WRITE_DISCARD)`, `Map(WRITE)` and `UpdateSubresource` sync the handle on unmap/call. |
| Textures | Single ARGB8888 2D texture, mip 0, array size 1, sample count 1; `Backend::createTexture`/`updateTexture`. |
| RTV / SRV / DSV | Views hold the resource and its backend handle; SRV binds `BackendState.texture` through `PSSetShaderResources`. |
| Blend state | `D3D11_BLEND_DESC` -> `BackendState.blend` (alpha, additive, multiply, none). Blend factor and per-target masks are not applied. |
| Depth-stencil state | `DepthEnable` / `DepthWriteMask` -> `BackendState.depthTest` / `depthWrite`. Stencil ops are not applied. |
| Rasterizer state | `CullMode` -> `BackendState.cull`; `ScissorEnable` selects the scissor rect. Fill mode, depth bias and multisample flags are not applied. |
| Sampler state | Filter -> `BackendState.filter`; address U -> `BackendState.wrap`. Other sampler fields are not applied. |
| Viewport / scissor | `RSSetViewports` / `RSSetScissorRects` -> `BackendState.viewport` / `scissor` (first element only). |
| Topology | Point, line, triangle-list, triangle-strip and triangle-fan -> `Backend::draw` primitives; strips and fans are expanded by the software backend. |
| Vertex / index bindings | `IASetVertexBuffers`, `IASetIndexBuffer`, `Draw`, `DrawIndexed` decode vertices and indices and pass them to `Backend::draw`. Only the fixed `Vertex`/`BackendVertex` layout is decoded. |
| Other `BackendState` fields | Matrices, alpha test, fog, material, ambient and lights are seeded with `Backend::saveState` at device/swapchain creation, preserved across state changes, restored by `ClearState`, and applied in full by the software backend. D3D11 has no direct API in this shim that writes them. |

## Implemented vtable slots

- Device: 0-3, 5, 7, 9-12, 15, 20-24, 30, 37-40.
- Immediate context: 0-3, 8-19, 24, 33, 35-36, 43-45, 48, 50, 53, 83, 95-96,
  110-113.
- Swapchain: 0-3, 7-9, 12.
- Resource: 0-3, 7, 10 (`GetDesc` on buffer/texture objects).
- View: 0-3, 7.
- State/input-layout/shader/query objects: 0-3.

`QueryInterface` supports `IID_IUnknown`, `ID3D11Device`, `ID3D11DeviceContext`,
`ID3D11DeviceChild`, `ID3D11Resource`, `ID3D11View`, the buffer/texture/view/
state-specific IIDs, `ID3D11InputLayout`, `ID3D11VertexShader`,
`ID3D11PixelShader`, `ID3D11Query`, and the DXGI swapchain IIDs.

## Unsupported slots (arity-correct `E_NOTIMPL`)

| Interface | Slots | Notes |
| --- | --- | --- |
| Device | 4, 6 | 1D/3D textures; only `CreateTexture2D` is implemented. |
| Device | 8 | `CreateUnorderedAccessView`; UAV creation is not exposed. |
| Device | 13, 14, 16-19 | Geometry, hull, domain and compute shaders, stream output; bytecode objects are opaque and only VS/PS creation is accepted. |
| Device | 25-29, 31-36, 41-42 | Predicates, counters, deferred contexts, shared resources, format/counter/feature queries, private data, exception mode. |
| Context | 4-7, 16 | Private data and constant buffers. |
| Context | 20-23, 25-32 | Instanced/indirect draws, GS bindings, VS/GS shader resources and samplers, begin/end queries, predication. |
| Context | 34, 37-42 | UAV binding, stream output, draw-auto, compute dispatch. |
| Context | 46-47, 49, 51-52, 54-58 | Copies, structure counts, UAV clears, mip generation, resource LOD, resolve, command lists. |
| Context | 59-82, 84-94, 97-109 | Shader-stage setters/getters other than PS/VS shaders, PS resources/samplers, topology and viewport/scissor getters. |
| Context | 114 | `FinishCommandList`; deferred execution is unsupported. |
| Swapchain | 4-6, 10-11, 13-17 | Private data/parent, fullscreen state, resize, output, frame statistics and present count. |
| Resource | 4-6, 8-9 | Private data and eviction priority. |
| View | 4-6, 8 | Private data and view `GetDesc`. |
| State object | 4-6, 7 | Private data and state `GetDesc` (kept as a stub because the existing core ABI test asserts `E_NOTIMPL`). |

## Known gaps and failure modes

- Shaders are opaque objects: bytecode is stored and bindings are accepted, but
  no shader code is executed by the backend. Only vertex data laid out as
  `ov::Vertex` is decoded; input-layout elements are stored after a basic
  non-empty check but do not change vertex decoding.
- Depth-stencil views require a texture with `D3D11_BIND_DEPTH_STENCIL`, but
  only ARGB8888 textures exist. `ClearDepthStencilView` forwards the depth
  value to `Backend::clear` and returns `E_NOTIMPL` when stencil clear is
  requested. There is no stencil buffer.
- Index buffers accept 16-bit and 32-bit unsigned indices; instanced,
  indirect and auto draws are stubs.
- Queries and predicates are opaque objects; `Begin`, `End`, `GetData` and
  predication are stubs.
- Deferred and compute contexts are not created; `CreateDeferredContext` is a
  stub and all compute/UAV slots are stubs.
- Multisampling is rejected: `CreateTexture2D` and swapchain creation require
  `SampleDesc.Count == 1`; `CheckMultisampleQualityLevels` reports zero
  quality levels for count 1 and rejects higher counts.
- Swapchain buffer count other than 1 is not validated against multiple
  buffers; only buffer 0 is exposed through `GetBuffer`.
- `Map(READ)` returns the CPU mirror. On hardware backends this mirror is not
  a GPU readback and may be stale; `frontSurface()` may be null.
- Blend factor, per-render-target blend masks, sampler border/LOD/anisotropy,
  fill mode, depth bias and format-specific texture formats are ignored.
- The software backend is synchronous; `Flush` only re-applies backend state,
  and there is no command buffering or timing simulation.

## Tests

`tests/test_d3d11.cpp` is not part of the existing CMake test target (CMake
ownership is outside this worktree). Build and run manually, for example:

```
g++ -std=c++17 -Wall -Wextra -Wpedantic -rdynamic -Iinclude \
  tests/test_d3d11.cpp src/d3d11.cpp src/rasterizer.cpp src/surface.cpp \
  src/types.cpp -o /tmp/opencode/test_d3d11-gcc && /tmp/opencode/test_d3d11-gcc
```

It injects a fake `ov::createBestBackend` to verify hardware selection,
backend clear/draw/present routing, no `Surface` access on the hardware
present path, full backend-state translation, and a fallback mode that checks
actual clear/draw/present pixels.
