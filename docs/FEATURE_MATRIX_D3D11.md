# D3D11 compatibility matrix

Scope: `src/d3d11.cpp`, `tests/test_d3d11.cpp`. Slot numbers are zero-based
indices into the COM vtables declared by MinGW-w64 `d3d11.h` / `dxgi.h` and
`include/ov/compat/d3d11_abi.h`. All 43 device, 115 immediate-context, 18
swapchain, 11 resource, 9 view and 8 state slots are populated with
arity-correct functions; unimplemented slots return `E_NOTIMPL` and are listed
below.

## Backend selection and presentation

Device creation accepts UNKNOWN (automatic selection), hardware and software
driver types, a null adapter/software-module handle, and the documented
D3D11_CREATE_DEVICE_SINGLETHREADED flag only. Other selectors/flags return
DXGI_ERROR_UNSUPPORTED. The swapchain is restricted to one RGBA8 buffer,
sample count 1/quality 0, DXGI_USAGE_RENDER_TARGET_OUTPUT, discard swap effect,
and zero flags.

The production factory currently selects the core Software backend. The
optional Vulkan runtime is discovery-only; neither a hardware ICD nor
SwiftShader can satisfy BackendKind::Vulkan in production. Injected
Vulkan-kind test backends verify routing only and do not exercise Vulkan device
creation or GPU execution.

D3D11 swapchain initialization passes outputWindow through BackendWindowDesc.
On Windows the Software backend presents CPU-rendered pixels to that HWND with
GDI. The client rectangle is queried on each present; this is software window
presentation, not GPU rendering, DXGI/WSI, or VSync. An unavailable native
destination fails initialization or presentation rather than reporting success.

- OMSetRenderTargets stores up to eight device-owned RTVs and an optional DSV.
  ClearRenderTargetView routes to the resource named by its view, regardless of
  which RTV is currently bound.
- Draw and DrawIndexed use RTV slot 0. A draw with another non-null RTV slot
  also bound returns DXGI_ERROR_UNSUPPORTED: shader execution and distinct
  pixel-shader MRT outputs are not implemented. A missing slot-0 RTV returns
  DXGI_ERROR_INVALID_CALL.
- ClearDepthStencilView returns E_NOTIMPL for requested depth/stencil clears.
  There is no D3D11 depth/stencil storage; a depth clear must not accidentally
  clear the color target.
- Present(0, 0) presents the swapchain's explicit backbuffer target through
  Backend::presentRenderTarget. The software backend exchanges its pixels
  with the front surface while preserving the target handle and resource
  identity. A legacy backend can still use target zero via the default methods.
- ResizeBuffers supports one buffer, the current RGBA8 format, zero flags and
  dimensions up to 8192. It returns DXGI_ERROR_INVALID_CALL while an
  application-held backbuffer/view reference remains; release those references
  before resizing. The existing resource is resized in place and prior pixels
  are discarded.

Present sync intervals 1-4 and unsupported flags return DXGI_ERROR_UNSUPPORTED;
intervals above 4 return DXGI_ERROR_INVALID_CALL. DXGI_PRESENT_TEST for
intervals 0-4 is a side-effect-free probe. No VBlank timing, tearing or hardware
present is implemented.

## Mapped resources and state

| D3D11 concept | Mapping |
| --- | --- |
| Buffers | CPU byte vector plus `Backend::createBuffer`/`updateBuffer` handle. `Map(WRITE_DISCARD)`, `Map(WRITE)` and `UpdateSubresource` sync the handle on unmap/call. |
| Textures | Single ARGB8888 2D texture, mip 0, array size 1, sample count 1; `Backend::createTexture`/`updateTexture`. |
| `Map(READ)` on a texture/backbuffer | Exposes the backend's CPU render-target surface when available; a legacy target-zero backend may expose only the shim's CPU mirror. This is not GPU readback. Injected Vulkan-kind tests return no CPU surface. |
| RTV / SRV / DSV | RTVs identify independently allocated backend color targets; SRV binds `BackendState.texture` through `PSSetShaderResources`. DSV resources are CPU-side only; depth/stencil clear is unsupported. |
| Blend state | `D3D11_BLEND_DESC` -> `BackendState.blend` (alpha, additive, multiply, none). Blend factor and per-target masks are not applied. |
| Depth-stencil state | `DepthEnable` / `DepthWriteMask` -> `BackendState.depthTest` / `depthWrite`. Stencil ops are not applied. |
| Rasterizer state | `CullMode` -> `BackendState.cull`; `ScissorEnable` selects the scissor rect. Fill mode, depth bias and multisample flags are not applied. |
| Sampler state | Filter -> `BackendState.filter`; address U -> `BackendState.wrap`. Other sampler fields are not applied. |
| Viewport / scissor | `RSSetViewports` / `RSSetScissorRects` -> `BackendState.viewport` / `scissor` (first element only). |
| Topology | Point, line, triangle-list, triangle-strip and triangle-fan -> target-aware backend draw operations; strips and fans are expanded by the software backend. |
| Vertex / index bindings | `IASetVertexBuffers` accepts one non-null buffer at slot 0 with a non-null stride of at least `sizeof(BackendVertex)` and zero offset. `IASetIndexBuffer` accepts R16/R32 indices with a width-aligned offset inside the buffer. `Draw` and `DrawIndexed` decode vertices and indices and route to bound RTV slot 0. Only the fixed `Vertex`/`BackendVertex` layout is decoded. |
| Other `BackendState` fields | Matrices, alpha test, fog, material, ambient and lights are seeded with `Backend::saveState` at device/swapchain creation, preserved across state changes, restored by `ClearState`, and applied in full by the software backend. D3D11 has no direct API in this shim that writes them. |

## Implemented vtable slots

- Device: 0-3, 5, 7, 9-12, 15, 20-24, 30, 34-42.
- Immediate context: 0-6, 8-19, 24, 33, 35-36, 43-45, 48, 50, 53, 83, 95-96,
  110-113.
- Swapchain: 0-5, 7-9, 12-13.
- Resource: 0-2, 4-7, 10 (`GetDesc` on buffer/texture objects).
- View: 0-2, 4-7.
- State/input-layout/shader/query objects: 0-2, 4-6.

Private data uses one GUID-keyed CPU-side store per shim object. `SetPrivateData`
copies bytes, a null or zero-size set clears the tag, `GetPrivateData` supports
size queries and rejects short buffers without a partial copy, and
`SetPrivateDataInterface` AddRefs/Releases an external `IUnknown` through vtable
slots 1/2. This is shim memory only; it is not visible to the backend or driver.

Device slots 41/42 (`SetExceptionMode`/`GetExceptionMode`) are a CPU-only zero-mode
shim. The stored mode starts at 0; `SetExceptionMode(0)` returns `S_OK`, while any
nonzero flag returns `E_INVALIDARG` and leaves the stored value unchanged. No
exception flag constants exist in the MinGW-w64 header, so none are accepted.
`GetExceptionMode` returns the stored CPU-side value. This state is separate from
creation flags and feature level and is not passed to a backend or driver.

Swapchain slot 7 (`IDXGIDeviceSubObject::GetDevice`) returns the owning D3D11
device. Resource slot 3 (`GetDevice`) returns the owning device for buffers and
textures. State/layout/shader/query objects retain their existing CPU-side
placeholder behavior.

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
| Device | 25-29, 31-33 | Predicates, counters, deferred contexts, shared resources, format/counter/feature queries. |
| Context | 7, 16 | Constant buffers; private data is implemented via the CPU-side store. |
| Context | 20-23, 25-32 | Instanced/indirect draws, GS bindings, VS/GS shader resources and samplers, begin/end queries, predication. |
| Context | 34, 37-42 | UAV binding, stream output, draw-auto, compute dispatch. |
| Context | 46-47, 49, 51-52, 54-58 | Copies, structure counts, UAV clears, mip generation, resource LOD, resolve, command lists. |
| Context | 59-82, 84-94, 97-109 | Shader-stage setters/getters other than PS/VS shaders, PS resources/samplers, topology and viewport/scissor getters. |
| Context | 114 | `FinishCommandList`; deferred execution is unsupported. |
| Swapchain | 6, 10-11, 13-17 | Parent, fullscreen state, resize, output, frame statistics and present count. |
| Resource | 8-9 | Eviction priority. |
| View | 8 | View `GetDesc`. |
| State object | 7 | State `GetDesc` (kept as a stub because the existing core ABI test asserts `E_NOTIMPL`). |

## Known gaps and failure modes

- Shaders are opaque objects: bytecode is stored and bindings are accepted, but
  no shader code is executed by the backend. Only vertex data laid out as
  `ov::Vertex` is decoded; input-layout elements are validated (non-null
  semantic name, format other than `DXGI_FORMAT_UNKNOWN`, at most 32 elements,
  input slot below 32, per-vertex or per-instance class) and stored, but they do
  not change vertex decoding. `IASetVertexBuffers` requires a non-null stride,
  and `IASetIndexBuffer` rejects unaligned or out-of-range offsets.
- Depth-stencil views require a texture with `D3D11_BIND_DEPTH_STENCIL`, but
  no depth/stencil target storage is implemented. `ClearDepthStencilView`
  returns `E_NOTIMPL` for requested depth or stencil clears rather than
  clearing the bound color output by mistake.
- Index buffers accept 16-bit and 32-bit unsigned indices; instanced,
  indirect and auto draws are stubs.
- Queries and predicates are opaque objects; `Begin`, `End`, `GetData` and
  predication are stubs.
- Private data lives only in the shim's CPU-side map; it is not propagated to
  the selected backend or driver. Storing a shim object as its own private
  interface can create a lifetime cycle.
- Deferred and compute contexts are not created; `CreateDeferredContext` is a
  stub and all compute/UAV slots are stubs.
- Multisampling is rejected: `CreateTexture2D` and swapchain creation require
  `SampleDesc.Count == 1`; `CheckMultisampleQualityLevels` reports zero
  quality levels for count 1 and rejects higher counts.
- Swapchain buffer count other than 1 is not validated against multiple
  buffers; only buffer 0 is exposed through `GetBuffer`.
- `Map(READ)` returns a CPU render-target Surface only when the selected
  backend exposes one. This is not GPU readback; the injected Vulkan-kind test
  backend returns no CPU surface. The production factory currently selects
  Software.
- Blend factor, per-render-target blend masks, sampler border/LOD/anisotropy,
  fill mode, depth bias and format-specific texture formats are ignored.
- The software backend is synchronous; `Flush` only re-applies backend state,
  and there is no command buffering or timing simulation.

## Tests

`tests/test_d3d11.cpp` is registered in `CMakeLists.txt` as `ov_d3d11_tests`
(ctest name `d3d11`). Run it with `ctest -R '^d3d11$'`. It can also be built
manually, for example:

```
g++ -std=c++17 -Wall -Wextra -Wpedantic -rdynamic -Iinclude \
  src/*.cpp tests/test_d3d11.cpp -o /tmp/opencode/test_d3d11-gcc && \
  /tmp/opencode/test_d3d11-gcc
clang++ -std=c++17 -Wall -Wextra -Wpedantic -rdynamic -Iinclude \
  src/*.cpp tests/test_d3d11.cpp -o /tmp/opencode/test_d3d11-clang && \
  /tmp/opencode/test_d3d11-clang
```

It uses `ov::d3d11::setBackendSelectorForTests` to inject a `FakeBackend` with
explicit `BackendKind::Vulkan` or `BackendKind::Software` kinds; the
Vulkan-kind case proves routing only, not hardware execution. Tests check that
the Vulkan-kind path calls `Backend::present()` without touching
`frontSurface()` or a CPU mirror, that the local software path swaps `Surface`
objects without calling `Backend::present()`, that a forced fallback and an
`initialize` failure report `BackendKind::Software` with their reasons, and that
`D3D_DRIVER_TYPE_SOFTWARE` never selects a Vulkan kind. State-setter tests
assert translation into `BackendState`, save/restore on `ClearState`, and
clear/draw routing; pixel tests cover red clear, the drawn triangle center and
the post-`Present` front buffer. The real `ov::createBestBackend` fallback is
checked separately, with conditional `Map(READ)` and front-surface pixel checks.
Hardware-GPU/WSI checks are skipped with printed reasons. Creation-input
validation tests cover null, zero, oversized and out-of-range input-layout
element arrays, malformed element fields, null/zero shader bytecode, vertex
buffer null/stride/offset/slot/count cases, index buffer format/alignment/range
cases, and a `DrawIndexed` offset product that overflows 32-bit `size_t`. These
are CPU/software checks against the shim's validation only; shader bytecode is
not executed and no GPU behavior is claimed. Private-data checks
use SDK-literal GUIDs from `d3dcommon.h`/`d3d11.h`, cover device, context,
swapchain, resources, views and all state/layout/shader/query objects, and
verify CPU-side shim storage rather than backend or driver private data.
