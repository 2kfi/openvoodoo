# D3D10 shim feature matrix

Scope: `src/d3d10.cpp`. ABI source of truth: `include/ov/compat/d3d10_abi.h`
and installed MinGW `d3d10.h`/`dxgi.h` for slot order, arity, GUIDs and struct
layouts. The shim is a compatibility layer over `ov::Backend`, not a D3D10 driver.

## ABI audit

| Interface | Slots | Result |
| --- | ---: | --- |
| `ID3D10Device` | 98 | Slot table arities match MinGW `d3d10.h`; key slots wired, remaining slots are arity-correct E_NOTIMPL stubs. |
| `IDXGISwapChain` | 18 | Exact slot count/arity; Present/GetBuffer/GetDesc/GetDevice/QueryInterface/AddRef/Release implemented. |
| `ID3D10Texture2D` | 13 | QueryInterface/AddRef/Release/GetDevice/Map/Unmap/GetDesc implemented. |
| `ID3D10Buffer` | 13 | QueryInterface/AddRef/Release/GetDevice/Map/Unmap/GetDesc implemented. |
| `ID3D10RenderTargetView`/`DepthStencilView`/`ShaderResourceView` | 9 | QueryInterface/AddRef/Release/GetDevice/GetResource/GetDesc implemented. |
| `ID3D10BlendState`/`DepthStencilState`/`RasterizerState`/`SamplerState` | 8 | QueryInterface/AddRef/Release/GetDevice/GetDesc implemented. |

GUIDs and key struct sizes/offsets are asserted in `tests/test_d3d10.cpp`.
Every unwired slot is a non-null arity-correct stub returning `E_NOTIMPL`.

View/state `GetDesc` returns the descriptor captured at creation, using SDK
struct layouts (RTV/DSV 20 bytes, SRV 24; blend/depth-stencil/rasterizer/sampler
68/52/40/52). A null view desc yields the SDK `Texture2D` defaults for the
resource (format from the resource, dimension 4/3/4 for RTV/DSV/SRV, top mip 0,
SRV `MipLevels` from the resource). View dimension and union payload bytes are
echoed from creation, not validated or translated; `GetDesc` reflects the stored
creation input, not backend state.

## Implemented and approximated

- Device creation/exports: `D3D10CreateDevice`, `D3D10CreateDeviceAndSwapChain`
  (unmangled). Device reports `D3D10_SDK_VERSION`; `GetCreationFlags` always
  returns 0 and ignores creation flags (Approximated in the matrix);
  `GetDeviceRemovedReason` returns `S_OK`.
- Resources: `CreateBuffer`, `CreateTexture2D` with CPU mirror storage;
  `Map`/`Unmap` for textures/buffers; `GetDesc` for resources/views/states.
  Backend buffer/texture handles are created when a backend is available and
  destroyed on final release.
- Private data: `SetPrivateData`/`GetPrivateData`/`SetPrivateDataInterface`
  are real GUID-keyed CPU-side shim storage on the device, resources, views,
  states, and swapchain. Binary data is copied; interface data is AddRef'd and
  released on replacement/clear/destruction. Absent GUID, null pointer, size, and
  interface-as-bytes queries return error codes (no fake data). On
  `ID3D10Device`, slot 66 `GetPrivateData` reads the device's GUID-keyed bytes
  (or reports the stored size when the output pointer is null), slot 67
  `SetPrivateData` copies bytes or clears the entry for a null pointer with
  size 0, and slot 68 `SetPrivateDataInterface` stores an AddRef'd `IUnknown`
  or clears the entry for a null pointer. Interface entries cannot be read as
  bytes. Slot order, arity, and the 98-slot count are unchanged. Not
  backend/driver private data.
- Views/state objects: RTV/DSV/SRV creation, blend/depth-stencil/rasterizer/sampler
  state creation, `OMSetRenderTargets`, `OMSetBlendState`, `OMSetDepthStencilState`,
  `RSSetState`, `RSSetViewports`, `RSSetScissorRects`, `IASetPrimitiveTopology`,
  `IASetVertexBuffers`, `IASetIndexBuffer`, `IASetInputLayout` (stored), `ClearState`, `Flush`.
  In the feature matrix `IASetInputLayout`, `OMSetRenderTargets`, `OMSetBlendState`,
  `OMSetDepthStencilState` and `RSSetState` are `Approximated`: state is stored and
  only partially mapped (no layout semantics, no bound DSV/depth target in draws,
  blend op/`BlendFactor`/sample mask and stencil ref/funcs/ops/mask ignored, fill
  mode/depth func/depth bias ignored).
- Rendering: `ClearRenderTargetView` clears CPU mirror and, when backend path is
  active, translates to `ov::Backend::clear` with `ov::BackendState`. `ClearDepthStencilView`
  clears depth/stencil mirror for supported formats. `Draw`/`DrawIndexed` build
  `ov::BackendVertex` data from bound vertex/index buffers and issue `Backend::draw`
  after `Backend::restoreState`; state is captured with `Backend::saveState`.
- State translation (`buildBackendState`): first viewport (or RTV[0] resource
  size), first scissor rect when `scissorEnable`, cull mode, blend enable and
  slot-0 source/destination factors as a best-effort `BlendMode`, depth
  enable/write, and sampler slot 0 filter/`addressU`. Not applied: blend op,
  `BlendFactor`/sample mask, stencil ref/funcs/ops/mask, fill mode, depth func,
  depth bias, extra viewports/scissor rects, and other sampler slots/address
  modes; draws do not bind a DSV/depth target. Best-effort
  mappings: `D3D10_CULL_FRONT/BACK` -> `CullMode::CounterClockwise/Clockwise`;
  unknown filter -> `Nearest`/`Bilinear` heuristic; unsupported address modes ->
  `Clamp`; unsupported topology falls back to triangle/line/point list as applicable.

## Present path

`SwapChain::Present` routes through `ov::Backend`:

- **Vulkan path (may be SwiftShader software; not hardware-GPU validation)**: when
  `ov::createBestBackend` selects `BackendKind::Vulkan`
  and initialization succeeds through that real backend, the source sets
  `hardwarePresentPath` to true and `presentPath="hardware"`. That string is a
  source label for any initialized Vulkan backend, including a software ICD.
  Present calls `Backend::present()` with no `ov::Surface` copy on this path.
- **Software fallback**: when the real factory selects software, or Vulkan is
  unavailable/fails to initialize on this host, the shim uses the factory/software
  backend when usable, otherwise the embedded local `SoftwareBackend` as a last
  resort. `presentPath="software-fallback"` and reason is prefixed
  `Vulkan backend:` (factory reason). The source emits the `"hardware"` label
  only when a Vulkan backend initializes; on an ICD-less host it does not.

`OV_EXPORT const char *OV_STDCALL D3D10GetSwapChainPresentPath(void *swapChain)`
reports the last present path string for the swapchain (`"hardware"`,
`"software-fallback"`, `"error:..."`, or `"none"`). The `"hardware"` value is
the source label for the Vulkan path, not evidence of a hardware GPU or WSI
presentation.

## Explicitly unsupported / limitations

- Shaders, input layout semantic decoding, constant buffers, texture sampling,
  UAVs, compute, geometry/tessellation stages, queries, predicates, and most DXGI
  adapter/output/mode management are not implemented. Slots remain arity-correct
  `E_NOTIMPL` stubs; no fake GPU results are returned.
- `IASetInputLayout` stores the layout object but vertex attribute semantics are
  not fully translated; draw path assumes `BackendVertex`-compatible input where possible.
- D3D10 depth/stencil/blend equations and many enum values are approximated to
  `ov::BackendState` capabilities; unsupported combinations are documented by behavior,
  not silently fabricated as full D3D10 fidelity.
- Real Vulkan hardware present is not exercisable on this ICD-less host; the
  observed runtime path is truthful `software-fallback` with factory reason.
  An injected Vulkan backend test proves the Vulkan present path uses the
  selected backend without the software Surface mirror; it does not validate
  hardware-GPU execution or WSI presentation.
- `ResolveSubresource`, `CopyResource`, `CopySubresourceRegion`, `GenerateMips`,
  multisample resolve, and format conversion beyond basic RGBA8/BGRA8/RGBA16F/R32F
  paths are limited or stubbed.

## Tests

`tests/test_d3d10.cpp` (assert-based) covers:
- GUID/struct size/offset checks for D3D10/DXGI ABI.
- Device/swapchain vtable presence for key slots and unmangled exports via `dlsym`.
- Resource lifecycle: texture/buffer creation, map/unmap, RTV/DSV/SRV creation.
- View/state `GetDesc` round-trips with SDK-derived literal fields, struct
  size/offset checks, and null-desc SDK default assertions.
- Private data round-trip on device slots 66-68 and swapchain/texture/buffer/views/states with
  SDK-literal GUIDs, binary copy, interface AddRef/Release replacement and
  clear, absent-GUID errors, null/out-size edge cases, and large payload;
  device slot count/arity expectations are also asserted.
- State capture/restore through `Backend::saveState`/`restoreState`.
- Draw output pixels through backend-routed draw/clear.
- Present path selection/reporting (`D3D10GetSwapChainPresentPath`) and truthful software fallback behavior.
- Injected Vulkan backend (via `ov::d3d10::setBackendFactoryForTests`) proving `Present` uses the selected backend and reports `hardware`.
