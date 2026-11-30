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
| `uploadTexture`, `uploadVertices`, `uploadFvfVertices`, `uploadGrVertices`, `destroyResource` | Converts legacy inputs and tracks returned `u64` handles. Texture bytes are converted to RGBA and sent with `glTexImage2D`. |
| `setState`, `applyRasterizerState`, `applyD3DState`, `applyGlideState` | Reuses the existing mappers in `ov/input_backend.h`, then emits state commands. |
| `clear`, `draw`, `drawD3D`, `drawGlide` | Emits `glClear*` and `glBegin`/`glEnd` immediate-mode commands. |
| `present`, `readback` | `glFlush`, and `glReadPixels` into a CPU `Surface` with the row order flipped. |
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
| World/view/projection | `glMatrixMode(GL_PROJECTION)` + `glLoadMatrixf(projection)`, then model view `world * view` to match `Rasterizer::combinedTransform()` ordering. |
| Viewport / scissor | `glViewport` / `glScissor` with the Y origin flipped from framebuffer height. Zero-size rectangles mean "unset". |
| Cull mode | `GL_CULL_FACE` off, or `glCullFace(GL_BACK)` plus `glFrontFace` chosen so the culled winding matches D3D/Glide conventions. |
| Blend | `GL_BLEND` on/off and `glBlendFunc`; None/Alpha/Additive/Multiply map to `(ONE,ZERO)`, `(SRC_ALPHA,ONE_MINUS_SRC_ALPHA)`, `(ONE,ONE)`, `(DST_COLOR,ZERO)`. |
| Depth / alpha test | `glDepthFunc(GL_LESS)`, `glDepthMask`, `GL_ALPHA_TEST` with `GL_GEQUAL` and `ref/255`. |
| Fog | `glFog*` with `GL_LINEAR`; other fog modes are rejected by the shared mapper. |
| Shading | `glShadeModel(GL_FLAT)` / `GL_SMOOTH`. |
| Texture | `glGenTextures`, `glTexParameteri`, `glTexImage2D`, `glBindTexture` around a draw; one 2D texture only. |
| Vertices | `glBegin(mode)`, `glTexCoord2f`, `glColor4ub`, `glNormal3f`, `glVertex4f`, `glEnd`. D3D and Glide primitive codes go through `mapD3DPrimitive()` / `mapGlidePrimitive()`. |
| Clear / present | `glClearColor`, `glClearDepth`, `glClear(COLOR|DEPTH)`, then `glFlush`. |
| Readback | `glReadPixels(GL_RGBA, GL_UNSIGNED_BYTE)`, then CPU row flip into the caller's `Surface`. |

Unsupported examples with named reasons: `Shading::Flat` in
`LegacyRasterizerState` (legacy `shading is not representable`), D3D W-buffer and
line strips, Glide W-buffer, polygons and line strips, multi-texture, specular
FVF data, non-default material/ambient/enabled lights
(`OpenGLReason::UnsupportedState`), unknown texture handles, and any GL error code
reported by `glGetError()`.

## Limitations

* Compatibility profile only. Core profiles have no `glBegin`; the translator will
  report `GL_INVALID_OPERATION` if a core context is current.
* No context creation, no WSI, no buffer swap, no shader pipeline and no GPU
  validation. `loadSystem()` proves only that symbols exist. `present()` is a
  `glFlush()`; offscreen readback is not window presentation.
* The system loader tries `libGL.so.1` on non-Windows and `opengl32.dll` on
  Windows. It does not unload the module, so resolved pointers stay valid for the
  process lifetime. A missing library or entry point returns a reason string.
* No fixed-function lighting: a non-default material, non-black ambient or any
  enabled light returns `Status::Unsupported` rather than being ignored.
* One texture unit, RGBA/unsigned-byte textures, linear fog only. D3D stage-0
  filter/wrap is honored; additional stages are rejected by the shared mapper.
* Zero-size viewport/scissor rects are treated as unset rather than emitted.
* `readback()` requires the destination `Surface` to match the initialized framebuffer
  dimensions; the source rows are assumed to start at the lower-left.
* This is not wired into `createBestInputBackend()` or any API shim in this branch.
  It is a translation facility for a caller to opt into.

## Verification

Built against the current tree's `ov_core`; the new translation unit is compiled
directly because CMake integration is intentionally left to the owner of
`CMakeLists.txt`.

```sh
cmake -S . -B /tmp/opencode/j08/build -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/opencode/j08/build -j4
g++ -std=c++17 -Wall -Wextra -Wpedantic -UNDEBUG -Iinclude \
    src/input_opengl.cpp tests/test_input_opengl.cpp \
    /tmp/opencode/j08/build/libov_core.a -ldl -o /tmp/opencode/j08/test_opengl_gcc
/tmp/opencode/j08/test_opengl_gcc
clang++ -std=c++17 -Wall -Wextra -Wpedantic -UNDEBUG -Iinclude \
    src/input_opengl.cpp tests/test_input_opengl.cpp \
    /tmp/opencode/j08/build/libov_core.a -ldl -o /tmp/opencode/j08/test_opengl_clang
/tmp/opencode/j08/test_opengl_clang
git diff --check
```

Both binaries print `OpenGL input tests passed`. When no system GL library is
present the optional loader check prints `SKIP real OpenGL loader check: <reason>`;
when symbols resolve it prints `SKIP GPU validation: OpenGL entry points resolved,
no context created`. Neither output is evidence of rendering or GPU validation.

## Suggested CMake snippet (not applied here)

```cmake
target_sources(ov_core PRIVATE src/input_opengl.cpp)

add_executable(ov_opengl_input_tests tests/test_input_opengl.cpp)
target_link_libraries(ov_opengl_input_tests PRIVATE ov_core)
target_compile_options(ov_opengl_input_tests PRIVATE ${OV_WARNING_FLAGS} ${OV_ASSERT_FLAGS})
add_test(NAME opengl_input COMMAND ov_opengl_input_tests)
```

`ov_core` already links `${CMAKE_DL_LIBS}`; no new link dependency is needed.
