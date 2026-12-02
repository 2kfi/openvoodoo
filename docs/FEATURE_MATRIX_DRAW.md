# DirectDraw feature matrix

Scope: `src/ddraw.cpp`, `tests/test_ddraw.cpp`, and the exports declared in
`include/ov/compat/win32_abi.h`. Slot order and arity were checked against the
Wine `ddraw.h` `DECLARE_INTERFACE_` declarations. This is a compatibility
shim over `ov::Backend`, not a DirectDraw driver.

## ABI baseline

| Interface | Slots | Arity source | Result |
| --- | ---: | --- | --- |
| `IDirectDraw` | 23 | Wine `IDirectDrawVtbl` | exact match |
| `IDirectDraw2` | 24 | Wine `IDirectDraw2Vtbl` | exact match |
| `IDirectDraw3` | 25 | Wine `IDirectDraw3Vtbl` | exact match |
| `IDirectDraw4` | 28 | Wine `IDirectDraw4Vtbl` | exact match |
| `IDirectDraw5` | 28 | `IDirectDraw4Vtbl` | no separate vtable exists |
| `IDirectDraw7` | 30 | Wine `IDirectDraw7Vtbl` | exact match |
| `IDirectDrawSurface7` | 49 | Wine `IDirectDrawSurface7Vtbl` | exact match |
| `IDirectDrawPalette` | 7 | Wine `IDirectDrawPaletteVtbl` | exact match |
| `IDirectDrawClipper` | 9 | Wine `IDirectDrawClipperVtbl` | exact match |

`ov::IID_IDirectDraw` is the DirectDraw 1 IID from Microsoft's `ddraw.h`
(`6C14DB80-A733-11CE-A5-21-00-20-AF-0B-E5-60`) and equals
`ov::abi::IID_IDirectDraw1`. DirectDraw 4 callers must use
`ov::abi::IID_IDirectDraw4` explicitly; the public symbol is the v1 IID, not
the v4 IID. `QueryInterface` and `DirectDrawCreateEx` select the face from
these exact IID values, and the test asserts the SDK literal field by field.

`tests/test_ddraw.cpp` compares every slot pointer against
`compat::stubFor(arity)`, so an accidental stub or missing implementation fails
the test. All surface versions share the 49-slot `IDirectDrawSurface7`-style
table; earlier surface IIDs return the same object and share one refcount.

Status meanings:

| Status | Meaning |
| --- | --- |
| Implemented | Real shim behavior: creates, validates, stores, blits, composites, or maintains COM identity. |
| Approximated | Assigned and useful, but fixed values, CPU-only work, or no driver/GDI operation. |
| Unsupported | Arity-correct non-null stub that returns `E_NOTIMPL`. |

## Backend routing

`createDrawObject()` chooses a backend in this order:

1. Weak `ov::ddraw::createInjectedBackend()` hook, used only by the test to
   force a mock Vulkan or mock software path.
2. Real `ov::createBestBackend()`.
3. Real `ov::createBackend(BackendKind::Software)` fallback.

In this tree the production factory selects Software. The optional Vulkan
runtime performs device discovery only; it does not create a Vulkan rendering
backend, and neither a hardware ICD nor SwiftShader via `VK_ICD_FILENAMES`
changes that selection. The mock Vulkan path is injected only by the test hook
to verify routing; it is not a production renderer. The test probes the real
factory before comparing the device description, so it stays truthful if the
backend selection changes.

The CPU `ov::Surface` mirror is authoritative for `Lock`, blits, overlays and
pixel reads. When a backend is initialized, each surface also gets a backend
texture that is refreshed from the CPU mirror. Primary-surface changes go
through `Backend::saveState`, `restoreState`, `draw`, `present`, then
`restoreState`. `GetDeviceIdentifier` reports the selected backend kind and
either `accelerated` or `software mirror`; the legacy `DDCAPS` bit set is
deliberately unchanged.

## IDirectDraw slots 0-27

These slots are assigned in all five DirectDraw vtables (1, 2, 3, 4, 7). The
1/2/3 variants use legacy descriptor and callback types.

| Slot | Method | Status | Notes |
| ---: | --- | --- | --- |
| 0 | `QueryInterface` | Implemented | All supported DirectDraw IIDs share one refcount; `ov::IID_IDirectDraw` returns the v1 face. |
| 1 | `AddRef` | Implemented | Shared software refcount. |
| 2 | `Release` | Implemented | Frees the draw object at zero. |
| 3 | `Compact` | Approximated | Prunes expired surface and DC bookkeeping; no VRAM compaction. |
| 4 | `CreateClipper` | Implemented | Creates a clipper; flags and outer are ignored. |
| 5 | `CreatePalette` | Implemented | Creates a palette with the requested entry count. |
| 6 | `CreateSurface` | Implemented | Creates version-specific surfaces, primary/back buffers, and backend textures. |
| 7 | `DuplicateSurface` | Implemented | Creates an independent offscreen surface and copies pixels, palette, color keys, private data, priority and LOD. |
| 8 | `EnumDisplayModes` | Approximated | Fixed 640x480, 800x600, 1024x768 software list; validates SDK descriptor sizes, filters width/height/bit count and reports the stored refresh rate. No monitor enumeration. |
| 9 | `EnumSurfaces` | Implemented | Enumerates live surfaces with caps filtering. |
| 10 | `FlipToGDISurface` | Approximated | Requires a primary surface, then flips in-memory primary/back contents and textures; no GDI surface exists. |
| 11 | `GetCaps` | Approximated | Fixed caps and 256 MiB VRAM; overlay count comes from live overlays. |
| 12 | `GetDisplayMode` | Implemented | Validates the SDK descriptor size and returns stored width, height, pitch, format and shim refresh rate. |
| 13 | `GetFourCCCodes` | Approximated | Reports zero FourCC codes. |
| 14 | `GetGDISurface` | Approximated | Returns the shim primary surface with a COM reference when present, `E_FAIL` otherwise; not a GDI surface. |
| 15 | `GetMonitorFrequency` | Approximated | Returns the stored shim refresh rate (default 60 Hz, set by DirectDraw 2+ `SetDisplayMode`); no monitor query. |
| 16 | `GetScanLine` | Approximated | Always 0; no real scanout. |
| 17 | `GetVerticalBlankStatus` | Approximated | Always false; no real scanout. |
| 18 | `Initialize` | Approximated | Returns `DDERR_ALREADYINITIALIZED`. |
| 19 | `RestoreDisplayMode` | Approximated | Resets stored width, height, BPP and refresh rate and reinitializes the backend; no monitor mode change. |
| 20 | `SetCooperativeLevel` | Approximated | All versions validate `DDSCL_NORMAL`/`DDSCL_EXCLUSIVE` and require an HWND for exclusive/fullscreen; stores the opaque HWND and flags in shim state only. |
| 21 | `SetDisplayMode` | Approximated | Updates software display state and reinitializes the backend; DirectDraw 1 also stores BPP. No monitor mode change. |
| 22 | `WaitForVerticalBlank` | Approximated | Validates flags; succeeds immediately because there is no scanout. |
| 23 | `GetAvailableVidMem` | Approximated | Fixed 256 MiB total and free. |
| 24 | `GetSurfaceFromDC` | Implemented | Resolves HDCs created by `GetDC`; `nullptr` returns `E_NOTIMPL` to preserve existing behavior. DirectDraw 3/4/7 only. |
| 25 | `RestoreAllSurfaces` | Approximated | No-op success; surfaces are never lost. DirectDraw 4/7 only. |
| 26 | `TestCooperativeLevel` | Approximated | Always `S_OK`. DirectDraw 4/7 only. |
| 27 | `GetDeviceIdentifier` | Implemented | Driver `opencode-ddraw`; description contains backend kind and `accelerated` or `software mirror`. DirectDraw 4/7 only. |

### DirectDraw slots added in version 7

| Slot | Method | Status | Notes |
| ---: | --- | --- | --- |
| 28 | `StartModeTest` | Unsupported | Arity-correct stub returning `E_NOTIMPL`; no mode-set validation hardware. |
| 29 | `EvaluateMode` | Unsupported | Arity-correct stub returning `E_NOTIMPL`; no mode-set validation hardware. |

## IDirectDrawSurface7 slots

| Slot | Method | Status | Notes |
| ---: | --- | --- | --- |
| 0 | `QueryInterface` | Implemented | All surface IIDs and `IID_IUnknown` share one refcount. |
| 1 | `AddRef` | Implemented | Shared software refcount. |
| 2 | `Release` | Implemented | Frees the surface at zero. |
| 3 | `AddAttachedSurface` | Implemented | Attaches an existing surface as a back buffer. |
| 4 | `AddOverlayDirtyRect` | Approximated | Validates the rectangle; overlays are recomposited as a whole. |
| 5 | `Blt` | Implemented | CPU color fill and source/destination blits with stretch, alpha and color keys. |
| 6 | `BltBatch` | Unsupported | Arity-correct stub returning `E_NOTIMPL`. |
| 7 | `BltFast` | Implemented | CPU blit with source/destination color keys and clipper. |
| 8 | `DeleteAttachedSurface` | Implemented | Detaches the back buffer. |
| 9 | `EnumAttachedSurfaces` | Implemented | Enumerates the attached back buffer. |
| 10 | `EnumOverlayZOrders` | Implemented | Enumerates visible overlays in z-order. |
| 11 | `Flip` | Implemented | Swaps primary/back surface contents and textures. |
| 12 | `GetAttachedSurface` | Implemented | Returns the back buffer/front buffer and adds a COM reference. |
| 13 | `GetBltStatus` | Approximated | Validates `DDGBS_CANBLT`/`DDGBS_ISBLTDONE`; blits are synchronous. |
| 14 | `GetCaps` | Implemented | Reports shim surface caps. |
| 15 | `GetClipper` | Implemented | Returns the attached clipper and adds a COM reference. |
| 16 | `GetColorKey` | Implemented | Blt and overlay keys. |
| 17 | `GetDC` | Implemented | Returns a fake HDC mapped to this surface. |
| 18 | `GetFlipStatus` | Approximated | Validates `DDGFS_CANFLIP`/`DDGFS_ISFLIPDONE`; flips are synchronous. |
| 19 | `GetOverlayPosition` | Implemented | Returns stored overlay position. |
| 20 | `GetPalette` | Implemented | Returns the attached palette and adds a COM reference. |
| 21 | `GetPixelFormat` | Implemented | Reports the CPU mirror format. |
| 22 | `GetSurfaceDesc` | Implemented | Fills legacy or version-2/4/7 descriptors. |
| 23 | `Initialize` | Unsupported | Arity-correct stub returning `E_NOTIMPL`; creation owns initialization. |
| 24 | `IsLost` | Approximated | Always false. |
| 25 | `Lock` | Implemented | Locks a clipped CPU rect and fills legacy or version-2/4/7 descriptors. |
| 26 | `ReleaseDC` | Implemented | Removes the fake HDC map entry. |
| 27 | `Restore` | Approximated | No-op success; surfaces are never lost. |
| 28 | `SetClipper` | Implemented | Attaches a clipper used by blits. |
| 29 | `SetColorKey` | Implemented | Stores blt and overlay color keys. |
| 30 | `SetOverlayPosition` | Implemented | Stores overlay position and clears explicit destination rect. |
| 31 | `SetPalette` | Implemented | Attaches a palette and uploads the CPU mirror. |
| 32 | `Unlock` | Implemented | Reports the locked rectangle and uploads the backend texture; pixels were written directly through `Lock`. |
| 33 | `UpdateOverlay` | Implemented | Stores overlay rects/flags and show/hide state; `DDOVERLAYFX` fields are ignored. |
| 34 | `UpdateOverlayDisplay` | Implemented | Recomposites visible overlays into the primary surface. |
| 35 | `UpdateOverlayZOrder` | Implemented | Sets a stored z value used by CPU compositing. |
| 36 | `GetDDInterface` | Implemented | Returns the owning DirectDraw object and adds a COM reference. |
| 37 | `PageLock` | Approximated | No-op success. |
| 38 | `PageUnlock` | Approximated | No-op success. |
| 39 | `SetSurfaceDesc` | Unsupported | Arity-correct stub returning `E_NOTIMPL`; surface storage is immutable after creation. |
| 40 | `SetPrivateData` | Implemented | Stores arbitrary bytes keyed by GUID. |
| 41 | `GetPrivateData` | Implemented | Returns stored bytes with size query support. |
| 42 | `FreePrivateData` | Unsupported | Arity-correct stub returning `E_NOTIMPL`; use `SetPrivateData` with zero size to clear. |
| 43 | `GetUniquenessValue` | Unsupported | Arity-correct stub returning `E_NOTIMPL`; no uniqueness tracking exists. |
| 44 | `ChangeUniquenessValue` | Unsupported | Arity-correct stub returning `E_NOTIMPL`; no uniqueness tracking exists. |
| 45 | `SetPriority` | Implemented | Stores a surface priority value. |
| 46 | `GetPriority` | Implemented | Returns the stored surface priority. |
| 47 | `SetLOD` | Unsupported | Arity-correct stub returning `E_NOTIMPL`; no mip levels. |
| 48 | `GetLOD` | Unsupported | Arity-correct stub returning `E_NOTIMPL`; no mip levels. |

## Palette and clipper slots

| Interface | Slot | Method | Status | Notes |
| --- | ---: | --- | --- | --- |
| `IDirectDrawPalette` | 0-2 | `QueryInterface`, `AddRef`, `Release` | Implemented | `IID_IUnknown` and `IID_IDirectDrawPalette` share one refcount. |
| `IDirectDrawPalette` | 3 | `GetCaps` | Unsupported | Arity-correct stub returning `E_NOTIMPL`. |
| `IDirectDrawPalette` | 4 | `GetEntries` | Implemented | Reads stored RGB entries; flags are ignored and alpha is returned as 0. |
| `IDirectDrawPalette` | 5 | `Initialize` | Unsupported | Arity-correct stub returning `E_NOTIMPL`; creation owns initialization. |
| `IDirectDrawPalette` | 6 | `SetEntries` | Implemented | Stores RGB entries; flags are ignored and alpha is forced to 255. |
| `IDirectDrawClipper` | 0-2 | `QueryInterface`, `AddRef`, `Release` | Implemented | `IID_IUnknown` and `IID_IDirectDrawClipper` share one refcount. |
| `IDirectDrawClipper` | 3 | `GetClipList` | Unsupported | Arity-correct stub returning `E_NOTIMPL`; no real region is built. |
| `IDirectDrawClipper` | 4 | `GetHWnd` | Implemented | Returns the stored HWND value. |
| `IDirectDrawClipper` | 5 | `Initialize` | Unsupported | Arity-correct stub returning `E_NOTIMPL`; creation owns initialization. |
| `IDirectDrawClipper` | 6 | `IsClipListChanged` | Unsupported | Arity-correct stub returning `E_NOTIMPL`. |
| `IDirectDrawClipper` | 7 | `SetClipList` | Unsupported | Arity-correct stub returning `E_NOTIMPL`; no GDI region parsing. |
| `IDirectDrawClipper` | 8 | `SetHWnd` | Implemented | Stores the HWND value; flags are ignored. |

## Exports

| Export | Status | Notes |
| --- | --- | --- |
| `DirectDrawCreate` | Implemented | Returns the `IDirectDraw` face. |
| `DirectDrawCreateEx` | Implemented | Validates the IID and returns the matching DirectDraw face; the public v1 IID selects the v1 face and `ov::abi::IID_IDirectDraw4` selects v4. |
| `DirectDrawCreateClipper` | Implemented | Creates a clipper object. |

## Remaining limitations

- HDCs and HWNDs are opaque token values. There is no GDI integration, real
  clip region, real scanout, or monitor mode change.
- `GetAvailableVidMem` and `Caps::vidMemTotal`/`vidMemFree` report a fixed
  256 MiB; they are not queried from the backend.
- Overlays are composited on the CPU into the primary surface before
  presentation. `DDOVERLAYFX` filter/alpha fields are ignored; override flags
  only enable the color keys previously set with `SetColorKey`.
- PAL8 surfaces keep palette indices in the CPU mirror. Backend texture
  uploads are byte-for-byte and do not convert indexed pixels; reads from
  `Lock` remain authoritative.
- Blits are synchronous, so status methods report capability but never report
  pending work.
- Every unsupported slot above keeps its exact vtable arity and returns
  `E_NOTIMPL`; none silently succeeds.

## Tests

`tests/test_ddraw.cpp` checks all vtable arities/stub positions, the SDK-literal
v1 IID and shared refcounts, injected hardware/software backend paths, the real
factory fallback, surface/blit/color-key behavior, duplicate/enumeration,
fake DC lookup, clipper and palette behavior, attached surfaces and overlay
compositing.
