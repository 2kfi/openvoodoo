# D3D9 feature matrix

Scope: the D3D9 portions of `src/d3d.cpp`, `tests/test_d3d9.cpp`, and this matrix.
D3D7 is unchanged here; D3D8 private data is tracked in `FEATURE_MATRIX_D3D8.md`.
Slot numbers are zero-based Wine `IDirect3DDevice9` vtable slots.

## ABI and layout

- `IDirect3DDevice9` 119 slots, `IDirect3D9` 17 slots, `IDirect3DTexture9` 22
  slots, `IDirect3DSurface9` 17 slots, `IDirect3DStateBlock9` 6 slots,
  `IDirect3DQuery9` 8 slots, `IDirect3DVertexBuffer9`/`IDirect3DIndexBuffer9`
  14 slots. Arity tables and slot order audited against Wine `d3d9.h` /
  `d3d9types.h`; `tests/test_d3d9.cpp` checks the tables and GUIDs.
- GUIDs checked: `IDirect3D9`, `IDirect3DDevice9`, `IDirect3DTexture9`,
  `IDirect3DSurface9`, `IDirect3DStateBlock9`, `IDirect3DQuery9`,
  `IDirect3DVertexBuffer9`, `IDirect3DVertexDeclaration9`, `IDirect3DIndexBuffer9`,
  `IDirect3DSwapChain9`.
- `D3DVERTEXELEMENT9` is modelled as `ov::abi::D3DVertexElement9`: 8 bytes with
  `stream` 0, `offset` 2, `type` 4, `method` 5, `usage` 6 and `usageIndex` 7.
- D3D9 render-state tokens are Wine D3D9 values, not the older D3D7 constants:
  `ALPHAREF=24`, `FOGENABLE=28`, `FOGCOLOR=34`, `FOGSTART=36`, `FOGEND=37`,
  `AMBIENT=139`, `SCISSORTESTENABLE=174`.
- Slots without an explicit handler retain the shared `Vtbl` stub with the
  correct arity; they are not silently removed or reordered.

## Backend routing and fallback

- D3D9 device creation selects a backend through
  `ov::createBestBackend(BackendKind *, const char **)`. `src/d3d.cpp` declares
  that factory weak so a standalone D3D9-only build links; when
  `src/backend.cpp` is linked, its strong definition wins.
- The selected backend receives device state (`restoreState`/`saveState`),
  textures and buffers (`createTexture`/`updateTexture`,
  `createBuffer`/`updateBuffer`/`destroyResource`), clears, all four draw
  paths (`draw`), and `Present` (`present`). CPU-visible front-buffer reads use
  `Backend::frontSurface()` when available and the device's CPU target surface
  otherwise.
- `D3d9SoftwareBackend` is a local `ov::Backend` implementation used **only**
  when the factory is null or returns no usable backend. It is explicitly
  labelled `BackendKind::Software`; it never reports hardware.
- `ov::d3d::d3d9SetBackendFactoryForTests` is a test-only injection hook.
  `tests/test_d3d9.cpp` uses it for a null-factory fallback check and for an
  injected counting backend that records `createTexture`/`updateTexture`,
  `createBuffer`/`updateBuffer`, `restoreState`, `draw` and `present` calls.
  The test double reports Vulkan only to prove routing; it does not
  create a Vulkan device and no `VkResult` value appears in tests.
- `ov::d3d::d3d9LastInputReason` is a test-only hook that exposes the last
  named reason recorded by the D3D9 input mapping. A failed mapping returns
  `D3DERR_INVALIDCALL` and a reason string; the reason is cleared after a
  successful mapping/draw.
- Host/runtime status: the production factory selects the software backend
  and reports its selection/rejection reason through
  `d3d9DeviceBackendReason`. Vulkan runtime support is device discovery only;
  neither a hardware ICD nor SwiftShader (including via `VK_ICD_FILENAMES`)
  enables a Vulkan rendering path. The injected counting backend reports a
  Vulkan kind only to test routing; it does not create a Vulkan device.

## Input translation

D3D9 inputs are converted through `ov::input` in the D3D9 region of
`src/d3d.cpp`. D3D9-specific state tokens are translated to the adapter's
published token layout before `mapD3DState()` runs; unsupported or lossy
mappings return `Status::Unsupported` with a named `Reason`, and the API
returns `D3DERR_INVALIDCALL` with that reason available through
`d3d9LastInputReason`.

| Input | Adapter mapping | Named failure reason |
| --- | --- | --- |
| Render/sampler state | `mapD3DState` with D3D9 alpha-ref, fog and sampler tokens moved to adapter slots | `unknown render state`, `fog mode is not representable`, `blend factor pair is not representable`, `minification and magnification filters differ`, `invalid argument` |
| Texture/offscreen pixel format | `mapD3DFormat` | `invalid pixel format` for formats without an ARGB8888 CPU mirror |
| FVF vertex data | `mapFvfVertices` for buffers, stream sources and user-pointer draws | `invalid FVF`, `FVF has no position`, `specular color is not representable`, `multiple texture coordinates are not representable` |
| Primitive type | Non-indexed `D3DPT_LINESTRIP` is expanded to independent segments, then `mapD3DPrimitive` | `unknown primitive type`; indexed line strips still report `line strips are not representable` |
| Backend resource creation/update | `Backend::createTexture`/`updateTexture` and `createBuffer`/`updateBuffer` | `backend returned an error` |

Legacy nonzero `ZENABLE` values are canonicalized to the adapter's enabled
token; `D3DZB_USEW` (value 2) remains unsupported with a named reason.

Legacy texture-stage state (for example `D3DTSS_COLOROP` and
`D3DTSS_CONSTANT`) remains CPU-tracked for state-block capture/apply and is
not translated to backend state. That is a pre-existing behavior preserved by
`tests/test_d3d9.cpp`, not a new backend capability.

## Implemented

| Area | Slots / API | Notes |
| --- | --- | --- |
| Device lifecycle | 3-7, 16, 17 | Cooperative level, texture memory, caps/display mode, `Reset`, `Present`. |
| Textures and buffers | 23, 26, 27, 36 | `CreateTexture`, vertex/index buffer, offscreen plain surface; pixel format validated through `mapD3DFormat`, then registered with backend. Only ARGB8888-backed formats are accepted. |
| Surface copies | 30-35 | Update surface/texture, render-target and front-buffer data, stretch rect, colour fill. |
| Back-buffer view | 18 | `GetBackBuffer` returns a CPU-mirror snapshot surface; only swap chain 0, buffer 0 and D3DFMT_UNKNOWN (0) are accepted. No swap-chain or WSI behavior. |
| State | 41-69, 75, 76 | Scene, transforms, viewport, material, lights, render states, clip status, textures, texture-stage/sampler state, scissor rect. |
| State blocks | 59-61 | `CreateStateBlock` captures the full state (render/stage states, FVF, backend state, clip status, light enables, sampler states). Legacy `BeginStateBlock`/`EndStateBlock` records render/stage state only, matching the shared D3D7/8 test contract. |
| FVF and vertices | 89, 90, 100, 101, 104, 105 | FVF validation/decode through `mapFvfVertices` for `XYZ`/`XYZRHW`, normal, diffuse and one texture coordinate set; stream source and indices. Specular and multiple texture sets are rejected with named reasons. |
| Draws | 81-84 | Point list, line list, triangle list/strip/fan through `mapD3DPrimitive`; index ranges validated. Non-indexed `D3DPT_LINESTRIP` (slots 81 and 83) expands each segment pair into a line list, so the strip is drawn exactly rather than rejected; indexed line strips (82, 84) still fail with a named reason. |
| Queries | 118, query interface slots 0-7 | Type 8 (`EVENT`) returns real event serial data; `Issue` accepts flags 1 (begin) and 2 (end). Other types return `D3DERR_NOTAVAILABLE` from `GetData`. |
| Surfaced memory | texture/surface slots | `LockRect`/`UnlockRect`/`AddDirtyRect` copy CPU pixels and mark backend textures dirty. |
| Private data | texture/surface/buffer slots 4-5 | GUID-tagged CPU-side bytes; `D3DSPD_IUNKNOWN` (`0x1`) AddRefs on set and get, releasing on replacement/clear/destruction. |

Private data is shim-local metadata: not sent to the backend, not visible to hardware, and not
persisted outside the object. `GetPrivateData` returns `E_FAIL` for an absent GUID and
`E_INVALIDARG` for a null size or a buffer smaller than the stored value, reporting the needed
size in the latter case. `SetPrivateData` rejects null data with nonzero size and
`D3DSPD_IUNKNOWN` values whose size is not a pointer; null/zero-size sets clear a tag. Slot 6
(`FreePrivateData`) remains an arity-correct stub. The device interface has no private-data
slots in this header, so no device rows are affected.

Default blend is no blending (`SRCBLEND=ONE`, `DESTBLEND=ZERO`). Unset render
states (zero) are treated as those D3D9 defaults; explicit alpha/additive
blend values map to `BlendMode::Alpha`/`Additive`.

## Explicitly unsupported (no silent success)

All entries in the slot table below return `D3DERR_NOTAVAILABLE` with output
pointers cleared where applicable (slot 116 keeps the shared arity-correct
stub and returns `E_NOTIMPL`). Input-mapping failures described above return
`D3DERR_INVALIDCALL` with a named reason; out-of-range arguments on supported
methods return `D3DERR_INVALIDCALL` or `E_INVALIDARG`.

| Slots | Wine method(s) | Reason |
| --- | --- | --- |
| 19 | `GetRasterStatus` | no swap-chain raster status |
| 20 | `SetDialogBoxMode` | window integration not implemented |
| 24 | `CreateVolumeTexture` | volume textures not in `ov::Backend` |
| 25 | `CreateCubeTexture` | cube textures not in `ov::Backend` |
| 28, 29 | `CreateRenderTarget`, `CreateDepthStencilSurface` | arbitrary render targets/depth stencils not in this surface set |
| 37, 38 | `SetRenderTarget`, `GetRenderTarget` | single implicit back buffer only |
| 39 | `SetDepthStencilSurface` | no selectable depth surface |
| 55, 56 | `SetClipPlane`, `GetClipPlane` | user clip planes not translated |
| 85 | `ProcessVertices` | shader/vertex-declaration pipeline absent |
| 86-88 | `CreateVertexDeclaration`, `SetVertexDeclaration`, `GetVertexDeclaration` | no declaration support in `ov::Backend` |
| 91-99 | vertex shader create/set/get and F/I/B constants | no shader support in `ov::Backend` |
| 106-114 | pixel shader create/set/get and F/I/B constants | no shader support in `ov::Backend` |
| 115, 117 | `DrawRectPatch`, `DeletePatch` | patch tessellation not implemented |
| 116 | `DrawTriPatch` | arity-correct stub returns `E_NOTIMPL`, shared ABI contract |

Input-mapping failures return `D3DERR_INVALIDCALL`, not `D3DERR_NOTAVAILABLE`:

| Slots / input | Reason string |
| --- | --- |
| 82/84 with `D3DPT_LINESTRIP` (indexed) | `line strips are not representable` |
| 89/100 with `D3DFVF_SPECULAR` | `specular color is not representable` |
| 89/100 with more than one texture coordinate set | `multiple texture coordinates are not representable` |
| 23/36 with a format that does not map to the ARGB8888 CPU mirror | `invalid pixel format` |
| Render states with values outside the adapter's D3D set | named state, blend, fog or filter reason from `ov::input` |

Additional stubs with correct arity (no functionality): slots 9-15
(creation parameters, cursor and swap-chain access), 21-22 (gamma ramp),
40 (`GetDepthStencilSurface`), 71-74 (palette access), 77-80 (software vertex
processing and NPatch mode), 102-103 (stream source frequency).

`D3DRS_*` values outside the D3D9 set, invalid primitive types, invalid
index formats and out-of-range vertex/index references are rejected rather
than approximated; mapped input failures carry the named reason above.
