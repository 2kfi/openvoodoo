# Input backend adapter

`include/ov/input_backend.h` + `src/input_backend.cpp` translate legacy API state into
`ov::Backend` calls. DDraw, D3D7/8/9 and Glide workers can use it without touching
`include/ov/backend.h` or any backend implementation.

It owns no global state except the backend and resource handles handed to it. Every
mapping is explicit: unsupported input returns `Status::Unsupported` and a named
reason through the optional `Reason *` / `const char **` out-parameter or
`InputBackend::lastError()`. Nothing is silently dropped.

## Build and test

```sh
cmake -S . -B build && cmake --build build -j4
g++ -std=c++17 -Iinclude src/input_backend.cpp tests/test_input_backend.cpp \
    build/libov_core.a -o /tmp/opencode/test_input_backend
/tmp/opencode/test_input_backend
```

Clang uses the same command with `clang++`. The factory wrappers
`createBestInputBackend()` / `createSoftwareInputBackend()` are inline; callers that
use them must link the translation unit providing `ov::createBackend()` and
`ov::createBestBackend()`. That implementation is in `src/backend.cpp` and is
linked into `ov_core`; `tests/test_input_backend.cpp` is registered as
`ov_input_tests` (ctest name `input`). The tests still inject a fake
`ov::Backend` and never reference the factories.

## Software selection and reported reason

```cpp
ov::BackendKind selected = ov::BackendKind::Software;
const char *reason = nullptr;
auto input = ov::input::createBestInputBackend(&selected, &reason);
if (!input) {
  // reason comes straight from createBestBackend(); it reports the removed path.
}
```

`createBestInputBackend()` forwards `selected` and `reason` unchanged.
`createBestBackend()` always selects Software and reports why the removed path
is unavailable through `reason`. `InputBackend::pathName()` returns `"software"`
for that backend; the `"hardware:vulkan"` label appears only for an injected
Vulkan-kind test backend, not a selectable runtime backend. `readback()` returns
`Status::Unsupported` with reason `"backend has no CPU front-surface mirror"` on
backends without a CPU mirror.

The fallback that *renders* is opt-in and never chosen by `draw()`, `drawD3D()` or
`drawGlide()`:

```cpp
ov::Surface cpu(640, 480, ov::PixelFormat::ARGB8888);
ov::BackendState state; // fill from captureState() or a mapping function
ov::input::drawSoftwareFallback(state, ov::Shading::Gouraud, &textureSurface,
                                ov::BackendPrimitive::TriangleList, vertices, count,
                                &cpu, &reason);
```

It uses `ov::Rasterizer` into a CPU `ov::Surface`. Only `PointList`, `LineList` and
`TriangleList` are supported there; strips, fans and polygons return
`Reason::FallbackPrimitiveNotRepresentable`. `mapBackendStateToRasterizer()` applies
the inverse state mapping and requires a CPU `Surface *` whenever `state.texture`
is non-zero, because a backend texture handle cannot be dereferenced by the
rasterizer.

## Usage example (D3D-style device)

```cpp
#include "ov/input_backend.h"

ov::BackendKind selected;
const char *reason = nullptr;
auto input = ov::input::createBestInputBackend(&selected, &reason);
if (!input || input->initialize(640, 480, ov::PixelFormat::ARGB8888, &reason) != ov::Status::Ok)
  return reason;

ov::Surface surface(2, 2, ov::PixelFormat::ARGB8888); // or PAL8/RGB565/etc.
surface.set(0, 0, {255, 0, 0, 255});
ov::u64 texture = 0;
if (input->createTexture(surface, &texture, &reason) != ov::Status::Ok)
  return reason;

// Transform an FVF buffer; XYZ/XYZRHW, NORMAL, DIFFUSE and one TEX coordinate set.
ov::u64 vertices = 0;
if (input->uploadFvfVertices(raw, bytes, stride, fvf, &vertices, &reason) != ov::Status::Ok)
  return reason;

ov::input::D3DStateInput state;                 // render[512], textureStage[8][33],
state.base.viewport = {0, 0, 640, 480};         // textures[8], base state
state.render[ov::input::d3d::RsZEnable] = 1;
state.render[ov::input::d3d::RsSrcBlend] = ov::input::d3d::BlendSrcAlpha;
state.render[ov::input::d3d::RsDestBlend] = ov::input::d3d::BlendInvSrcAlpha;
state.render[ov::input::d3d::RsAlphaBlendEnable] = 1;
state.textures[0] = texture;
if (input->applyD3DState(state, &reason) != ov::Status::Ok)
  return reason;

input->clear({0, 0, 0, 255}, 1.0f, &reason);
input->drawD3D(ov::input::d3d::TriangleList, vertices, 0, 3, nullptr, 0, &reason);
input->present(&reason);
```

## Mapping table

| Input | Backend |
| --- | --- |
| `Surface` of any `PixelFormat` | `createTexture(w, h, ARGB8888, BGRA bytes)`; `convertSurfaceToArgb()` does the conversion (PAL8 uses the surface palette). |
| ARGB8888 bytes / CPU front surface | `Surface` via `convertArgbToSurface()` / `readback()` (PAL8 uses nearest palette entry). |
| `Vertex`, FVF stream, `GrVertex` | `BackendVertex`; FVF stride and component order follow the D3D layout, GrVertex converts pixel coordinates to NDC and `ooz`/`oow` to `z`/`w`. |
| `LegacyRasterizerState` | every `BackendState` field; `Shading::Flat` is unsupported. |
| `D3DStateInput` | base state plus D3D render states, blend pairs, fog, stage-0 filter/wrap and texture handle; `textureStage` has 33 slots so `D3DTSS_CONSTANT` is representable. |
| `GlideStateInput` | cull, depth, alpha test, fog, blend, filter, wrap, color mask and texture handle. |
| D3D / Glide primitive codes | `BackendPrimitive`; `LineStrip` and `GR_POLYGON` are unsupported here (the D3D9 shim expands non-indexed line strips into line lists before calling this adapter). |
| `StateSnapshot` | `Backend::saveState()/restoreState()` plus the adapter's shading mode. |

`Rasterizer` exposes getters for transforms, viewport and texture only.
`captureFromRasterizer()` fills those; the API shim must keep the remaining tracked
state in `LegacyRasterizerState` and pass it in. Resource handles created by this
adapter are tracked: destroyed handles, zero handles and out-of-range draws return
`Status::InvalidArgument` with `Reason::InvalidHandle` / `InvalidArgument`.

## Status

| Area | Status | Notes |
| --- | --- | --- |
| D3D format/primitive mapping | Implemented | `mapD3DFormat`/`mapD3DPrimitive` map published D3D values; `LineStrip`/unknown return `Unsupported` with reason. |
| D3D blend pair mapping | Implemented | `mapD3DBlendPair` accepts representable published `D3DBLEND_*` pairs, including `ONE,ZERO` and `ZERO,ZERO` as `None`; unknown pairs return `BlendNotRepresentable`. |
| D3D state mapping | Implemented (strict) | `mapD3DState` maps published D3D render/stage-0 states; unknown non-zero render/stage states, W-buffer, unsupported fog/filter/texture-stage modes return `Unsupported`/`InvalidArgument` with reason. D3D8/D3D9 sync keeps a transient unrepresentable blend pair in a backend no-blend state instead of failing `SetRenderState`; raw D3D state is preserved. |
| D3D7/8/9 cull/blend ABI values | Implemented | D3D7/8/9 CPU-mirror and D3D8/D3D9 backend sync use published `D3DCULL_*` and `D3DBLEND_*` values. The tokens are declared in `include/ov/compat/d3d_abi.h`, mirrored in `ov::input::d3d`, and checked by `static_assert` in `src/input_backend.cpp`. Legacy 0 is treated as unset/default where safe. |
| FVF/GrVertex conversion | Implemented (bounded) | Validates stride/FVF/bytes; rejects specular, multi-tex coords, and invalid FVF layouts. |
| Resource handle validation | Implemented | Tracked texture/buffer handles are required; zero, destroyed, or untracked handles return `InvalidArgument`/`InvalidHandle`. `setState`/apply paths reject untracked non-zero texture handles. |
| Draw bounds validation | Implemented | `draw`/`drawD3D`/`drawGlide` validate buffer handle, vertex range, index pointer/count, and index bounds against the selected range. |
| State capture/restore | Implemented | `captureState`/`restoreState` use backend save/restore and preserve adapter shading mode. |
| Viewport/scissor | Approximated | Passed through as `BackendState` rects; D3D9 scissor enable is applied by the D3D9 shim before backend sync. No D3D clip-plane/scissor-rect semantic emulation in the adapter itself. |
| Flat shading / line strip / polygon / multi-texture / W-buffer / color mask | Unsupported | Returned as explicit `Unsupported` reasons; no silent approximation. |
| Software fallback | Approximated | `drawSoftwareFallback` renders point/line/triangle lists through CPU `Rasterizer`; strips/fans/polygons are unsupported. |

## Known integration gaps

* The backend factory implementation (`createBackend`/`createBestBackend`) lives
  in `src/backend.cpp`. Factory wrappers are header-inline so this adapter also
  compiles and tests standalone; linked callers get the implementation from
  `ov_core`.
* CMake integration is present: `src/input_backend.cpp` is part of `ov_core` and
  `tests/test_input_backend.cpp` is registered as `ov_input_tests` (ctest name
  `input`). The manual commands above remain available.
* D3D7 has its own in-tree backend path in `src/d3d.cpp`; D3D8/D3D9 use `ov::input`
  mapping helpers for backend state/primitive translation. Any remaining D3D
  render-state, stage-state, or draw-path not mapped here is unsupported and must
  be reported explicitly, not approximated.
