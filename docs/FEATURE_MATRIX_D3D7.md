# D3D7 shim feature matrix

Scope: `src/d3d.cpp` D3D7 sections only. ABI source of truth:
`include/ov/compat/d3d_abi.h` plus the installed MinGW `d3d.h`, `d3dtypes.h`
and `ddraw.h` for slot order, arity, callback signatures and GUIDs. This is a
compatibility layer over `ov::Backend`, not a D3D7 driver.

## ABI audit

Slot counts and arities were checked against the MinGW headers:

| Interface | Slots | Result |
| --- | ---: | --- |
| `IDirect3D7` (`D3DObject::vtbl7`) | 8 | exact match |
| `IDirect3DDevice7` (`DeviceObject::vtbl7`) | 49 | exact match |
| `IDirect3DVertexBuffer7` (`BufferObject::vtbl7`) | 9 | exact match |
| `IDirectDrawSurface7` returned by `GetRenderTarget` | 49 | exact match |

`tests/test_d3d7.cpp` asserts every slot is non-null, checks the arity-correct
stubs at object slot 6 (`EnumZBufferFormats`) and device slots 24 (`PreLoad`)
and 43 (`Load`), and verifies the terminator slot is null. GUID values,
`D3DMATRIX`/`D3DLIGHT7`/
`D3DVIEWPORT7` sizes and field offsets, and D3D7 state/primitive numbering are
also asserted. Enumeration callbacks use the real ABI signatures:
`LPD3DENUMDEVICESCALLBACK7` returns `HRESULT(char *, char *, D3DDEVICEDESC7 *,
void *)` and `LPD3DENUMPIXELFORMATSCALLBACK` returns
`HRESULT(DDPIXELFORMAT *, void *)`; callbacks must not be invoked with a
`DDSURFACEDESC2` instead of a `DDPIXELFORMAT`.

## Backend routing and selection

Device creation calls the real `ov::createBestBackend(BackendKind *, const char
**)` from `src/backend.cpp`. Its result is adopted when it is non-null,
`available()` and `initialize(BackendDesc)` returns `Status::Ok`. All fixed-function
state, texture/buffer creation and updates, clear, draws and Present then go
through that selected `ov::Backend`. On an ICD-less host the factory selects
Software and supplies a truthful reason; D3D7 never reports a hardware backend
that was not selected by the factory.

`D3D7Backend` is a local `ov::Backend` adapter used **only** as a fallback when
the factory returns null, reports unavailable, or fails to initialize. It
renders directly into the existing `DeviceObject::target` via
`ov::Rasterizer`/`ov::Surface`, because a shared software backend owns its own
surfaces and cannot target an existing DirectDraw render target. Neither
factory symbol is redefined by this shim.

CPU-visible buffers: `Backend::frontSurface()` is the CPU mirror used by legacy
surface APIs. `EndScene` calls `Backend::present()` first; when the selected
backend exposes a non-null mirror that differs from `DeviceObject::target`, the
mirror is copied into `target` and then into any externally bound render target.
Hardware backends may return a null mirror; in that case the CPU mirror is not
authoritative and no pixels are fabricated. Software backends keep the classic
CPU-visible surface semantics.

A separate Vulkan probe (`dlopen` plus `vkEnumeratePhysicalDevices`) only
records whether a physical device was detected; the factory reason is the
authoritative fallback message. `ov::d3d7::backendInfo(void *deviceFace)`
exposes the selected kind, detection flag and reason for tests;
`ov::d3d7::vulkanDriverPresent()` reports loader presence. Tests compare the
reported kind with the real factory result and require a non-null reason for
Software selection; no `VkResult` value is hard-coded.

For test-only backend injection, `ov::d3d7::setBackendFactoryForTests` replaces
the factory for subsequently created devices. `tests/test_d3d7.cpp` uses it to
inject a fake backend and assert that `initialize`, `restoreState`,
`createBuffer`, `draw` and `present` are all called on the selected backend,
that its CPU mirror reaches the render target, and that a null factory falls
back to Software with a reason. The fake is a test double, not a hardware claim.

## Implemented

- Device/object lifecycle: `QueryInterface`, `AddRef`, `Release` with correct
  surface reference counts, `GetCaps`, `GetStats`, `GetLastError`, `GetD3D`.
- Enumeration: `EnumDevices` and `EnumTextureFormats` with the ABI callback
  signatures above; zeroed device descriptors report no caps.
- Fixed-function state: world/view/projection transforms, viewport and scissor,
  material, point/directional/parallel-point lights (up to eight), render
  states (cull, blend, depth test/write, alpha test/ref, fog colour/range,
  texture address/filter, lighting/ambient) and clip planes/status. State is
  mirrored into `BackendState` and pushed to `Backend::restoreState` on change.
- State blocks: `BeginStateBlock`, `EndStateBlock`, `CreateStateBlock`,
  `CaptureStateBlock`, `ApplyStateBlock`, `DeleteStateBlock` capture and restore
  render state, viewport/scissor, clip state, bound texture surface (with
  balanced `AddRef`/`Release`) and vertex stride. Transforms and lights remain
  at their current values after `ApplyStateBlock`.
- Textures and buffers: `SetTexture`/`GetTexture` upload ARGB8888 or RGB565
  surfaces into backend textures; vertex buffers create/update/destroy backend
  buffers via
  `Backend::createBuffer`/`updateBuffer`.
- Draws: `DrawPrimitive`, `DrawIndexedPrimitive`, `DrawPrimitiveStrided`,
  `DrawIndexedPrimitiveStrided`, `DrawPrimitiveVB` and
  `DrawIndexedPrimitiveVB` convert FVF vertices to `BackendVertex`, map D3D7
  topologies to `BackendPrimitive`, expand line/triangle strips and use
  `Backend::draw` with optional vertex-buffer handle and index list.
- Clear: `Clear` routes to `Backend::clear` with the scissor clamped to the
  render target and resets the rasterizer depth buffer when requested.
- Present: `EndScene` calls `Backend::present`, then copies the backend CPU
  mirror into `DeviceObject::target` and from there into the currently bound
  render-target surface. With no external target, the device's internal
  `IDirectDrawSurface7` face is used. No swap-chain or window-system integration
  is fabricated.

## Explicitly unsupported

Nothing below returns a fabricated result. All keep their exact vtable arity
and slot position.

| Item | Result | Notes |
| --- | --- | --- |
| D3D7 object slot 6, `EnumZBufferFormats` | `E_NOTIMPL` (arity-correct stub) | No explicit depth-format enumeration. |
| Device slot 24, `PreLoad` | `E_NOTIMPL` (arity-correct stub) | No managed texture pool. |
| Device slot 43, `Load` | `E_NOTIMPL` (arity-correct stub) | No `.ddp` loadable device binaries. |
| Spot lights (`D3DLIGHT_SPOT`) | `D3DERR_INVALIDCALL` | Point, directional and parallel-point only. |
| `ComputeSphereVisibility(nullptr, ...)` | `E_NOTIMPL` | Non-null inputs are clipped against frustum planes using the combined transform. |
| `GetInfo` ids other than 0/1 | `E_NOTIMPL` | `D3DINFO_MAXTEXTUREFORMATS` and `D3DINFO_MAXTEXTURESTAGES` are supported. |
| `IDirect3D7::EvictManagedTextures` | `E_NOTIMPL` | No managed texture pool exists in this build. |
| `ValidateDevice` | `S_OK`, `*passes = 1` | Documented synthetic value, not a hardware query. |

## Remaining limitations

- No compiled shaders, fixed-function pipeline beyond the rasterizer subset,
  stencil buffer, multiple texture stages or cube textures.
- Hardware present depends on the backend selected by `ov::createBestBackend`;
  the D3D7 shim never claims hardware on an ICD-less host. The Vulkan probe is
  diagnostic only, and the local fallback adapter's `present` is a no-op.
- No swap-chain, DXGI or window-system integration; `GetRenderTarget` exposes a
  DirectDraw-compatible surface face over the CPU target.
- No managed texture pool, priority hints or texture LOD control.
- State blocks capture the D3D7-specific state listed above; unrelated D3D8/9
  state-block slots keep their shared behaviour.
- `tests/test_d3d7.cpp` is not registered in `CMakeLists.txt` (that file is
  outside this change's ownership). It is built and run manually alongside the
  CMake/ctest suite.

## Tests

`tests/test_d3d7.cpp` checks vtable slots and arities, GUID/struct layout,
enumeration callbacks, `QueryInterface` and surface refcounts, state-block
capture/apply/capture/delete across render state, viewport and texture binding,
real draw pixels on the render target after Present, honest backend
selection against the real factory, injected-fake backend routing and the
null-factory fallback. It declares the private `ov::d3d7` introspection types
locally and defines no `ov::createBackend` or `ov::createBestBackend` symbol.
