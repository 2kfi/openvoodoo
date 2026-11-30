# D3D8 shim feature matrix

## Backend selection

- Device creation calls `ov::createBestBackend()` through a weak reference. The selected
  backend owns textures, buffers, state, clear/draw, and present; `kind()`, `available()`,
  and `unavailableReason()` report that backend, not a hard-coded device type.
- If the factory symbol is absent, returns no backend, returns a backend whose kind does not
  match the reported kind or is unavailable, or whose `initialize()` fails, D3D8 falls back to
  its own software rasterizer path. The fallback is explicit and is never labelled HAL.
- A CPU rasterizer mirror is kept for legacy surface reads. `frontSurface()` returns that CPU
  mirror even when the factory backend has no CPU-visible front surface. Buffer bytes remain
  CPU-visible through `Lock`/`Unlock` and the D3D8 desc queries.
- `D3DDEVTYPE_HAL` and `D3DDEVTYPE_REF` both request the same factory-selected backend. On an
  ICD-less host the factory returns Software with a reason; `GetDeviceCaps` still zeroes its
  output so no hardware capability is advertised to the application.

## Input-backend translation

- Primitives, render/texture-stage state and FVF vertex layouts go through
  `ov::input::mapD3DPrimitive`, `mapD3DState` and `mapFvfVertices`. Each rejected mapping
  records a named `Reason`; no mapping falls through as a silent success.
- The shim's internal cull (`1/2`) and blend (`2/1` alpha, `1/1` additive, `0/0` none)
  shortcuts are converted to the published D3D values the adapter expects. Other legacy
  blend pairs, and mixed shim/D3D8 pairs while both factors are being set, are approximated
  as Multiply to match the CPU rasterizer mirror.
- `D3DZB_USEW` (`ZENABLE = 2`) returns `Reason::DepthFormatNotRepresentable` and
  `D3DERR_INVALIDCALL`; other nonzero `ZENABLE` values count as enabled because the mirror
  has no alternate depth format. Fog is forced to linear because the mirror has no
  exponential fog, and flat shading stays CPU-only.
- `D3DPT_LINESTRIP` returns `Reason::LineStripNotRepresentable`; specular FVF components
  return `Reason::SpecularNotRepresentable`. Both return `D3DERR_INVALIDCALL` from the
  affected draw call.
- Vertex and index buffers are decoded through the adapter. Indices are expanded before
  forwarding to `Backend::draw`, so the backend receives a vertex array rather than an
  index-buffer handle. This is a routing approximation, not hardware index-buffer use.

## Implemented surface

- ABI: `IDirect3D8`, `IDirect3DDevice8`, `IDirect3DTexture8`, `IDirect3DSurface8`, and
  `IDirect3DVertexBuffer8` vtables match the MinGW-w64 D3D8 headers, including stub arities.
  No authoritative Microsoft `d3d8.h` was found in the checked sources; these rows are
  MinGW-w64-derived and exact ABI parity is UNVERIFIED, not claimed.
- Device: cooperative level, texture memory, `GetDirect3D`, caps, display mode, creation
  parameters, reset, present, back-buffer views, raster status, gamma ramp, info, validation,
  and index-buffer binding with a base vertex index.
- Adapter/device queries: object slots 5, 6, 7, 11, 12, and 14 answer from the shim's fixed
  software configuration. They do not query a driver, GPU, monitor, WSI, or display server.
  `GetAdapterMonitor` always returns `nullptr` (no monitor handle exists in this build).
- Resources: single-level ARGB8888/X8R8G8B8 textures, vertex buffers with FVF decoding, 16- and
  32-bit index buffers, render-target/depth/image surface views, `CopyRects`, `UpdateTexture`,
  and front-buffer copies.
- Private data: texture, texture-surface, and vertex-buffer slots 4/5 store GUID-tagged bytes in
  the shim. `D3DSPD_IUNKNOWN` (`0x1`) keeps an AddRef'd interface pointer; `GetPrivateData`
  AddRefs again for the caller, and replacement, clear, or destruction releases the stored
  reference. Slot 6 (`FreePrivateData`) stays an arity-correct stub; use a null/zero-size set
  to clear a tag. The device interface has no private-data slots in this header, so no device
  rows are affected.
- State: transforms, viewport, material, lights, clip planes, render states, texture-stage
  states, textures, streams, bound indices and index format, clip status, and shading.
- Drawing: `DrawPrimitive`, `DrawIndexedPrimitive`, `DrawPrimitiveUP`, and
  `DrawIndexedPrimitiveUP`; primitive counts are D3D8 primitive counts, not vertex counts.
- State blocks: slots 52–57 are implemented. `BeginStateBlock`/`EndStateBlock` keep legacy
  render-state-only behavior. `CreateStateBlock` captures the full state (transforms, lights,
  viewport, material, texture, stream, indices, index format) and holds COM references while it
  exists.
  `CaptureStateBlock` keeps the original block's full/legacy flag; `DeleteStateBlock` releases
  captured references.

## Software query answers

| Slot(s) | Method | Answer |
| --- | --- | --- |
| 5 | `GetAdapterIdentifier` | Adapter 0 only. Driver string `OpenVoodoo software rasterizer`, description `OpenVoodoo D3D8 software adapter`; the full 1072-byte x86_64 structure is zeroed first, so driver version, vendor/device/subsys/revision, `DeviceIdentifier`, `WHQLLevel`, and tail padding are zero. `D3DENUM_NO_WHQL_LEVEL` is accepted and has no effect; unknown flags are rejected. No hardware or driver version is claimed. |
| 6 | `GetAdapterModeCount` | 1 for adapter 0, 0 otherwise. D3D8 takes no format argument; the fixed CPU mode list is `D3DFMT_A8R8G8B8` only, not a monitor mode list. |
| 7 | `EnumAdapterModes` | Enumerates exactly one mode in this order: 640x480, 60 Hz, `D3DFMT_A8R8G8B8`. D3D8 takes no format argument; other adapters or mode indices are rejected. The mode is not set on any display. |
| 11 | `CheckDeviceMultiSampleType` | `S_OK` with no output for adapter 0, `D3DDEVTYPE_HAL`/`D3DDEVTYPE_REF`, `D3DFMT_A8R8G8B8`/`D3DFMT_X8R8G8B8`, and `D3DMULTISAMPLE_NONE`. Other formats or multisample types return `D3DERR_NOTAVAILABLE`. The windowed flag is ignored because there is no WSI. |
| 12 | `CheckDepthStencilMatch` | `D3DERR_NOTAVAILABLE` for any depth-stencil format. The rasterizer's internal depth test is not a selectable D3D depth-stencil format, and no stencil format is implemented. |
| 14 | `GetAdapterMonitor` | `nullptr` for every adapter: no monitor handle, WSI, or hardware display is available. |

Null identifier/mode output pointers return `E_INVALIDARG`. Unknown adapter, device type,
flags, or mode index return `D3DERR_INVALIDCALL`. `CheckDeviceMultiSampleType` returns
`D3DERR_NOTAVAILABLE` for an unsupported format or multisample type, and
`CheckDepthStencilMatch` returns `D3DERR_NOTAVAILABLE` for every depth-stencil format. The
identifier's version/identity fields and tail padding are zero on success. These are truthful
answers about the software shim, not emulated HAL capabilities.

## Stubs and limits

| Slot(s) | Method | Behavior |
| --- | --- | --- |
| 5 | `ResourceManagerDiscardBytes` | stub |
| 10–13 | cursor properties/position/show and additional swap chains | stub |
| 21–22 | volume and cube textures | stub |
| 66–69 | palette entry/state calls | stub |
| 74–75 | `ProcessVertices`, `CreateVertexShader` | stub |
| 78–82 | vertex shader constants/declaration/function and delete | stub |
| 87–96 | pixel shaders, patches, and patch deletion | stub |

`SetIndices` (slot 85) validates a D3D8 16- or 32-bit index buffer, stores it with its index
format and base vertex index, and clears the binding and format for a null buffer. Non-index or
non-D3D8 buffer faces return `D3DERR_INVALIDCALL`. `DrawIndexedPrimitive` (slot 71) decodes and
submits draws from that binding; `GetIndices` (slot 86) returns the bound buffer and base vertex
index. `DrawIndexedPrimitiveUP` (slot 73) takes indices directly. These are software draw paths;
no hardware parity is claimed.

Other approximations:

- Private data is CPU-side shim metadata only: it is not sent to the backend, shared with
  hardware, or persisted outside the object. Absent GUIDs return `E_FAIL`; a null size,
  null data with nonzero size, a short output buffer, and a `D3DSPD_IUNKNOWN` size that is not
  a pointer return `E_INVALIDARG`.
- `d3d_abi.h` keeps the D3D7 value `D3DRS_ALPHAREF = 16`. D3D8 calls use real D3D8 values via
  local constants (`ALPHAREF = 24`, etc.); the ABI header and layout assertions are unchanged.
- `SetVertexShader` treats its handle as an FVF bitmask and `GetVertexShader` returns that
  bitmask. There is no shader bytecode, vertex shader constant store, or pixel shader support.
- Textures support only one mip level. Multi-level creation returns `D3DERR_NOTAVAILABLE`;
  non-ARGB8888/X8R8G8B8 formats are rejected. Index buffers accept only `D3DFMT_INDEX16` and
  `D3DFMT_INDEX32`.
- Gamma ramp values are stored and returned verbatim; ramp flags and hardware gamma are ignored.
- Rasterization is the shared software rasterizer mirror: fixed-function transforms, culling,
  blending, fog, alpha test, depth test/write, and up to eight lights are mapped onto it. No
  multisample, stencil, hardware light, or hardware capability state is synthesized.
- Render-target, depth-stencil, and image surface creation return CPU surface views over the
  mirror; `SetRenderTarget` does not create a new device target.

## Verification

`tests/test_d3d8.cpp` checks layouts, vtables and stub arities, adapter identifier bytes, the
fixed mode-list count/order and rejected mode indices, multisample/depth-stencil answers,
no-monitor returns, backend/kind agreement with
`ov::createBestBackend`, software caps, resources, bound-index drawing, index-buffer binding/clearing and rejection of non-index
buffers, state blocks, private data (binary
round trip, interface refcounts, absent-GUID and size errors, replacement/clear), and a
test-only injected fake backend. The fake verifies texture and buffer creation, byte-exact
vertex/index upload on `Unlock`, clear, translated cull/blend state restore, FVF and
vertex-buffer/index draws, present, and named unsupported paths for line strips, specular
FVF and `D3DZB_USEW`. No `VkResult` value is asserted. Tests prove routing and state
translation only: no hardware capability, ICD behavior, or window presentation is validated.
Tests do not define `ov::createBackend` or `ov::createBestBackend`.
