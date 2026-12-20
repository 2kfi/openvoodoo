# Backend contract

The backend interface in `include/ov/backend.h` keeps its original rendering
operations and adds optional capability, window, presentation, resize, and
readback contracts. Existing implementations and test doubles only need to
implement the original pure-virtual methods.

## Compatibility rules

- initialize(), present(), and frontSurface() retain their original signatures.
- The extended initialize(desc, window, presentation) overload defaults to
  the legacy initializer for headless use. It returns Status::Unsupported
  when a native window or native instance handle is supplied unless a backend
  overrides it.
- capabilities() defaults to an all-false, zero-limit structure.
- resize(), readback(), and the explicit render-target methods default to
  Status::Unsupported where they cannot be mapped to the original implicit
  target. Existing backend implementations therefore remain source-compatible,
  but a shim must not pretend an unsupported nonzero target was rendered.
- Capabilities must only be set when the corresponding operation is actually
  implemented. Offscreen rendering does not imply native window presentation;
  render targets and presentation destinations are separate capabilities.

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

## Explicit render targets

createRenderTarget allocates an independently addressable color target and
returns a backend-owned, nonzero handle. Handles are backend-local and must not
be mixed across devices. renderTargetSurface returns a CPU surface only when
that backend exposes one. clearRenderTarget, drawRenderTarget, and
presentRenderTarget identify the target explicitly; target zero is reserved
for compatibility with the original implicit-target methods.

drawRenderTargets is an optional multi-target operation. The default
implementation accepts exactly one target. A backend without distinct shader
outputs must return Status::Unsupported for multiple targets rather than
replicating one output to every bound surface.

resizeRenderTarget replaces a target's backing storage while preserving its
handle. Any previously returned Surface pointer or pixel pointer must be
reacquired after resize. Destroying a target invalidates its handle; later
operations on that handle must fail. The owner is responsible for destroying
targets before the backend is destroyed.

## Resize

resize(width, height) updates the legacy implicit target and its associated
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

## Software backend capabilities and native presentation

The Software backend reports offscreen rendering, a depth buffer, texture
sampling, independently bindable color render targets, and synchronous readback.
It does not report hardware acceleration or stencil, and supports one sample.

On Windows builds, it also reports native window presentation. When a valid
native HWND is supplied through BackendWindowDesc, present() and
presentRenderTarget() copy the CPU-rendered image to the current client area
using GDI (StretchDIBits/GdiFlush). The client rectangle is queried for each
presentation, so the image is scaled to the current client area. This is CPU
presentation, not GPU acceleration, a DXGI swapchain, WSI, or VSync. An invalid
or unavailable destination is reported as a backend error. Non-Windows builds
do not advertise this native-window path.

Its per-axis texture dimension limit is the maximum representable positive int;
practical allocation limits are lower and are reported as allocation failures.
