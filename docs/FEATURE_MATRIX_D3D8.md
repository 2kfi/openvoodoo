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

## Implemented surface

- ABI: `IDirect3D8`, `IDirect3DDevice8`, `IDirect3DTexture8`, `IDirect3DSurface8`, and
  `IDirect3DVertexBuffer8` vtables match the MinGW D3D8 headers, including stub arities.
- Device: cooperative level, texture memory, `GetDirect3D`, caps, display mode, creation
  parameters, reset, present, back-buffer views, raster status, gamma ramp, info, and validation.
- Resources: single-level ARGB8888/X8R8G8B8 textures, vertex buffers with FVF decoding, 16- and
  32-bit index buffers, render-target/depth/image surface views, `CopyRects`, `UpdateTexture`,
  and front-buffer copies.
- State: transforms, viewport, material, lights, clip planes, render states, texture-stage
  states, textures, streams, clip status, and shading.
- Drawing: `DrawPrimitive`, `DrawIndexedPrimitive`, `DrawPrimitiveUP`, and
  `DrawIndexedPrimitiveUP`; primitive counts are D3D8 primitive counts, not vertex counts.
- State blocks: slots 52–57 are implemented. `BeginStateBlock`/`EndStateBlock` keep legacy
  render-state-only behavior. `CreateStateBlock` captures the full state (transforms, lights,
  viewport, material, texture, stream, indices) and holds COM references while it exists.
  `CaptureStateBlock` keeps the original block's full/legacy flag; `DeleteStateBlock` releases
  captured references.

## Stubs and limits

| Slot(s) | Method | Behavior |
| --- | --- | --- |
| 5 | `ResourceManagerDiscardBytes` | stub |
| 10–13 | cursor properties/position/show and additional swap chains | stub |
| 21–22 | volume and cube textures | stub |
| 66–69 | palette entry/state calls | stub |
| 74–75 | `ProcessVertices`, `CreateVertexShader` | stub |
| 78–82 | vertex shader constants/declaration/function and delete | stub |
| 85 | `SetIndices` | stub for legacy test/vtable compatibility |
| 87–96 | pixel shaders, patches, and patch deletion | stub |

`DrawIndexedPrimitive` (slot 71) decodes and submits bound-index draws; because slot 85
(`SetIndices`) is a stub, a D3D8 caller cannot bind an index buffer, so the matrix scores it
`Approximated`. `DrawIndexedPrimitiveUP` (slot 73) takes indices directly and is fully usable.
`GetIndices` (slot 86) reports no buffer.

Other approximations:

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

`tests/test_d3d8.cpp` checks layouts, vtables and stub arities, backend/kind agreement with
`ov::createBestBackend`, software caps, resources, drawing, state blocks, and a test-only
injected fake backend. The fake verifies that resource creation, clear, state restore, draw,
and present are delegated without asserting any `VkResult` value. Tests do not define
`ov::createBackend` or `ov::createBestBackend`.
