# OpenGL input translator

`include/ov/input_opengl.h` + `src/input_opengl.cpp` are an opt-in C++ translator from
the project's existing legacy input state and vertices to explicit OpenGL
compatibility-profile commands. They do **not** implement `ov::Backend`, do not change
`createBackend()` / `createBestBackend()`, add no C ABI export and touch no vtable.
Nothing selects this path automatically; an API shim or host must construct it.

The command stream is emitted through `OpenGLFunctionTable`. A test injects a fake
table of recording functions; `OpenGLFunctionTable::loadSystem()` resolves the same
entry points with `dlopen`/`dlsym` or `LoadLibraryA`/`GetProcAddress`. There is no
GL link dependency and no bundled library.

## API

| Method | What it does |
| --- | --- |
| `initialize(width, height, format, reason)` | Validates dimensions/format and that every required entry point is present. Does not create or inspect a GL context. |
| `available()`, `unavailableReason()` | Reports "table complete and initialized" or the exact reason it is not. `ready` explicitly says no GPU/display/context was validated. |
| `uploadTexture`, `uploadVertices`, `uploadFvfVertices`, `uploadGrVertices`, `destroyResource` | Converts legacy inputs and tracks returned `u64` handles. Texture bytes are converted to RGBA and sent with `glTexImage2D` after forcing `GL_UNPACK_ALIGNMENT` to 1. |
| `setState`, `applyRasterizerState`, `applyD3DState`, `applyGlideState` | Reuses the existing mappers in `ov/input_backend.h`, then emits state commands. |
| `clear`, `draw`, `drawD3D`, `drawGlide` | Emits `glClear*` and `glBegin`/`glEnd` immediate-mode commands. |
| `present`, `readback` | `glFlush`, and `glReadPixels` into a CPU `Surface` with the row order flipped. Readback forces `GL_PACK_ALIGNMENT` to 1 first. |
| `lastReason()`, `lastError()` | Named `OpenGLReason` plus a detailed string. Legacy mapper failures keep the `ov::input::reasonName()` text. |

Every failure is a named reason; nothing is silently dropped. `Status::Unsupported`
means the input was understood but cannot be represented; `Status::NoDevice` means
the function table was incomplete or the translator was not initialized;
`Status::RuntimeError` with `OpenGLReason::GlError` means `glGetError()` reported a
code after a command sequence.

## Integration points

```cpp
#include "ov/input_opengl.h"

ov::input::OpenGLFunctionTable table =
    ov::input::OpenGLFunctionTable::loadSystem(&reason);
if (!table.complete()) {
  // reason says which library or entry point was missing; use the existing
  // software/Vulkan InputBackend path instead.
}

ov::input::OpenGLInputBackend gl(std::move(table));
if (gl.initialize(640, 480, ov::PixelFormat::ARGB8888, &reason) != ov::Status::Ok)
  return reason;
// The host must have made a compatibility-profile context current and must own
// buffer swap / WSI. This translator only issues GL commands.
```

For D3D-style shims, fill `D3DStateInput` and call `applyD3DState()`, then
`uploadFvfVertices()` / `uploadVertices()` and `drawD3D()`. For Glide shims, fill
`GlideStateInput` and call `applyGlideState()`, then `uploadGrVertices()` and
`drawGlide()`. `LegacyRasterizerState` is supported through
`applyRasterizerState()`. Indices passed to `drawD3D()` are relative to
`startVertex`, matching `InputBackend::drawD3D()`.

The test uses the other integration style:

```cpp
ov::input::OpenGLFunctionTable table;  // fill with recording C functions
table.enable = myEnable;
// ... all entries must be non-null
ov::input::OpenGLInputBackend gl(table);
```

`OpenGLFunctionTable::complete()` is the gate; `tests/test_input_opengl.cpp`
contains a full working fake table and asserts the emitted command text.

## Command mapping

| Legacy input | Emitted commands / result |
| --- | --- |
| World/view/projection | `glMatrixMode(GL_PROJECTION)` + `glLoadMatrixf(projection)`, then `glMatrixMode(GL_MODELVIEW)` + `glLoadMatrixf(view * world)`. `Mat4::multiply(a, b)` applies `b` first, so this composes world before view under GL's column-vector convention. |
| Viewport / scissor | `glViewport` / `glScissor` with the Y origin flipped from framebuffer height. Zero-size rectangles mean "unset". |
| Cull mode | `GL_CULL_FACE` off, or `glCullFace(GL_BACK)` plus `glFrontFace` chosen so the culled winding matches D3D/Glide conventions. |
| Blend | `GL_BLEND` on/off and `glBlendFunc`; None/Alpha/Additive/Multiply map to `(ONE,ZERO)`, `(SRC_ALPHA,ONE_MINUS_SRC_ALPHA)`, `(ONE,ONE)`, `(DST_COLOR,ZERO)`. |
| Depth / alpha test | `glDepthFunc(GL_LESS)`, `glDepthMask`, `GL_ALPHA_TEST` with `GL_GEQUAL` and `ref/255`. |
| Fog | `glFog*` with `GL_LINEAR`; other fog modes are rejected by the shared mapper. |
| Shading | `glShadeModel(GL_FLAT)` / `GL_SMOOTH`. |
| Texture | `glGenTextures`, `glTexParameteri`, `glPixelStorei(GL_UNPACK_ALIGNMENT, 1)`, `glTexImage2D`; `glBindTexture` + `glEnable(GL_TEXTURE_2D)` around a textured draw, then `glDisable(GL_TEXTURE_2D)` and unbind. Untextured draws emit `glDisable(GL_TEXTURE_2D)`. One 2D texture only. |
| Vertices | `glBegin(mode)`, `glTexCoord2f`, `glColor4ub`, `glNormal3f`, `glVertex4f`, `glEnd`. D3D and Glide primitive codes go through `mapD3DPrimitive()` / `mapGlidePrimitive()`. Glide `sow`/`tow` are divided by `tmuvtx[0].oow` so GL's own perspective division yields `s = sow/oow`. |
| Clear / present | `glClearColor`, `glClearDepth`, `glClear(COLOR|DEPTH)`, then `glFlush`. |
| Readback | `glPixelStorei(GL_PACK_ALIGNMENT, 1)`, `glReadPixels(GL_RGBA, GL_UNSIGNED_BYTE)`, then CPU row flip into the caller's `Surface`. |

Unsupported examples with named reasons: `Shading::Flat` in
`LegacyRasterizerState` (legacy `shading is not representable`), D3D W-buffer and
line strips, Glide W-buffer, polygons and line strips, multi-texture, specular
FVF data, non-default material/ambient/enabled lights
(`OpenGLReason::UnsupportedState`), unknown texture handles, and any GL error code
reported by `glGetError()`.

## Limitations

* Compatibility profile only. Core profiles have no `glBegin`; the translator will
  report `GL_INVALID_OPERATION` if a core context is current. No context is created,
  checked or made current, and core-profile acceptance is not verified.
* No WSI, no buffer swap, no shader pipeline and no GPU validation. `loadSystem()`
  proves only that symbols exist. `present()` is a `glFlush()`; offscreen readback is
  not window presentation.
* The system loader tries `libGL.so.1` on non-Windows and `opengl32.dll` on
  Windows. It does not unload the module, so resolved pointers stay valid for the
  process lifetime. A missing library or entry point returns a reason string.
* No fixed-function lighting: a non-default material, non-black ambient or any
  enabled light returns `Status::Unsupported` rather than being ignored.
* One texture unit, RGBA/unsigned-byte textures, linear fog only. D3D stage-0
  filter/wrap is honored; additional stages are rejected by the shared mapper.
* Zero-size viewport/scissor rects are treated as unset rather than emitted.
* Depth comparison is always `GL_LESS` and alpha test always `GL_GEQUAL`; other
  requested comparison functions are rejected or ignored by the shared mappers.
* Glide depth is `1/ooz` when `ooz > 0` (otherwise `z`); there is no W-buffer or
  z-range translation.
* Pre-transformed D3D RHW vertices are passed through as ordinary four-component
  positions; no special orthographic/divide-by-w handling is applied.
* `readback()` requires the destination `Surface` to match the initialized framebuffer
  dimensions, reads the default read buffer at `(0,0)`, and assumes a lower-left origin.
* This is not wired into `createBestInputBackend()` or any API shim in this branch.
  It is a translation facility for a caller to opt into.

## Verification

The translator and its test are built by CMake as part of `ov_core` and the
`ov_opengl_input_tests` executable (CTest name `opengl_input`).

```sh
cmake -S . -B /tmp/opencode/opengl-input-build -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/opencode/opengl-input-build -j
ctest --test-dir /tmp/opencode/opengl-input-build --output-on-failure
/tmp/opencode/opengl-input-build/ov_opengl_input_tests
```

The recording-table test asserts emitted command order and arguments against a fake
`OpenGLFunctionTable`; it prints `OpenGL input tests passed`. That proves routing,
argument conversion and ordering only, not rendering, driver acceptance or a GPU.
When a system GL library is present the optional loader check prints
`SKIP real OpenGL loader check: <reason>`; when symbols resolve it prints
`SKIP GPU validation: OpenGL entry points resolved, no context created`. Neither
output is evidence of rendering or GPU validation.
