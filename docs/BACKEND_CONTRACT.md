# Backend contract

The backend interface in `include/ov/backend.h` keeps its original rendering
operations and adds optional capability, window, presentation, resize, and
readback contracts. Existing implementations and test doubles only need to
implement the original pure-virtual methods.

## Compatibility rules

- `initialize(const BackendDesc &)`, `present()`, and `frontSurface()` remain
  unchanged.
- The extended `initialize(desc, window, presentation)` overload defaults to
  the legacy initializer for headless use. It returns `Status::Unsupported`
  when a native window or native instance handle is supplied unless a backend
  overrides it.
- `capabilities()` defaults to an all-false, zero-limit structure.
- `resize()` and `readback()` default to `Status::Unsupported`; neither is a
  new requirement for existing backends.
- A capability must only be set when the corresponding operation is actually
  implemented. In particular, offscreen rendering does not imply native
  window presentation or a user-bindable render-target resource.

## Window and presentation descriptors

`BackendWindowDesc` carries opaque `uintptr_t` handles so the public header
does not depend on Win32, X11, Wayland, or another platform SDK. Platform code
is responsible for converting native handles at the boundary. Its width and
height describe the native client area; `BackendDesc` remains the rendering
target description. A zero native handle requests headless/offscreen setup.

`BackendPresentationConfig` provides vsync preference, a tearing preference,
and a preferred swapchain image count. A preferred image count of zero leaves
the choice to the backend. These are requests, not guarantees; a backend should
apply only options supported by its presentation implementation.

## Resize

`resize(width, height)` updates the active color target and any associated
depth storage. Non-positive dimensions are invalid. On the Software backend,
successful resize preserves resources and the currently bound render state,
updates a full-surface viewport/scissor to the new extent, and clears the new
surfaces. A failed allocation leaves the old dimensions and surfaces intact.

## Readback

`BackendReadbackDesc` requests a rectangle from the most recently presented
front surface. The rectangle uses pixel coordinates with exclusive right and
bottom edges. The destination is tightly packed, with no row padding, and
`destinationSize` must be at least:

`(rect.right - rect.left) * bytesPerPixel(format) *
(rect.bottom - rect.top)`

The destination bytes use the corresponding `Surface` pixel layout (including
BGRA byte order for `ARGB8888`). Invalid rectangles, null destinations, invalid
formats, and undersized buffers return `Status::InvalidArgument`. The Software
backend returns `Status::Unsupported` for `PAL8` output because no destination
palette is part of this contract. Readback is optional and may be synchronous
only on backends that explicitly advertise and implement it.

## Software backend capabilities

The Software backend reports offscreen rendering, a depth buffer, texture
sampling, and synchronous readback. It does not report hardware acceleration,
native window presentation, stencil, or separately bindable render targets.
It supports one sample. Its per-axis texture dimension limit is the maximum
representable positive `int`; practical allocation limits are lower and are
reported as allocation failures.
