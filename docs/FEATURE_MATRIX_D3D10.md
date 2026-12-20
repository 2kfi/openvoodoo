# D3D10 shim feature matrix

Scope: `src/d3d10.cpp`. ABI source of truth: `include/ov/compat/d3d10_abi.h`
and installed MinGW `d3d10.h`/`dxgi.h` for slot order, arity, GUIDs and struct
layouts. The shim is a compatibility layer over `ov::Backend`, not a D3D10 driver.

## ABI audit

| Interface | Slots | Result |
| --- | ---: | --- |
| `ID3D10Device` | 98 | Slot table arities match MinGW `d3d10.h`; key slots (including slot 6 `PSSetSamplers`) wired, remaining slots are arity-correct E_NOTIMPL stubs. |
| `IDXGISwapChain` | 18 | Exact slot count/arity; Present/GetBuffer/GetDesc/GetDevice/ResizeBuffers/QueryInterface/AddRef/Release implemented. |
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
  destroyed on final release. Vertex/index binding and draw input ranges use
  widened arithmetic and format validation to reject overflow/out-of-range
  buffers before reading them.
- Creation validation: `CreateInputLayout`, `CreateVertexShader`, and
  `CreatePixelShader` clear output pointers and validate required pointers,
  element counts, and bytecode lengths before returning `E_NOTIMPL` for valid
  requests. No layout or shader object is created or executed.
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
  state creation, OMSetRenderTargets, OMSetBlendState, OMSetDepthStencilState,
  RSSetState, RSSetViewports, RSSetScissorRects, IASetPrimitiveTopology,
  IASetVertexBuffers, IASetIndexBuffer, IASetInputLayout (stored),
  PSSetSamplers (slot 6), ClearState, and Flush. Bound RTV resources own
  independent backend target handles. Clear routes to the supplied view;
  Draw/DrawIndexed route to RTV[0] only when it is the sole non-null RTV.
  Because the shim does not execute D3D10 shaders, a draw with multiple
  non-null RTV slots is ignored rather than partially writing RTV[0]. The
  device draw ABI is void and cannot report this unsupported combination.
  Depth/stencil clear is not implemented because the shim has no D3D10
  depth/stencil storage.
- Rendering: ClearRenderTargetView routes through Backend::clearRenderTarget
  for the supplied RTV target handle; Draw and DrawIndexed use
  Backend::drawRenderTarget for RTV slot 0 after applying BackendState. A draw
  is skipped when another RTV slot is non-null because shader MRT outputs are
  not implemented. The CPU mirror maps the selected target surface, and target
  writes are synchronized to the texture resource used for later sampling.
  Depth/stencil clear is a no-op because there is no D3D10 depth/stencil storage.
- State translation (`buildBackendState`): first viewport (or RTV[0] resource
  size), first scissor rect when `scissorEnable`, cull mode, blend enable and
  slot-0 source/destination factors as a best-effort `BlendMode`, depth
  enable/write, and sampler slot 0 filter/`addressU` (samplers bound through
  slot 6 `PSSetSamplers`). Not applied: blend op, `BlendFactor`/sample mask,
  stencil ref/funcs/ops/mask, fill mode, depth func, depth bias, extra
  viewports/scissor rects, and other sampler slots/address modes; draws do not
  bind a DSV/depth target. Best-effort
  mappings: `D3D10_CULL_FRONT/BACK` -> `CullMode::CounterClockwise/Clockwise`;
  unknown filter -> `Nearest`/`Bilinear` heuristic; unsupported address modes ->
  `Clamp`; unsupported topology falls back to triangle/line/point list as applicable.

## Present path

Device creation accepts the UNKNOWN (automatic) and HARDWARE selectors, a null
adapter/software-rasterizer handle, and zero creation flags; unsupported
selectors and ignored options fail with `DXGI_ERROR_UNSUPPORTED`. The swapchain
accepts one RGBA8 backbuffer, sample count 1/quality 0,
`DXGI_USAGE_RENDER_TARGET_OUTPUT`, discard swap effect, and zero swapchain
flags. `Present(0, 0)` presents the explicit backbuffer target through
`Backend::presentRenderTarget`; a legacy backend without explicit target
support is routed through target zero and its original `present()` method.
`ResizeBuffers` is supported for one buffer, the existing RGBA8 format, zero
flags, and dimensions up to 8192; it returns `DXGI_ERROR_INVALID_CALL` while
the application still holds backbuffer/view references. The backbuffer is
resized in place and its previous pixel contents are discarded.

`Present(syncInterval, DXGI_PRESENT_TEST)` for a valid interval 0-4 is a
side-effect-free capability probe. Non-test sync intervals 1-4 and other flags
are rejected with `DXGI_ERROR_UNSUPPORTED`; intervals above 4 return
`DXGI_ERROR_INVALID_CALL`. No VSync or tearing behavior is implemented.

- **Software backend:** the swapchain backbuffer has an independently allocated
  target. Present exchanges that target's pixels with the software front buffer,
  so the target remains the next writable backbuffer while the front surface
  holds the image just presented.
- **Windows native destination:** when a valid HWND is supplied in the
  platform-neutral `BackendWindowDesc`, the software backend copies the
  presented CPU image to the HWND client area with GDI. The client rectangle is
  queried at each Present and the image is scaled to fit. This is a real
  software window-output path, not GPU acceleration or a DXGI/WSI swapchain.
- **Legacy backend compatibility:** a backend implementing only the original
  implicit-target API receives target zero through the default adapter methods.
  Its CPU front surface is copied into the shim's backbuffer mirror for readback.
- **Unsupported hardware claims:** the production factory currently selects
  Software. A Vulkan discovery result does not create a rendering backend;
  no GPU, driver, hardware-present, or WSI functionality is claimed.


`OV_EXPORT const char *OV_STDCALL D3D10GetSwapChainPresentPath(void *swapChain)`
keeps its signature and reports the last present path for the swapchain
(`"backend:vulkan"`, `"software-fallback"`, `"error-no-backend"`,
`"error-backend-present"`, `"none"`, or `"error"` for a null swapchain). It no
longer returns `"hardware"`: no initialized backend in this shim can prove a
hardware GPU, WSI presentation, or driver execution.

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
- Hardware-GPU and WSI present are not implemented or verified here. The
  production factory selects Software; Vulkan discovery does not initialize a
  rendering backend, and setting `VK_ICD_FILENAMES` to SwiftShader does not
  change that. Injected-backend tests can exercise the `backend:vulkan`
  diagnostic branch, but prove routing and CPU-mirror behavior only; they do
  not validate a GPU, driver, or window system. Pixel checks that need real
  backend output are conditional and print a skip reason when unavailable.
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
- State capture/restore through `Backend::saveState`/`restoreState`: backend
  defaults survive clear/draw, viewport/scissor/cull/blend/depth/sampler
  translation reaches `restoreState`, and `PSSetSamplers` (slot 6) binds state.
- Draw/clear output pixels through backend-routed draw/clear, including separate
  offscreen RTV selection, CPU mirror updates, and software front/back exchange.
- ResizeBuffers rejection while a backbuffer/view reference or map is active,
  followed by successful release/unmap/resize and GetDesc/Map dimension checks.
- Present path selection/reporting (`D3D10GetSwapChainPresentPath`): null-pointer
  error and truthful production `software-fallback`. The `backend:vulkan`
  branch is exercised only through an injected test backend; it makes no
  hardware claim. Pixel validation is skipped with a printed reason when no
  CPU front surface is exposed.
- Injected backends (via `ov::d3d10::setBackendFactoryForTests`) prove Present
  routes to the selected backend, copies an exposed CPU mirror on both software
  and Vulkan labels, and skips the copy when no front surface is exposed.
