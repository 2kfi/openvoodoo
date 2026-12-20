# Feature Matrix
This matrix is a source-and-ABI inventory of the clean-room compatibility layer in this tree. It records what the tree actually implements, not parity with dgVoodoo2. Every vtable slot assigned by the source and every declared creation/Glide/C ABI/Rust entry point has one row. All shims are merged: DirectDraw `5b76d01`, D3D7 `3ebfc14`/`e6458d5`, D3D8 `c3d09e8`, D3D9 `6266573`, plus D3D10/11/12, Glide and the app corpus. The earlier Vulkan renderer prototype merged at `ae0236e` has been retired. The separate optional runtime added later performs physical-device discovery only; it does not provide rendering or presentation. Rows were carried through those merges; placeholder getters and fixed-value methods were re-scored in this docs-only pass. Evidence entries such as `src/ddraw.cpp:209` `drawQuery` are approximate historical pointers from earlier snapshots, not exact or reproducible line numbers; use the function names and status notes, and check the current source before relying on a line.
Status meanings:
| Status | Meaning |
| --- | --- |
| Implemented | Source assigns a function that performs real shim work (create, store, validate, draw, blit, map or COM identity). |
| Approximated | A function is assigned, but behavior is software-only, fixed, zeroed, pass-through or a no-op success. |
| Unsupported | Arity-correct stub or explicit E_NOTIMPL; no useful behavior is provided. |
| Hardware-only | Unimplemented behavior whose correct semantics require GPU/driver/WSI (adapter, residency, fence, shared handle, query timing, frame statistics, scanout). The source still uses a stub or zero placeholder; this is a gap, not an implementation. CPU-side objects that only mimic such behavior are `Approximated` or `Implemented` with an explicit CPU-only note. |

Method names and slot order come from the installed MinGW-w64 headers (`ddraw.h`, `d3d.h`, `d3d8.h`, `d3d9.h`, `d3d10.h`, `d3d11.h`, `d3d12.h`, `dxgi.h`, `d3d12sdklayers.h`). D3D8 is UNVERIFIED: no authoritative Microsoft `d3d8.h` was found in the checked sources, so its rows are MinGW-w64-derived and exact-ABI parity is not claimed. Source vtable setters in `src/*.cpp` define which slots are assigned; all other slots use the arity-correct stubs in `include/ov/compat/com_stubs.h` or the D3D10 typed stubs in `src/d3d10.cpp`.
No dgVoodoo2 equivalence is claimed. Binary layout, method order and arity were cross-checked against local headers; runtime behavior is a simplified software shim.
## Counts
| API / area | Vtable slots | Export/wrapper rows | Total rows | Implemented | Approximated | Unsupported | Hardware-only |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| DirectDraw | 195 | 3 | 198 | 82 | 97 | 19 | 0 |
| Direct3D 7 | 66 | 1 | 67 | 43 | 16 | 8 | 0 |
| Direct3D 8 | 157 | 1 | 158 | 91 | 34 | 33 | 0 |
| Direct3D 9 | 189 | 1 | 190 | 84 | 23 | 83 | 0 |
| Direct3D 10 | 201 | 2 | 203 | 98 | 27 | 74 | 4 |
| Direct3D 11 | 289 | 2 | 291 | 134 | 34 | 119 | 4 |
| Direct3D 12 | 207 | 2 | 209 | 88 | 19 | 81 | 21 |
| Glide | 0 | 62 | 62 | 26 | 33 | 3 | 0 |
| C ABI | 0 | 29 | 29 | 29 | 0 | 0 | 0 |
| Rust wrapper | 0 | 30 | 30 | 30 | 0 | 0 | 0 |
| **Total** | **1304** | **133** | **1437** | **705** | **283** | **420** | **29** |
## DirectDraw — merged
DirectDraw landed at `5b76d01`; the CPU-side draw shim methods from `7e28ea3` are reflected below, with notes from `docs/FEATURE_MATRIX_DRAW.md`. Evidence line numbers are approximate historical pointers.
DirectDraw 1/2/3/4/7 use separate object vtables with version-correct arities. There is no distinct DirectDraw5 IID or vtable in the installed headers or local ABI: callers use the 28-slot IDirectDraw4 table, so the IDirectDraw4 rows above are the DDraw5 surface as well. The shim exposes one 49-slot IDirectDrawSurface7-style surface table for all surface versions; separate DDraw1-4 surface and palette interfaces are not provided. DDraw5 needs no separate rows because no separate vtable exists in source.
### IDirectDraw (v1)
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| DirectDraw 1 | 0 | `QueryInterface` | Implemented | `src/ddraw.cpp:209` `drawQuery` | COM identity; supported IIDs share one refcount |
| DirectDraw 1 | 1 | `AddRef` | Implemented | `src/ddraw.cpp:206` `drawAddRef` | Shared software refcount |
| DirectDraw 1 | 2 | `Release` | Implemented | `src/ddraw.cpp:231` `drawRelease` | Shared software refcount |
| DirectDraw 1 | 3 | `Compact` | Approximated | `src/ddraw.cpp:1509` `drawCompact1` | Prunes expired surface and DC bookkeeping; no VRAM compaction |
| DirectDraw 1 | 4 | `CreateClipper` | Implemented | `src/ddraw.cpp:359` `drawCreateClipper` | Creates a clipper object; flags/outer ignored |
| DirectDraw 1 | 5 | `CreatePalette` | Implemented | `src/ddraw.cpp:342` `drawCreatePalette` | Creates a palette; flags/outer ignored |
| DirectDraw 1 | 6 | `CreateSurface` | Implemented | `src/ddraw.cpp:239` `drawCreateSurface` | Creates a software surface from version-specific desc |
| DirectDraw 1 | 7 | `DuplicateSurface` | Implemented | `src/ddraw.cpp:631` `drawDuplicateSurface` | Copies pixels, palette, color keys, private data, priority and LOD into a new surface |
| DirectDraw 1 | 8 | `EnumDisplayModes` | Approximated | `src/ddraw.cpp:1526` `drawEnumDisplayModes1` | Fixed 640x480/800x600/1024x768 list; validates descriptor size, filters width/height/bpp, no monitor enumeration |
| DirectDraw 1 | 9 | `EnumSurfaces` | Implemented | `src/ddraw.cpp:1719` `drawEnumSurfaces1` | Enumerates tracked surfaces; validates the filter and applies MATCH/NOMATCH caps; CANBECREATED reports none |
| DirectDraw 1 | 10 | `FlipToGDISurface` | Approximated | `src/ddraw.cpp:1668` `drawFlipToGDISurface1` | Requires a primary surface, flips in-memory primary/back contents; no GDI surface |
| DirectDraw 1 | 11 | `GetCaps` | Approximated | `src/ddraw.cpp:830` `drawGetCaps1` | Fixed driver/HEL capability bits only |
| DirectDraw 1 | 12 | `GetDisplayMode` | Implemented | `src/ddraw.cpp:1591` `drawGetDisplayMode1` | Validates SDK descriptor size and returns stored width, height, pitch and pixel format; DDraw1-3 descriptors have no refresh-rate field |
| DirectDraw 1 | 13 | `GetFourCCCodes` | Approximated | `src/ddraw.cpp:1706` `drawGetFourCCCodes1` | Validates count and reports zero FourCC codes |
| DirectDraw 1 | 14 | `GetGDISurface` | Approximated | `src/ddraw.cpp:1608` `drawGetGDISurface1` | Returns the shim primary with a COM reference when present, E_FAIL otherwise |
| DirectDraw 1 | 15 | `GetMonitorFrequency` | Approximated | `src/ddraw.cpp:1620` `drawGetMonitorFrequency1` | Returns the stored shim refresh rate (default 60 Hz); no monitor query |
| DirectDraw 1 | 16 | `GetScanLine` | Approximated | `src/ddraw.cpp:1627` `drawGetScanLine1` | Always 0; no real scanout |
| DirectDraw 1 | 17 | `GetVerticalBlankStatus` | Approximated | `src/ddraw.cpp:1634` `drawGetVerticalBlankStatus1` | Always false; no real scanout |
| DirectDraw 1 | 18 | `Initialize` | Approximated | `src/ddraw.cpp:1641` `drawInitialize1` | Always reports DDERR_ALREADYINITIALIZED |
| DirectDraw 1 | 19 | `RestoreDisplayMode` | Approximated | `src/ddraw.cpp:1643` `drawRestoreDisplayMode1` | Resets stored mode and reinitializes the backend; no monitor mode change |
| DirectDraw 1 | 20 | `SetCooperativeLevel` | Approximated | `src/ddraw.cpp:1650` `drawSetCooperativeLevel1` | All versions validate DDSCL flags and require an HWND for exclusive/fullscreen; shim state only |
| DirectDraw 1 | 21 | `SetDisplayMode` | Approximated | `src/ddraw.cpp:291` `drawSetDisplayMode1` | Software display state only; no mode change on hardware |
| DirectDraw 1 | 22 | `WaitForVerticalBlank` | Approximated | `src/ddraw.cpp:1657` `drawWaitForVerticalBlank1` | Validates flags; succeeds immediately because there is no scanout |
### IDirectDraw2
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| DirectDraw 2 | 0 | `QueryInterface` | Implemented | `src/ddraw.cpp:209` `drawQuery` | COM identity; supported IIDs share one refcount |
| DirectDraw 2 | 1 | `AddRef` | Implemented | `src/ddraw.cpp:206` `drawAddRef` | Shared software refcount |
| DirectDraw 2 | 2 | `Release` | Implemented | `src/ddraw.cpp:231` `drawRelease` | Shared software refcount |
| DirectDraw 2 | 3 | `Compact` | Approximated | `src/ddraw.cpp:1509` `drawCompact1` | Prunes expired surface and DC bookkeeping; no VRAM compaction |
| DirectDraw 2 | 4 | `CreateClipper` | Implemented | `src/ddraw.cpp:359` `drawCreateClipper` | Creates a clipper object; flags/outer ignored |
| DirectDraw 2 | 5 | `CreatePalette` | Implemented | `src/ddraw.cpp:342` `drawCreatePalette` | Creates a palette; flags/outer ignored |
| DirectDraw 2 | 6 | `CreateSurface` | Implemented | `src/ddraw.cpp:239` `drawCreateSurface` | Creates a software surface from version-specific desc |
| DirectDraw 2 | 7 | `DuplicateSurface` | Implemented | `src/ddraw.cpp:631` `drawDuplicateSurface` | Copies pixels, palette, color keys, private data, priority and LOD into a new surface |
| DirectDraw 2 | 8 | `EnumDisplayModes` | Approximated | `src/ddraw.cpp:1526` `drawEnumDisplayModes1` | Fixed 640x480/800x600/1024x768 list; validates descriptor size, filters width/height/bpp, no monitor enumeration |
| DirectDraw 2 | 9 | `EnumSurfaces` | Implemented | `src/ddraw.cpp:1719` `drawEnumSurfaces1` | Enumerates tracked surfaces; validates the filter and applies MATCH/NOMATCH caps; CANBECREATED reports none |
| DirectDraw 2 | 10 | `FlipToGDISurface` | Approximated | `src/ddraw.cpp:1668` `drawFlipToGDISurface1` | Requires a primary surface, flips in-memory primary/back contents; no GDI surface |
| DirectDraw 2 | 11 | `GetCaps` | Approximated | `src/ddraw.cpp:300` `drawGetCaps` | Fixed driver/HEL capability bits only |
| DirectDraw 2 | 12 | `GetDisplayMode` | Implemented | `src/ddraw.cpp:1591` `drawGetDisplayMode1` | Validates SDK descriptor size and returns stored width, height, pitch and pixel format; DDraw1-3 descriptors have no refresh-rate field |
| DirectDraw 2 | 13 | `GetFourCCCodes` | Approximated | `src/ddraw.cpp:1706` `drawGetFourCCCodes1` | Validates count and reports zero FourCC codes |
| DirectDraw 2 | 14 | `GetGDISurface` | Approximated | `src/ddraw.cpp:1608` `drawGetGDISurface1` | Returns the shim primary with a COM reference when present, E_FAIL otherwise |
| DirectDraw 2 | 15 | `GetMonitorFrequency` | Approximated | `src/ddraw.cpp:1620` `drawGetMonitorFrequency1` | Returns the stored shim refresh rate (default 60 Hz); no monitor query |
| DirectDraw 2 | 16 | `GetScanLine` | Approximated | `src/ddraw.cpp:1627` `drawGetScanLine1` | Always 0; no real scanout |
| DirectDraw 2 | 17 | `GetVerticalBlankStatus` | Approximated | `src/ddraw.cpp:1634` `drawGetVerticalBlankStatus1` | Always false; no real scanout |
| DirectDraw 2 | 18 | `Initialize` | Approximated | `src/ddraw.cpp:1641` `drawInitialize1` | Always reports DDERR_ALREADYINITIALIZED |
| DirectDraw 2 | 19 | `RestoreDisplayMode` | Approximated | `src/ddraw.cpp:1643` `drawRestoreDisplayMode1` | Resets stored mode and reinitializes the backend; no monitor mode change |
| DirectDraw 2 | 20 | `SetCooperativeLevel` | Approximated | `src/ddraw.cpp:1650` `drawSetCooperativeLevel1` | All versions validate DDSCL flags and require an HWND for exclusive/fullscreen; shim state only |
| DirectDraw 2 | 21 | `SetDisplayMode` | Approximated | `src/ddraw.cpp:287` `drawSetDisplayMode` | Software display state only; no mode change on hardware |
| DirectDraw 2 | 22 | `WaitForVerticalBlank` | Approximated | `src/ddraw.cpp:1657` `drawWaitForVerticalBlank1` | Validates flags; succeeds immediately because there is no scanout |
| DirectDraw 2 | 23 | `GetAvailableVidMem` | Approximated | `src/ddraw.cpp:385` `drawGetAvailableVidMem` | Fixed software VRAM sizes |
### IDirectDraw3
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| DirectDraw 3 | 0 | `QueryInterface` | Implemented | `src/ddraw.cpp:209` `drawQuery` | COM identity; supported IIDs share one refcount |
| DirectDraw 3 | 1 | `AddRef` | Implemented | `src/ddraw.cpp:206` `drawAddRef` | Shared software refcount |
| DirectDraw 3 | 2 | `Release` | Implemented | `src/ddraw.cpp:231` `drawRelease` | Shared software refcount |
| DirectDraw 3 | 3 | `Compact` | Approximated | `src/ddraw.cpp:1509` `drawCompact1` | Prunes expired surface and DC bookkeeping; no VRAM compaction |
| DirectDraw 3 | 4 | `CreateClipper` | Implemented | `src/ddraw.cpp:359` `drawCreateClipper` | Creates a clipper object; flags/outer ignored |
| DirectDraw 3 | 5 | `CreatePalette` | Implemented | `src/ddraw.cpp:342` `drawCreatePalette` | Creates a palette; flags/outer ignored |
| DirectDraw 3 | 6 | `CreateSurface` | Implemented | `src/ddraw.cpp:239` `drawCreateSurface` | Creates a software surface from version-specific desc |
| DirectDraw 3 | 7 | `DuplicateSurface` | Implemented | `src/ddraw.cpp:631` `drawDuplicateSurface` | Copies pixels, palette, color keys, private data, priority and LOD into a new surface |
| DirectDraw 3 | 8 | `EnumDisplayModes` | Approximated | `src/ddraw.cpp:1526` `drawEnumDisplayModes1` | Fixed 640x480/800x600/1024x768 list; validates descriptor size, filters width/height/bpp, no monitor enumeration |
| DirectDraw 3 | 9 | `EnumSurfaces` | Implemented | `src/ddraw.cpp:1719` `drawEnumSurfaces1` | Enumerates tracked surfaces; validates the filter and applies MATCH/NOMATCH caps; CANBECREATED reports none |
| DirectDraw 3 | 10 | `FlipToGDISurface` | Approximated | `src/ddraw.cpp:1668` `drawFlipToGDISurface1` | Requires a primary surface, flips in-memory primary/back contents; no GDI surface |
| DirectDraw 3 | 11 | `GetCaps` | Approximated | `src/ddraw.cpp:300` `drawGetCaps` | Fixed driver/HEL capability bits only |
| DirectDraw 3 | 12 | `GetDisplayMode` | Implemented | `src/ddraw.cpp:1591` `drawGetDisplayMode1` | Validates SDK descriptor size and returns stored width, height, pitch and pixel format; DDraw1-3 descriptors have no refresh-rate field |
| DirectDraw 3 | 13 | `GetFourCCCodes` | Approximated | `src/ddraw.cpp:1706` `drawGetFourCCCodes1` | Validates count and reports zero FourCC codes |
| DirectDraw 3 | 14 | `GetGDISurface` | Approximated | `src/ddraw.cpp:1608` `drawGetGDISurface1` | Returns the shim primary with a COM reference when present, E_FAIL otherwise |
| DirectDraw 3 | 15 | `GetMonitorFrequency` | Approximated | `src/ddraw.cpp:1620` `drawGetMonitorFrequency1` | Returns the stored shim refresh rate (default 60 Hz); no monitor query |
| DirectDraw 3 | 16 | `GetScanLine` | Approximated | `src/ddraw.cpp:1627` `drawGetScanLine1` | Always 0; no real scanout |
| DirectDraw 3 | 17 | `GetVerticalBlankStatus` | Approximated | `src/ddraw.cpp:1634` `drawGetVerticalBlankStatus1` | Always false; no real scanout |
| DirectDraw 3 | 18 | `Initialize` | Approximated | `src/ddraw.cpp:1641` `drawInitialize1` | Always reports DDERR_ALREADYINITIALIZED |
| DirectDraw 3 | 19 | `RestoreDisplayMode` | Approximated | `src/ddraw.cpp:1643` `drawRestoreDisplayMode1` | Resets stored mode and reinitializes the backend; no monitor mode change |
| DirectDraw 3 | 20 | `SetCooperativeLevel` | Approximated | `src/ddraw.cpp:1650` `drawSetCooperativeLevel1` | All versions validate DDSCL flags and require an HWND for exclusive/fullscreen; shim state only |
| DirectDraw 3 | 21 | `SetDisplayMode` | Approximated | `src/ddraw.cpp:287` `drawSetDisplayMode` | Software display state only; no mode change on hardware |
| DirectDraw 3 | 22 | `WaitForVerticalBlank` | Approximated | `src/ddraw.cpp:1657` `drawWaitForVerticalBlank1` | Validates flags; succeeds immediately because there is no scanout |
| DirectDraw 3 | 23 | `GetAvailableVidMem` | Approximated | `src/ddraw.cpp:385` `drawGetAvailableVidMem` | Fixed software VRAM sizes |
| DirectDraw 3 | 24 | `GetSurfaceFromDC` | Unsupported | `src/ddraw.cpp:393` `drawGetSurfaceFromDC` | Explicit E_NOTIMPL; no DC-to-surface bridge |
### IDirectDraw4
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| DirectDraw 4 | 0 | `QueryInterface` | Implemented | `src/ddraw.cpp:209` `drawQuery` | COM identity; supported IIDs share one refcount |
| DirectDraw 4 | 1 | `AddRef` | Implemented | `src/ddraw.cpp:206` `drawAddRef` | Shared software refcount |
| DirectDraw 4 | 2 | `Release` | Implemented | `src/ddraw.cpp:231` `drawRelease` | Shared software refcount |
| DirectDraw 4 | 3 | `Compact` | Approximated | `src/ddraw.cpp:1509` `drawCompact1` | Prunes expired surface and DC bookkeeping; no VRAM compaction |
| DirectDraw 4 | 4 | `CreateClipper` | Implemented | `src/ddraw.cpp:359` `drawCreateClipper` | Creates a clipper object; flags/outer ignored |
| DirectDraw 4 | 5 | `CreatePalette` | Implemented | `src/ddraw.cpp:342` `drawCreatePalette` | Creates a palette; flags/outer ignored |
| DirectDraw 4 | 6 | `CreateSurface` | Implemented | `src/ddraw.cpp:239` `drawCreateSurface` | Creates a software surface from version-specific desc |
| DirectDraw 4 | 7 | `DuplicateSurface` | Implemented | `src/ddraw.cpp:631` `drawDuplicateSurface` | Copies pixels, palette, color keys, private data, priority and LOD into a new surface |
| DirectDraw 4 | 8 | `EnumDisplayModes` | Approximated | `src/ddraw.cpp:802` `drawEnumDisplayModes` | Fixed 640x480/800x600/1024x768 list; validates descriptor size, filters width/height/bpp, no monitor enumeration |
| DirectDraw 4 | 9 | `EnumSurfaces` | Implemented | `src/ddraw.cpp:1721` `drawEnumSurfaces` | Enumerates tracked surfaces; validates the filter and applies MATCH/NOMATCH caps; CANBECREATED reports none |
| DirectDraw 4 | 10 | `FlipToGDISurface` | Approximated | `src/ddraw.cpp:1668` `drawFlipToGDISurface1` | Requires a primary surface, flips in-memory primary/back contents; no GDI surface |
| DirectDraw 4 | 11 | `GetCaps` | Approximated | `src/ddraw.cpp:300` `drawGetCaps` | Fixed driver/HEL capability bits only |
| DirectDraw 4 | 12 | `GetDisplayMode` | Implemented | `src/ddraw.cpp:688` `drawGetDisplayMode` | Validates SDK descriptor size and returns stored width, height, pitch, format and refresh rate |
| DirectDraw 4 | 13 | `GetFourCCCodes` | Approximated | `src/ddraw.cpp:1706` `drawGetFourCCCodes1` | Validates count and reports zero FourCC codes |
| DirectDraw 4 | 14 | `GetGDISurface` | Approximated | `src/ddraw.cpp:1608` `drawGetGDISurface1` | Returns the shim primary with a COM reference when present, E_FAIL otherwise |
| DirectDraw 4 | 15 | `GetMonitorFrequency` | Approximated | `src/ddraw.cpp:1620` `drawGetMonitorFrequency1` | Returns the stored shim refresh rate (default 60 Hz); no monitor query |
| DirectDraw 4 | 16 | `GetScanLine` | Approximated | `src/ddraw.cpp:1627` `drawGetScanLine1` | Always 0; no real scanout |
| DirectDraw 4 | 17 | `GetVerticalBlankStatus` | Approximated | `src/ddraw.cpp:1634` `drawGetVerticalBlankStatus1` | Always false; no real scanout |
| DirectDraw 4 | 18 | `Initialize` | Approximated | `src/ddraw.cpp:1641` `drawInitialize1` | Always reports DDERR_ALREADYINITIALIZED |
| DirectDraw 4 | 19 | `RestoreDisplayMode` | Approximated | `src/ddraw.cpp:1643` `drawRestoreDisplayMode1` | Resets stored mode and reinitializes the backend; no monitor mode change |
| DirectDraw 4 | 20 | `SetCooperativeLevel` | Approximated | `src/ddraw.cpp:1494` `drawSetCooperativeLevel` | All versions validate DDSCL flags and require an HWND for exclusive/fullscreen; shim state only |
| DirectDraw 4 | 21 | `SetDisplayMode` | Approximated | `src/ddraw.cpp:287` `drawSetDisplayMode` | Software display state only; no mode change on hardware |
| DirectDraw 4 | 22 | `WaitForVerticalBlank` | Approximated | `src/ddraw.cpp:1657` `drawWaitForVerticalBlank1` | Validates flags; succeeds immediately because there is no scanout |
| DirectDraw 4 | 23 | `GetAvailableVidMem` | Approximated | `src/ddraw.cpp:385` `drawGetAvailableVidMem` | Fixed software VRAM sizes |
| DirectDraw 4 | 24 | `GetSurfaceFromDC` | Unsupported | `src/ddraw.cpp:393` `drawGetSurfaceFromDC` | Explicit E_NOTIMPL; no DC-to-surface bridge |
| DirectDraw 4 | 25 | `RestoreAllSurfaces` | Approximated | `src/ddraw.cpp:400` `drawRestoreAllSurfaces` | No-op success; surfaces are never lost |
| DirectDraw 4 | 26 | `TestCooperativeLevel` | Approximated | `src/ddraw.cpp:792` `drawTestCooperativeLevel` | Always reports cooperative level OK |
| DirectDraw 4 | 27 | `GetDeviceIdentifier` | Approximated | `src/ddraw.cpp:402` `drawGetDeviceIdentifier4` | Fixed software device identifier |
### IDirectDraw7
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| DirectDraw 7 | 0 | `QueryInterface` | Implemented | `src/ddraw.cpp:209` `drawQuery` | COM identity; supported IIDs share one refcount |
| DirectDraw 7 | 1 | `AddRef` | Implemented | `src/ddraw.cpp:206` `drawAddRef` | Shared software refcount |
| DirectDraw 7 | 2 | `Release` | Implemented | `src/ddraw.cpp:231` `drawRelease` | Shared software refcount |
| DirectDraw 7 | 3 | `Compact` | Approximated | `src/ddraw.cpp:1509` `drawCompact1` | Prunes expired surface and DC bookkeeping; no VRAM compaction |
| DirectDraw 7 | 4 | `CreateClipper` | Implemented | `src/ddraw.cpp:359` `drawCreateClipper` | Creates a clipper object; flags/outer ignored |
| DirectDraw 7 | 5 | `CreatePalette` | Implemented | `src/ddraw.cpp:342` `drawCreatePalette` | Creates a palette; flags/outer ignored |
| DirectDraw 7 | 6 | `CreateSurface` | Implemented | `src/ddraw.cpp:239` `drawCreateSurface` | Creates a software surface from version-specific desc |
| DirectDraw 7 | 7 | `DuplicateSurface` | Implemented | `src/ddraw.cpp:631` `drawDuplicateSurface` | Copies pixels, palette, color keys, private data, priority and LOD into a new surface |
| DirectDraw 7 | 8 | `EnumDisplayModes` | Approximated | `src/ddraw.cpp:802` `drawEnumDisplayModes` | Fixed 640x480/800x600/1024x768 list; validates descriptor size, filters width/height/bpp, no monitor enumeration |
| DirectDraw 7 | 9 | `EnumSurfaces` | Implemented | `src/ddraw.cpp:1721` `drawEnumSurfaces` | Enumerates tracked surfaces; validates the filter and applies MATCH/NOMATCH caps; CANBECREATED reports none |
| DirectDraw 7 | 10 | `FlipToGDISurface` | Approximated | `src/ddraw.cpp:1668` `drawFlipToGDISurface1` | Requires a primary surface, flips in-memory primary/back contents; no GDI surface |
| DirectDraw 7 | 11 | `GetCaps` | Approximated | `src/ddraw.cpp:300` `drawGetCaps` | Fixed driver/HEL capability bits only |
| DirectDraw 7 | 12 | `GetDisplayMode` | Implemented | `src/ddraw.cpp:688` `drawGetDisplayMode` | Validates SDK descriptor size and returns stored width, height, pitch, format and refresh rate |
| DirectDraw 7 | 13 | `GetFourCCCodes` | Approximated | `src/ddraw.cpp:1706` `drawGetFourCCCodes1` | Validates count and reports zero FourCC codes |
| DirectDraw 7 | 14 | `GetGDISurface` | Approximated | `src/ddraw.cpp:1608` `drawGetGDISurface1` | Returns the shim primary with a COM reference when present, E_FAIL otherwise |
| DirectDraw 7 | 15 | `GetMonitorFrequency` | Approximated | `src/ddraw.cpp:1620` `drawGetMonitorFrequency1` | Returns the stored shim refresh rate (default 60 Hz); no monitor query |
| DirectDraw 7 | 16 | `GetScanLine` | Approximated | `src/ddraw.cpp:1627` `drawGetScanLine1` | Always 0; no real scanout |
| DirectDraw 7 | 17 | `GetVerticalBlankStatus` | Approximated | `src/ddraw.cpp:1634` `drawGetVerticalBlankStatus1` | Always false; no real scanout |
| DirectDraw 7 | 18 | `Initialize` | Approximated | `src/ddraw.cpp:1641` `drawInitialize1` | Always reports DDERR_ALREADYINITIALIZED |
| DirectDraw 7 | 19 | `RestoreDisplayMode` | Approximated | `src/ddraw.cpp:1643` `drawRestoreDisplayMode1` | Resets stored mode and reinitializes the backend; no monitor mode change |
| DirectDraw 7 | 20 | `SetCooperativeLevel` | Approximated | `src/ddraw.cpp:1494` `drawSetCooperativeLevel` | All versions validate DDSCL flags and require an HWND for exclusive/fullscreen; shim state only |
| DirectDraw 7 | 21 | `SetDisplayMode` | Approximated | `src/ddraw.cpp:287` `drawSetDisplayMode` | Software display state only; no mode change on hardware |
| DirectDraw 7 | 22 | `WaitForVerticalBlank` | Approximated | `src/ddraw.cpp:1657` `drawWaitForVerticalBlank1` | Validates flags; succeeds immediately because there is no scanout |
| DirectDraw 7 | 23 | `GetAvailableVidMem` | Approximated | `src/ddraw.cpp:385` `drawGetAvailableVidMem` | Fixed software VRAM sizes |
| DirectDraw 7 | 24 | `GetSurfaceFromDC` | Unsupported | `src/ddraw.cpp:393` `drawGetSurfaceFromDC` | Explicit E_NOTIMPL; no DC-to-surface bridge |
| DirectDraw 7 | 25 | `RestoreAllSurfaces` | Approximated | `src/ddraw.cpp:400` `drawRestoreAllSurfaces` | No-op success; surfaces are never lost |
| DirectDraw 7 | 26 | `TestCooperativeLevel` | Approximated | `src/ddraw.cpp:792` `drawTestCooperativeLevel` | Always reports cooperative level OK |
| DirectDraw 7 | 27 | `GetDeviceIdentifier` | Approximated | `src/ddraw.cpp:411` `drawGetDeviceIdentifier7` | Fixed software device identifier |
| DirectDraw 7 | 28 | `StartModeTest` | Unsupported | `src/ddraw.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DirectDraw 7 | 29 | `EvaluateMode` | Unsupported | `src/ddraw.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
### IDirectDrawSurface7 (shared)
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| DirectDraw surfaces | 0 | `QueryInterface` | Implemented | `src/ddraw.cpp:422` `surfaceQuery` | COM identity; supported IIDs share one refcount |
| DirectDraw surfaces | 1 | `AddRef` | Implemented | `src/ddraw.cpp:420` `surfaceAddRef` | Shared software refcount |
| DirectDraw surfaces | 2 | `Release` | Implemented | `src/ddraw.cpp:434` `surfaceRelease` | Shared software refcount |
| DirectDraw surfaces | 3 | `AddAttachedSurface` | Implemented | `src/ddraw.cpp:1759` `surfaceAddAttached` | Stores an attached back buffer; rejects invalid or conflicting attachments |
| DirectDraw surfaces | 4 | `AddOverlayDirtyRect` | Approximated | `src/ddraw.cpp:609` `surfaceAddOverlayDirtyRect` | Overlay state is stored but not composited |
| DirectDraw surfaces | 5 | `Blt` | Implemented | `src/ddraw.cpp:442` `surfaceBlt` | Software blit with color-fill, color-key and stretch paths |
| DirectDraw surfaces | 6 | `BltBatch` | Unsupported | `src/ddraw.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DirectDraw surfaces | 7 | `BltFast` | Implemented | `src/ddraw.cpp:482` `surfaceBltFast` | Software blit with color-fill, color-key and stretch paths |
| DirectDraw surfaces | 8 | `DeleteAttachedSurface` | Implemented | `src/ddraw.cpp:1763` `surfaceDeleteAttached` | Removes the attached back buffer; E_FAIL when absent |
| DirectDraw surfaces | 9 | `EnumAttachedSurfaces` | Implemented | `src/ddraw.cpp:1764` `surfaceEnumAttached` | Reports the attached back buffer to the callback |
| DirectDraw surfaces | 10 | `EnumOverlayZOrders` | Implemented | `src/ddraw.cpp:1765` `surfaceEnumOverlayZOrders` | Reports visible overlay surfaces to the callback |
| DirectDraw surfaces | 11 | `Flip` | Approximated | `src/ddraw.cpp:207` `surfaceFlip` | Swaps shim surface pointers; no scanout |
| DirectDraw surfaces | 12 | `GetAttachedSurface` | Implemented | `src/ddraw.cpp:512` `surfaceGetAttached` | Returns attached back buffer; E_NOTIMPL if absent |
| DirectDraw surfaces | 13 | `GetBltStatus` | Approximated | `src/ddraw.cpp:1768` `surfaceGetBltStatus` | Validates flags and always reports blit-ready; no real blit queue |
| DirectDraw surfaces | 14 | `GetCaps` | Approximated | `src/ddraw.cpp:526` `surfaceGetCaps` | Fixed driver/HEL capability bits only |
| DirectDraw surfaces | 15 | `GetClipper` | Implemented | `src/ddraw.cpp:1770` `surfaceGetClipper` | Returns the stored clipper with a COM reference; E_FAIL when absent |
| DirectDraw surfaces | 16 | `GetColorKey` | Implemented | `src/ddraw.cpp:535` `surfaceGetColorKey` | Returns stored overlay color key |
| DirectDraw surfaces | 17 | `GetDC` | Approximated | `src/ddraw.cpp:1772` `surfaceGetDC` | Returns the shim surface face as a software DC and tracks the reference; no GDI DC |
| DirectDraw surfaces | 18 | `GetFlipStatus` | Approximated | `src/ddraw.cpp:1773` `surfaceGetFlipStatus` | Validates flags and always reports flip-ready; no scanout |
| DirectDraw surfaces | 19 | `GetOverlayPosition` | Approximated | `src/ddraw.cpp:581` `surfaceGetOverlayPosition` | Overlay state is stored but not composited |
| DirectDraw surfaces | 20 | `GetPalette` | Implemented | `src/ddraw.cpp:613` `surfaceGetPalette` | Returns attached palette |
| DirectDraw surfaces | 21 | `GetPixelFormat` | Implemented | `src/ddraw.cpp:634` `surfaceGetPixelFormat` | Returns stored pixel format |
| DirectDraw surfaces | 22 | `GetSurfaceDesc` | Implemented | `src/ddraw.cpp:641` `surfaceGetDesc` | Fills DDSURFACEDESC2 from software surface |
| DirectDraw surfaces | 23 | `Initialize` | Unsupported | `src/ddraw.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DirectDraw surfaces | 24 | `IsLost` | Approximated | `src/ddraw.cpp:664` `surfaceIsLost` | No-op success; surfaces are never lost |
| DirectDraw surfaces | 25 | `Lock` | Implemented | `src/ddraw.cpp:651` `surfaceLock` | Locks software pixels into the surface desc |
| DirectDraw surfaces | 26 | `ReleaseDC` | Approximated | `src/ddraw.cpp:1780` `surfaceReleaseDC` | Removes the tracked DC and releases the shim reference |
| DirectDraw surfaces | 27 | `Restore` | Approximated | `src/ddraw.cpp:665` `surfaceRestore` | No-op success; surfaces are never lost |
| DirectDraw surfaces | 28 | `SetClipper` | Implemented | `src/ddraw.cpp:1782` `surfaceSetClipper` | Stores/releases the clipper with a COM reference |
| DirectDraw surfaces | 29 | `SetColorKey` | Implemented | `src/ddraw.cpp:558` `surfaceSetColorKey` | Stores overlay color key |
| DirectDraw surfaces | 30 | `SetOverlayPosition` | Approximated | `src/ddraw.cpp:590` `surfaceSetOverlayPosition` | Overlay state is stored but not composited |
| DirectDraw surfaces | 31 | `SetPalette` | Implemented | `src/ddraw.cpp:624` `surfaceSetPalette` | Stores palette on surface |
| DirectDraw surfaces | 32 | `Unlock` | Implemented | `src/ddraw.cpp:1786` `surfaceUnlock` | Clears the lock and uploads software pixels; exercised at tests/test_ddraw.cpp:354 and :364 |
| DirectDraw surfaces | 33 | `UpdateOverlay` | Approximated | `src/ddraw.cpp:597` `surfaceUpdateOverlay` | Overlay state is stored but not composited |
| DirectDraw surfaces | 34 | `UpdateOverlayDisplay` | Approximated | `src/ddraw.cpp:610` `surfaceUpdateOverlayDisplay` | Overlay state is stored but not composited |
| DirectDraw surfaces | 35 | `UpdateOverlayZOrder` | Approximated | `src/ddraw.cpp:611` `surfaceUpdateOverlayZOrder` | Overlay state is stored but not composited |
| DirectDraw surfaces | 36 | `GetDDInterface` | Implemented | `src/ddraw.cpp:1790` `surfaceGetDDInterface` | Returns the owning DirectDraw face with a COM reference |
| DirectDraw surfaces | 37 | `PageLock` | Approximated | `src/ddraw.cpp:1791` `surfacePageLock` | No-op success; software surfaces are always page-locked |
| DirectDraw surfaces | 38 | `PageUnlock` | Approximated | `src/ddraw.cpp:1792` `surfacePageUnlock` | No-op success; software surfaces are always page-locked |
| DirectDraw surfaces | 39 | `SetSurfaceDesc` | Unsupported | `src/ddraw.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DirectDraw surfaces | 40 | `SetPrivateData` | Implemented | `src/ddraw.cpp:667` `surfaceSetPrivateData` | GUID-tagged binary private data |
| DirectDraw surfaces | 41 | `GetPrivateData` | Implemented | `src/ddraw.cpp:679` `surfaceGetPrivateData` | GUID-tagged binary private data |
| DirectDraw surfaces | 42 | `FreePrivateData` | Unsupported | `src/ddraw.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DirectDraw surfaces | 43 | `GetUniquenessValue` | Unsupported | `src/ddraw.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DirectDraw surfaces | 44 | `ChangeUniquenessValue` | Unsupported | `src/ddraw.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DirectDraw surfaces | 45 | `SetPriority` | Implemented | `src/ddraw.cpp:696` `surfaceSetPriority` | Stores/returns surface priority |
| DirectDraw surfaces | 46 | `GetPriority` | Implemented | `src/ddraw.cpp:701` `surfaceGetPriority` | Stores/returns surface priority |
| DirectDraw surfaces | 47 | `SetLOD` | Unsupported | `src/ddraw.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DirectDraw surfaces | 48 | `GetLOD` | Unsupported | `src/ddraw.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
### IDirectDrawPalette
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| DirectDraw palettes | 0 | `QueryInterface` | Implemented | `src/ddraw.cpp:710` `paletteQuery` | COM identity; supported IIDs share one refcount |
| DirectDraw palettes | 1 | `AddRef` | Implemented | `src/ddraw.cpp:708` `paletteAddRef` | Shared software refcount |
| DirectDraw palettes | 2 | `Release` | Implemented | `src/ddraw.cpp:722` `paletteRelease` | Shared software refcount |
| DirectDraw palettes | 3 | `GetCaps` | Unsupported | `src/ddraw.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DirectDraw palettes | 4 | `GetEntries` | Implemented | `src/ddraw.cpp:743` `paletteGetEntries` | Returns/sets stored palette entries |
| DirectDraw palettes | 5 | `Initialize` | Unsupported | `src/ddraw.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DirectDraw palettes | 6 | `SetEntries` | Implemented | `src/ddraw.cpp:730` `paletteSetEntries` | Returns/sets stored palette entries |
### IDirectDrawClipper
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| DirectDraw clippers | 0 | `QueryInterface` | Implemented | `src/ddraw.cpp:758` `clipperQuery` | COM identity; supported IIDs share one refcount |
| DirectDraw clippers | 1 | `AddRef` | Implemented | `src/ddraw.cpp:756` `clipperAddRef` | Shared software refcount |
| DirectDraw clippers | 2 | `Release` | Implemented | `src/ddraw.cpp:770` `clipperRelease` | Shared software refcount |
| DirectDraw clippers | 3 | `GetClipList` | Unsupported | `src/ddraw.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DirectDraw clippers | 4 | `GetHWnd` | Implemented | `src/ddraw.cpp:783` `clipperGetHWnd` | Stores/returns clip window handle |
| DirectDraw clippers | 5 | `Initialize` | Unsupported | `src/ddraw.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DirectDraw clippers | 6 | `IsClipListChanged` | Unsupported | `src/ddraw.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DirectDraw clippers | 7 | `SetClipList` | Unsupported | `src/ddraw.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DirectDraw clippers | 8 | `SetHWnd` | Implemented | `src/ddraw.cpp:778` `clipperSetHWnd` | Stores/returns clip window handle |
### Exports
| API/interface | Method/slot | Status | Evidence | Gap note |
| --- | --- | --- | --- | --- |
| DirectDraw | `DirectDrawCreate` | Approximated | `src/ddraw.cpp:1087` `DirectDrawCreate` | Always returns the v1 face; guid and outer ignored |
| DirectDraw | `DirectDrawCreateEx` | Implemented | `src/ddraw.cpp:1099` `DirectDrawCreateEx` | Dispatches supported DDraw1/2/3/4/7 IIDs; guid and outer ignored |
| DirectDraw | `DirectDrawCreateClipper` | Implemented | `src/ddraw.cpp:1124` `DirectDrawCreateClipper` | Creates a software clipper; flags and outer ignored |
## Direct3D 7 — merged
Direct3D 7 landed at `3ebfc14` with the Vulkan probe reason fix in `e6458d5`; statuses below were re-scored against current source in this docs-only pass. Evidence line numbers are approximate historical pointers.
D3D7 object, 49-slot device and 9-slot vertex-buffer vtables. Draw paths are software; state blocks capture render states only.
### IDirect3D7
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| Direct3D 7 object | 0 | `QueryInterface` | Implemented | `src/d3d.cpp:163` `d3dQuery` | COM identity; supported IIDs share one refcount |
| Direct3D 7 object | 1 | `AddRef` | Implemented | `src/d3d.cpp:157` `d3dAddRef` | Shared software refcount |
| Direct3D 7 object | 2 | `Release` | Implemented | `src/d3d.cpp:177` `d3dRelease` | Shared software refcount |
| Direct3D 7 object | 3 | `EnumDevices` | Approximated | `src/d3d.cpp:5919` `d3dEnumDevices7` | Reports fixed software device names with a zeroed device descriptor; no capability enumeration |
| Direct3D 7 object | 4 | `CreateDevice` | Implemented | `src/d3d.cpp:234` `d3dCreateDevice7` | Creates a D3D7 device backed by the software rasterizer |
| Direct3D 7 object | 5 | `CreateVertexBuffer` | Implemented | `src/d3d.cpp:1212` `d3dCreateVertexBuffer7` | Creates a software vertex buffer object |
| Direct3D 7 object | 6 | `EnumZBufferFormats` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 7 object | 7 | `EvictManagedTextures` | Unsupported | `src/d3d.cpp:5472` `d3dEvictManagedTextures7` | Wired but returns E_NOTIMPL; no managed texture pool |
### IDirect3DDevice7
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| Direct3D 7 device | 0 | `QueryInterface` | Implemented | `src/d3d.cpp:259` `deviceQuery` | COM identity; supported IIDs share one refcount |
| Direct3D 7 device | 1 | `AddRef` | Implemented | `src/d3d.cpp:257` `deviceAddRef` | Shared software refcount |
| Direct3D 7 device | 2 | `Release` | Implemented | `src/d3d.cpp:273` `deviceRelease` | Shared software refcount |
| Direct3D 7 device | 3 | `GetCaps` | Approximated | `src/d3d.cpp:208` `deviceGetCaps` | Zeroed caps prefix |
| Direct3D 7 device | 4 | `EnumTextureFormats` | Approximated | `src/d3d.cpp:5954` `deviceEnumTextureFormats7` | Reports one fixed 32-bit RGB format |
| Direct3D 7 device | 5 | `BeginScene` | Approximated | `src/d3d.cpp:294` `deviceBegin` | No-op scene begin/end |
| Direct3D 7 device | 6 | `EndScene` | Approximated | `src/d3d.cpp:295` `deviceEnd` | No-op scene begin/end |
| Direct3D 7 device | 7 | `GetDirect3D` | Implemented | `src/d3d.cpp:285` `deviceGetD3D` | Returns the owning D3D object |
| Direct3D 7 device | 8 | `SetRenderTarget` | Implemented | `src/d3d.cpp:5958` `deviceSetRenderTarget7` | Copies surface pixels into the software target and binds it with a reference; size validated |
| Direct3D 7 device | 9 | `GetRenderTarget` | Implemented | `src/d3d.cpp:5959` `deviceGetRenderTarget7` | Returns the bound surface or a software render-target face with a reference |
| Direct3D 7 device | 10 | `Clear` | Implemented | `src/d3d.cpp:297` `deviceClear` | Software clear of the current surface |
| Direct3D 7 device | 11 | `SetTransform` | Implemented | `src/d3d.cpp:336` `deviceSetTransform` | Stores/returns/multiplies transform matrices |
| Direct3D 7 device | 12 | `GetTransform` | Implemented | `src/d3d.cpp:345` `deviceGetTransform` | Stores/returns/multiplies transform matrices |
| Direct3D 7 device | 13 | `SetViewport` | Implemented | `src/d3d.cpp:416` `deviceSetViewport` | Stores/returns viewport |
| Direct3D 7 device | 14 | `MultiplyTransform` | Implemented | `src/d3d.cpp:353` `deviceMultiplyTransform` | Stores/returns/multiplies transform matrices |
| Direct3D 7 device | 15 | `GetViewport` | Implemented | `src/d3d.cpp:428` `deviceGetViewport` | Stores/returns viewport |
| Direct3D 7 device | 16 | `SetMaterial` | Implemented | `src/d3d.cpp:365` `deviceSetMaterial` | Stores/returns material |
| Direct3D 7 device | 17 | `GetMaterial` | Implemented | `src/d3d.cpp:376` `deviceGetMaterial` | Stores/returns material |
| Direct3D 7 device | 18 | `SetLight` | Approximated | `src/d3d.cpp:385` `deviceSetLight` | Point and directional lights only; spot/parallel-point rejected |
| Direct3D 7 device | 19 | `GetLight` | Implemented | `src/d3d.cpp:407` `deviceGetLight` | Returns stored light |
| Direct3D 7 device | 20 | `SetRenderState` | Implemented | `src/d3d.cpp:477` `deviceSetRenderState` | Stores/returns render state |
| Direct3D 7 device | 21 | `GetRenderState` | Implemented | `src/d3d.cpp:485` `deviceGetRenderState` | Stores/returns render state |
| Direct3D 7 device | 22 | `BeginStateBlock` | Approximated | `src/d3d.cpp:6014` `deviceBeginStateBlock7` | Starts recording; end captures D3D7 render state, viewport/scissor, clip state, bound texture and stride |
| Direct3D 7 device | 23 | `EndStateBlock` | Approximated | `src/d3d.cpp:6015` `deviceEndStateBlock7` | Captures D3D7 render state, viewport/scissor, clip state, bound texture and stride |
| Direct3D 7 device | 24 | `PreLoad` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 7 device | 25 | `DrawPrimitive` | Implemented | `src/d3d.cpp:913` `deviceDrawPrimitive7` | FVF-decoded software draw path |
| Direct3D 7 device | 26 | `DrawIndexedPrimitive` | Implemented | `src/d3d.cpp:3910` `deviceDrawIndexedPrimitive7` | Validates 16-bit indices and submits an FVF-decoded indexed software draw |
| Direct3D 7 device | 27 | `SetClipStatus` | Implemented | `src/d3d.cpp:302` `deviceSetClipStatus` | Stores clip status |
| Direct3D 7 device | 28 | `GetClipStatus` | Implemented | `src/d3d.cpp:309` `deviceGetClipStatus` | Returns stored clip status |
| Direct3D 7 device | 29 | `DrawPrimitiveStrided` | Implemented | `src/d3d.cpp:1065` `deviceDrawPrimitiveStrided` | FVF-decoded software draw path |
| Direct3D 7 device | 30 | `DrawIndexedPrimitiveStrided` | Implemented | `src/d3d.cpp:1078` `deviceDrawIndexedPrimitiveStrided` | FVF-decoded software draw path |
| Direct3D 7 device | 31 | `DrawPrimitiveVB` | Implemented | `src/d3d.cpp:932` `deviceDrawPrimitiveVB` | FVF-decoded software draw path |
| Direct3D 7 device | 32 | `DrawIndexedPrimitiveVB` | Implemented | `src/d3d.cpp:947` `deviceDrawIndexedPrimitiveVB` | FVF-decoded software draw path |
| Direct3D 7 device | 33 | `ComputeSphereVisibility` | Approximated | `src/d3d.cpp:5982` `deviceComputeSphereVisibility7` | CPU frustum visibility for the supported flag subset; no GPU occlusion query |
| Direct3D 7 device | 34 | `GetTexture` | Implemented | `src/d3d.cpp:492` `deviceGetTexture` | Returns/sets texture stage binding |
| Direct3D 7 device | 35 | `SetTexture` | Implemented | `src/d3d.cpp:506` `deviceSetTexture` | Returns/sets texture stage binding |
| Direct3D 7 device | 36 | `GetTextureStageState` | Implemented | `src/d3d.cpp:5985` `deviceGetTextureStageState` | Stores/returns texture-stage state |
| Direct3D 7 device | 37 | `SetTextureStageState` | Implemented | `src/d3d.cpp:5986` `deviceSetTextureStageState7` | Stores/returns texture-stage state and mirrors supported D3D7 states into backend state |
| Direct3D 7 device | 38 | `ValidateDevice` | Approximated | `src/d3d.cpp:5987` `deviceValidateDevice7` | Always reports one pass without GPU validation |
| Direct3D 7 device | 39 | `ApplyStateBlock` | Approximated | `src/d3d.cpp:6030` `deviceApplyStateBlock7` | Restores D3D7 state; transforms and lights stay current |
| Direct3D 7 device | 40 | `CaptureStateBlock` | Approximated | `src/d3d.cpp:6031` `deviceCaptureStateBlock7` | Recaptures D3D7 render state, viewport/scissor, clip state, bound texture and stride |
| Direct3D 7 device | 41 | `DeleteStateBlock` | Approximated | `src/d3d.cpp:6032` `deviceDeleteStateBlock` | Deletes the recorded block |
| Direct3D 7 device | 42 | `CreateStateBlock` | Approximated | `src/d3d.cpp:6033` `deviceCreateStateBlock7` | Captures D3D7 render state, viewport/scissor, clip state, bound texture and stride |
| Direct3D 7 device | 43 | `Load` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 7 device | 44 | `LightEnable` | Implemented | `src/d3d.cpp:5992` `deviceLightEnable7` | Stores/returns light enable state and updates backend lighting |
| Direct3D 7 device | 45 | `GetLightEnable` | Implemented | `src/d3d.cpp:5993` `deviceGetLightEnable7` | Returns stored light enable state |
| Direct3D 7 device | 46 | `SetClipPlane` | Implemented | `src/d3d.cpp:5994` `deviceSetClipPlane7` | Stores/returns clip planes |
| Direct3D 7 device | 47 | `GetClipPlane` | Implemented | `src/d3d.cpp:5995` `deviceGetClipPlane7` | Stores/returns clip planes |
| Direct3D 7 device | 48 | `GetInfo` | Approximated | `src/d3d.cpp:5996` `deviceGetInfo7` | Fixed texture-format/stage counts; other ids return E_NOTIMPL |
### IDirect3DVertexBuffer7
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| Direct3D 7 vertex buffers | 0 | `QueryInterface` | Implemented | `src/d3d.cpp:1297` `bufferQuery` | COM identity; supported IIDs share one refcount |
| Direct3D 7 vertex buffers | 1 | `AddRef` | Implemented | `src/d3d.cpp:1287` `bufferAddRef` | Shared software refcount |
| Direct3D 7 vertex buffers | 2 | `Release` | Implemented | `src/d3d.cpp:1289` `bufferRelease` | Shared software refcount |
| Direct3D 7 vertex buffers | 3 | `Lock` | Implemented | `src/d3d.cpp:1309` `bufferLock7` | Locks vertex-buffer bytes |
| Direct3D 7 vertex buffers | 4 | `Unlock` | Approximated | `src/d3d.cpp:1327` `bufferUnlock` | Unlock is a no-op success |
| Direct3D 7 vertex buffers | 5 | `ProcessVertices` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 7 vertex buffers | 6 | `GetVertexBufferDesc` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 7 vertex buffers | 7 | `Optimize` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 7 vertex buffers | 8 | `ProcessVerticesStrided` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
### Exports
| API/interface | Method/slot | Status | Evidence | Gap note |
| --- | --- | --- | --- | --- |
| Direct3D 7 | `Direct3DCreate7` | Implemented | `src/d3d.cpp:1598` `Direct3DCreate7` | Creates a D3D7 shim object; sdkVersion ignored |
## Direct3D 8 — merged
Direct3D 8 landed at `c3d09e8`; the GUID-keyed private data from `e966850` is reflected below. Evidence line numbers are approximate historical pointers.
D3D8 object, 97-slot device, texture, texture-surface and vertex-buffer vtables. Effects, swap chains, volume and cube textures have no shim objects.
### IDirect3D8
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| Direct3D 8 object | 0 | `QueryInterface` | Implemented | `src/d3d.cpp:163` `d3dQuery` | COM identity; supported IIDs share one refcount |
| Direct3D 8 object | 1 | `AddRef` | Implemented | `src/d3d.cpp:157` `d3dAddRef` | Shared software refcount |
| Direct3D 8 object | 2 | `Release` | Implemented | `src/d3d.cpp:177` `d3dRelease` | Shared software refcount |
| Direct3D 8 object | 3 | `RegisterSoftwareDevice` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 object | 4 | `GetAdapterCount` | Approximated | `src/d3d.cpp:185` `d3dAdapterCount` | Reports one adapter |
| Direct3D 8 object | 5 | `GetAdapterIdentifier` | Implemented | `src/d3d.cpp:1350` `d3d8AdapterIdentifier` | Returns one zeroed software adapter identity; no driver/GPU query |
| Direct3D 8 object | 6 | `GetAdapterModeCount` | Implemented | `src/d3d.cpp:1363` `d3d8AdapterModeCount` | Reports one fixed mode for adapter 0 |
| Direct3D 8 object | 7 | `EnumAdapterModes` | Implemented | `src/d3d.cpp:1366` `d3d8EnumAdapterModes` | Copies the fixed 640x480@60 A8R8G8B8 mode; invalid inputs leave output untouched |
| Direct3D 8 object | 8 | `GetAdapterDisplayMode` | Approximated | `src/d3d.cpp:187` `d3dDisplayMode` | Fixed software display mode |
| Direct3D 8 object | 9 | `CheckDeviceType` | Approximated | `src/d3d.cpp:194` `d3dCheck` | Always succeeds without real format/type validation |
| Direct3D 8 object | 10 | `CheckDeviceFormat` | Approximated | `src/d3d.cpp:195` `d3dCheckFormat` | Always succeeds without real format/type validation |
| Direct3D 8 object | 11 | `CheckDeviceMultiSampleType` | Implemented | `src/d3d.cpp:1377` `d3d8CheckDeviceMultiSampleType` | Accepts only A8R8G8B8/X8R8G8B8 with multisample none; no quality output in D3D8 |
| Direct3D 8 object | 12 | `CheckDepthStencilMatch` | Implemented | `src/d3d.cpp:1386` `d3d8CheckDepthStencilMatch` | Reports no selectable D3D depth-stencil format |
| Direct3D 8 object | 13 | `GetDeviceCaps` | Approximated | `src/d3d.cpp:207` `d3dGetCaps` | Zeroed caps prefix |
| Direct3D 8 object | 14 | `GetAdapterMonitor` | Implemented | `src/d3d.cpp:1394` `d3d8AdapterMonitor` | Always returns nullptr; no monitor handle exists in the shim |
| Direct3D 8 object | 15 | `CreateDevice` | Implemented | `src/d3d.cpp:1407` `d3dCreateDevice89` | d3dCreateDevice89 builds the version-8 vtable and software backend |
### IDirect3DDevice8
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| Direct3D 8 device | 0 | `QueryInterface` | Implemented | `src/d3d.cpp:259` `deviceQuery` | COM identity; supported IIDs share one refcount |
| Direct3D 8 device | 1 | `AddRef` | Implemented | `src/d3d.cpp:257` `deviceAddRef` | Shared software refcount |
| Direct3D 8 device | 2 | `Release` | Implemented | `src/d3d.cpp:273` `deviceRelease` | Shared software refcount |
| Direct3D 8 device | 3 | `TestCooperativeLevel` | Approximated | `src/d3d.cpp:5997` `deviceTestCooperativeLevel8` | No-op success; no device-loss tracking |
| Direct3D 8 device | 4 | `GetAvailableTextureMem` | Approximated | `src/d3d.cpp:5998` `deviceGetAvailableTextureMem8` | Fixed 64 MiB software value |
| Direct3D 8 device | 5 | `ResourceManagerDiscardBytes` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 6 | `GetDirect3D` | Implemented | `src/d3d.cpp:285` `deviceGetD3D` | Returns the owning D3D object |
| Direct3D 8 device | 7 | `GetDeviceCaps` | Approximated | `src/d3d.cpp:208` `deviceGetCaps` | Zeroed caps prefix |
| Direct3D 8 device | 8 | `GetDisplayMode` | Approximated | `src/d3d.cpp:210` `deviceDisplayMode` | Fixed software display mode |
| Direct3D 8 device | 9 | `GetCreationParameters` | Implemented | `src/d3d.cpp:6002` `deviceGetCreationParameters8` | Returns stored adapter, device type, window and behavior flags |
| Direct3D 8 device | 10 | `SetCursorProperties` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 11 | `SetCursorPosition` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 12 | `ShowCursor` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 13 | `CreateAdditionalSwapChain` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 14 | `Reset` | Implemented | `src/d3d.cpp:6003` `deviceReset8` | Resizes the CPU target and reinitializes the backend; no GPU device reset |
| Direct3D 8 device | 15 | `Present` | Approximated | `src/d3d.cpp:6004` `devicePresent8` | Calls backend->present(); offscreen/CPU path only, no WSI/window output |
| Direct3D 8 device | 16 | `GetBackBuffer` | Implemented | `src/d3d.cpp:6005` `deviceGetBackBuffer8` | Returns a software surface view of the backend front buffer |
| Direct3D 8 device | 17 | `GetRasterStatus` | Approximated | `src/d3d.cpp:6006` `deviceGetRasterStatus8` | Zeroed scanline/vblank state; no real scanout |
| Direct3D 8 device | 18 | `SetGammaRamp` | Implemented | `src/d3d.cpp:6007` `deviceSetGammaRamp8` | Stores the CPU gamma ramp; no hardware ramp |
| Direct3D 8 device | 19 | `GetGammaRamp` | Implemented | `src/d3d.cpp:6008` `deviceGetGammaRamp8` | Returns the stored CPU gamma ramp |
| Direct3D 8 device | 20 | `CreateTexture` | Implemented | `src/d3d.cpp:1187` `makeTexture8` | Creates a software texture object |
| Direct3D 8 device | 21 | `CreateVolumeTexture` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 22 | `CreateCubeTexture` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 23 | `CreateVertexBuffer` | Implemented | `src/d3d.cpp:1238` `makeVertexBuffer8` | Creates a software vertex buffer object |
| Direct3D 8 device | 24 | `CreateIndexBuffer` | Implemented | `src/d3d.cpp:4959` `makeIndexBuffer8` | Validates 16/32-bit format and creates an attached software index buffer |
| Direct3D 8 device | 25 | `CreateRenderTarget` | Implemented | `src/d3d.cpp:6012` `deviceCreateRenderTarget8` | Creates a software surface; no GPU render target |
| Direct3D 8 device | 26 | `CreateDepthStencilSurface` | Approximated | `src/d3d.cpp:6013` `deviceCreateDepthStencilSurface8` | Creates a plain software surface; no depth/stencil semantics |
| Direct3D 8 device | 27 | `CreateImageSurface` | Implemented | `src/d3d.cpp:6014` `deviceCreateSurface8` | Creates a software surface |
| Direct3D 8 device | 28 | `CopyRects` | Implemented | `src/d3d.cpp:6015` `deviceCopyRects8` | Software blit with explicit rects; no GPU copy |
| Direct3D 8 device | 29 | `UpdateTexture` | Implemented | `src/d3d.cpp:6016` `deviceUpdateTexture8` | Uploads source pixels through the backend texture; CPU-side |
| Direct3D 8 device | 30 | `GetFrontBuffer` | Implemented | `src/d3d.cpp:6017` `deviceGetFrontBuffer8` | Copies the backend front surface into a software surface |
| Direct3D 8 device | 31 | `SetRenderTarget` | Approximated | `src/d3d.cpp:6018` `deviceSetRenderTarget8` | Accepts only null; no render-target binding |
| Direct3D 8 device | 32 | `GetRenderTarget` | Implemented | `src/d3d.cpp:6019` `deviceGetRenderTarget8` | Returns a software surface view of the backend front buffer |
| Direct3D 8 device | 33 | `GetDepthStencilSurface` | Approximated | `src/d3d.cpp:6020` `deviceGetDepthStencilSurface8` | Always returns null; no depth/stencil surface can be bound |
| Direct3D 8 device | 34 | `BeginScene` | Approximated | `src/d3d.cpp:294` `deviceBegin` | No-op scene begin/end |
| Direct3D 8 device | 35 | `EndScene` | Approximated | `src/d3d.cpp:295` `deviceEnd` | No-op scene begin/end |
| Direct3D 8 device | 36 | `Clear` | Implemented | `src/d3d.cpp:297` `deviceClear` | Software clear of the current surface |
| Direct3D 8 device | 37 | `SetTransform` | Implemented | `src/d3d.cpp:336` `deviceSetTransform` | Stores/returns/multiplies transform matrices |
| Direct3D 8 device | 38 | `GetTransform` | Implemented | `src/d3d.cpp:345` `deviceGetTransform` | Stores/returns/multiplies transform matrices |
| Direct3D 8 device | 39 | `MultiplyTransform` | Implemented | `src/d3d.cpp:6026` `deviceMultiplyTransform8` | Stores/returns/multiplies transform matrices and syncs backend |
| Direct3D 8 device | 40 | `SetViewport` | Implemented | `src/d3d.cpp:416` `deviceSetViewport` | Stores/returns viewport |
| Direct3D 8 device | 41 | `GetViewport` | Implemented | `src/d3d.cpp:428` `deviceGetViewport` | Stores/returns viewport |
| Direct3D 8 device | 42 | `SetMaterial` | Implemented | `src/d3d.cpp:6029` `deviceSetMaterial8` | Stores/returns material and syncs backend |
| Direct3D 8 device | 43 | `GetMaterial` | Implemented | `src/d3d.cpp:6030` `deviceGetMaterial` | Returns stored material |
| Direct3D 8 device | 44 | `SetLight` | Implemented | `src/d3d.cpp:6031` `deviceSetLight8` | Stores point/spot/directional lights and syncs backend |
| Direct3D 8 device | 45 | `GetLight` | Implemented | `src/d3d.cpp:6032` `deviceGetLight` | Returns stored light |
| Direct3D 8 device | 46 | `LightEnable` | Implemented | `src/d3d.cpp:6033` `deviceLightEnable8` | Stores/returns light enable state and syncs backend |
| Direct3D 8 device | 47 | `GetLightEnable` | Implemented | `src/d3d.cpp:6034` `deviceGetLightEnable8` | Returns stored light enable state |
| Direct3D 8 device | 48 | `SetClipPlane` | Implemented | `src/d3d.cpp:6035` `deviceSetClipPlane8` | Stores/returns clip planes |
| Direct3D 8 device | 49 | `GetClipPlane` | Implemented | `src/d3d.cpp:6036` `deviceGetClipPlane8` | Stores/returns clip planes |
| Direct3D 8 device | 50 | `SetRenderState` | Implemented | `src/d3d.cpp:477` `deviceSetRenderState` | Stores/returns render state |
| Direct3D 8 device | 51 | `GetRenderState` | Implemented | `src/d3d.cpp:485` `deviceGetRenderState` | Stores/returns render state |
| Direct3D 8 device | 52 | `BeginStateBlock` | Approximated | `src/d3d.cpp:6081` `deviceBeginStateBlock8` | Starts legacy recording; end captures render states, texture-stage states and FVF only |
| Direct3D 8 device | 53 | `EndStateBlock` | Approximated | `src/d3d.cpp:6082` `deviceEndStateBlock8` | Legacy capture: render states, texture-stage states and FVF only |
| Direct3D 8 device | 54 | `ApplyStateBlock` | Approximated | `src/d3d.cpp:6083` `deviceApplyStateBlock8` | Applies captured state; full blocks restore transforms, viewport, material, stream and indices |
| Direct3D 8 device | 55 | `CaptureStateBlock` | Approximated | `src/d3d.cpp:6084` `deviceCaptureStateBlock8` | Recaptures using the block's original full/legacy flag |
| Direct3D 8 device | 56 | `DeleteStateBlock` | Approximated | `src/d3d.cpp:6085` `deviceDeleteStateBlock8` | Releases captured references and deletes the block |
| Direct3D 8 device | 57 | `CreateStateBlock` | Approximated | `src/d3d.cpp:6086` `deviceCreateStateBlock8` | Full capture: transforms, viewport, material, texture, stream, indices and index format |
| Direct3D 8 device | 58 | `SetClipStatus` | Implemented | `src/d3d.cpp:6045` `deviceSetClipStatus` | Stores/returns clip status |
| Direct3D 8 device | 59 | `GetClipStatus` | Implemented | `src/d3d.cpp:6046` `deviceGetClipStatus` | Stores/returns clip status |
| Direct3D 8 device | 60 | `GetTexture` | Implemented | `src/d3d.cpp:492` `deviceGetTexture` | Returns/sets texture stage binding |
| Direct3D 8 device | 61 | `SetTexture` | Implemented | `src/d3d.cpp:506` `deviceSetTexture` | Returns/sets texture stage binding |
| Direct3D 8 device | 62 | `GetTextureStageState` | Implemented | `src/d3d.cpp:544` `deviceGetTextureStageState` | Stores/returns texture-stage state |
| Direct3D 8 device | 63 | `SetTextureStageState` | Implemented | `src/d3d.cpp:537` `deviceSetTextureStageState` | Stores/returns texture-stage state |
| Direct3D 8 device | 64 | `ValidateDevice` | Approximated | `src/d3d.cpp:6051` `deviceValidateDevice8` | Always reports one pass without GPU validation |
| Direct3D 8 device | 65 | `GetInfo` | Approximated | `src/d3d.cpp:6052` `deviceGetInfo8` | Zeroed info buffer; no device statistics |
| Direct3D 8 device | 66 | `SetPaletteEntries` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 67 | `GetPaletteEntries` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 68 | `SetCurrentTexturePalette` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 69 | `GetCurrentTexturePalette` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 70 | `DrawPrimitive` | Implemented | `src/d3d.cpp:976` `deviceDrawPrimitive` | FVF-decoded software draw path |
| Direct3D 8 device | 71 | `DrawIndexedPrimitive` | Implemented | `src/d3d.cpp:3846` `drawIndexed8` | Decodes and submits 16/32-bit bound indices with base vertex offset on the software draw path |
| Direct3D 8 device | 72 | `DrawPrimitiveUP` | Implemented | `src/d3d.cpp:992` `deviceDrawPrimitiveUP` | FVF-decoded software draw path |
| Direct3D 8 device | 73 | `DrawIndexedPrimitiveUP` | Implemented | `src/d3d.cpp:3821` `drawIndexedUP8` | Validates ranges and submits an FVF-decoded indexed software draw from user pointers |
| Direct3D 8 device | 74 | `ProcessVertices` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 75 | `CreateVertexShader` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 76 | `SetVertexShader` | Implemented | `src/d3d.cpp:525` `deviceSetFVF` | Stores/returns FVF |
| Direct3D 8 device | 77 | `GetVertexShader` | Implemented | `src/d3d.cpp:6058` `deviceGetVertexShader8` | Returns the stored FVF as the shader handle |
| Direct3D 8 device | 78 | `DeleteVertexShader` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 79 | `SetVertexShaderConstant` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 80 | `GetVertexShaderConstant` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 81 | `GetVertexShaderDeclaration` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 82 | `GetVertexShaderFunction` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 83 | `SetStreamSource` | Implemented | `src/d3d.cpp:824` `deviceSetStreamSource` | Binds stream source for draw path |
| Direct3D 8 device | 84 | `GetStreamSource` | Implemented | `src/d3d.cpp:6060` `deviceGetStreamSource8` | Returns the bound stream source with stride and a COM reference |
| Direct3D 8 device | 85 | `SetIndices` | Implemented | `src/d3d.cpp:3559` `deviceSetIndices8` | Validates and stores a D3D8 16/32-bit index buffer, format and base vertex index; null clears the buffer and format |
| Direct3D 8 device | 86 | `GetIndices` | Implemented | `src/d3d.cpp:3577` `deviceGetIndices8` | Returns the bound index buffer and base vertex index with a COM reference |
| Direct3D 8 device | 87 | `CreatePixelShader` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 88 | `SetPixelShader` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 89 | `GetPixelShader` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 90 | `DeletePixelShader` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 91 | `SetPixelShaderConstant` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 92 | `GetPixelShaderConstant` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 93 | `GetPixelShaderFunction` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 94 | `DrawRectPatch` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 95 | `DrawTriPatch` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 device | 96 | `DeletePatch` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
### IDirect3DTexture8
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| Direct3D 8 textures | 0 | `QueryInterface` | Implemented | `src/d3d.cpp:1266` `textureQuery` | COM identity; supported IIDs share one refcount |
| Direct3D 8 textures | 1 | `AddRef` | Implemented | `src/d3d.cpp:158` `textureAddRef` | Shared software refcount |
| Direct3D 8 textures | 2 | `Release` | Implemented | `src/d3d.cpp:159` `textureRelease` | Shared software refcount |
| Direct3D 8 textures | 3 | `GetDevice` | Implemented | `src/d3d.cpp:6187` `textureGetDevice8` | Returns the owning device with a COM reference; E_FAIL when absent |
| Direct3D 8 textures | 4 | `SetPrivateData` | Implemented | `src/d3d.cpp:5173` `resourceSetPrivateData` | GUID-keyed CPU-side bytes; D3DSPD_IUNKNOWN AddRefs; null/zero-size clears |
| Direct3D 8 textures | 5 | `GetPrivateData` | Implemented | `src/d3d.cpp:5178` `resourceGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL, short buffer E_INVALIDARG with needed size |
| Direct3D 8 textures | 6 | `FreePrivateData` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 textures | 7 | `SetPriority` | Approximated | `src/d3d.cpp:6188` `textureSetPriority8` | No-op success; no CPU priority state |
| Direct3D 8 textures | 8 | `GetPriority` | Approximated | `src/d3d.cpp:6189` `textureGetPriority8` | Fixed zero priority |
| Direct3D 8 textures | 9 | `PreLoad` | Approximated | `src/d3d.cpp:6190` `texturePreLoad8` | No-op; no managed texture pool |
| Direct3D 8 textures | 10 | `GetType` | Approximated | `src/d3d.cpp:6191` `textureGetType8` | Fixed D3DRTYPE_TEXTURE |
| Direct3D 8 textures | 11 | `SetLOD` | Approximated | `src/d3d.cpp:6192` `textureSetLOD8` | No-op success; no LOD state |
| Direct3D 8 textures | 12 | `GetLOD` | Approximated | `src/d3d.cpp:6193` `textureGetLOD8` | Fixed zero LOD |
| Direct3D 8 textures | 13 | `GetLevelCount` | Approximated | `src/d3d.cpp:6194` `textureGetLevelCount8` | Fixed one mip level; no mip chain |
| Direct3D 8 textures | 14 | `GetLevelDesc` | Implemented | `src/d3d.cpp:6195` `textureGetLevelDesc8` | Returns the level-0 software surface desc; other levels rejected |
| Direct3D 8 textures | 15 | `GetSurfaceLevel` | Implemented | `src/d3d.cpp:1163` `textureGetLevel` | Returns a texture surface level face |
| Direct3D 8 textures | 16 | `LockRect` | Implemented | `src/d3d.cpp:6197` `textureLockRect8` | Locks level-0 software texture pixels |
| Direct3D 8 textures | 17 | `UnlockRect` | Implemented | `src/d3d.cpp:6198` `textureUnlockRect8` | Unlocks and uploads software pixels through the backend |
| Direct3D 8 textures | 18 | `AddDirtyRect` | Implemented | `src/d3d.cpp:6199` `textureAddDirtyRect8` | Uploads the whole software texture through the backend; dirty rect ignored |
### IDirect3DSurface8
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| Direct3D 8 texture surfaces | 0 | `QueryInterface` | Implemented | `src/d3d.cpp:4462` `surfaceQuery` | COM identity; supported IIDs share one refcount |
| Direct3D 8 texture surfaces | 1 | `AddRef` | Implemented | `src/d3d.cpp:4476` `surfaceAddRef` | Shared software refcount |
| Direct3D 8 texture surfaces | 2 | `Release` | Implemented | `src/d3d.cpp:4478` `surfaceRelease` | Shared software refcount |
| Direct3D 8 texture surfaces | 3 | `GetDevice` | Implemented | `src/d3d.cpp:6216` `surfaceGetDevice8` | Returns the owning device with a COM reference; E_FAIL when absent |
| Direct3D 8 texture surfaces | 4 | `SetPrivateData` | Implemented | `src/d3d.cpp:5182` `textureSurfaceSetPrivateData` | GUID-keyed CPU-side bytes; D3DSPD_IUNKNOWN AddRefs; null/zero-size clears |
| Direct3D 8 texture surfaces | 5 | `GetPrivateData` | Implemented | `src/d3d.cpp:5187` `textureSurfaceGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL, short buffer E_INVALIDARG with needed size |
| Direct3D 8 texture surfaces | 6 | `FreePrivateData` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 texture surfaces | 7 | `GetContainer` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 texture surfaces | 8 | `GetDesc` | Implemented | `src/d3d.cpp:1125` `surfaceGetDesc8` | Returns D3D8/D3D9 surface desc |
| Direct3D 8 texture surfaces | 9 | `LockRect` | Implemented | `src/d3d.cpp:1144` `surfaceLockRect` | Locks texture pixels |
| Direct3D 8 texture surfaces | 10 | `UnlockRect` | Implemented | `src/d3d.cpp:6220` `surfaceUnlockRect8` | Uploads the software texture through the backend |
### IDirect3DVertexBuffer8
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| Direct3D 8 vertex buffers | 0 | `QueryInterface` | Implemented | `src/d3d.cpp:1297` `bufferQuery` | COM identity; supported IIDs share one refcount |
| Direct3D 8 vertex buffers | 1 | `AddRef` | Implemented | `src/d3d.cpp:1287` `bufferAddRef` | Shared software refcount |
| Direct3D 8 vertex buffers | 2 | `Release` | Implemented | `src/d3d.cpp:1289` `bufferRelease` | Shared software refcount |
| Direct3D 8 vertex buffers | 3 | `GetDevice` | Implemented | `src/d3d.cpp:6238` `bufferGetDevice8` | Returns the owning device with a COM reference; E_FAIL when absent |
| Direct3D 8 vertex buffers | 4 | `SetPrivateData` | Implemented | `src/d3d.cpp:5193` `bufferSetPrivateData` | GUID-keyed CPU-side bytes; D3DSPD_IUNKNOWN AddRefs; null/zero-size clears |
| Direct3D 8 vertex buffers | 5 | `GetPrivateData` | Implemented | `src/d3d.cpp:5196` `bufferGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL, short buffer E_INVALIDARG with needed size |
| Direct3D 8 vertex buffers | 6 | `FreePrivateData` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 8 vertex buffers | 7 | `SetPriority` | Approximated | `src/d3d.cpp:6239` `bufferSetPriority8` | No-op success; no CPU priority state |
| Direct3D 8 vertex buffers | 8 | `GetPriority` | Approximated | `src/d3d.cpp:6240` `bufferGetPriority8` | Fixed zero priority |
| Direct3D 8 vertex buffers | 9 | `PreLoad` | Approximated | `src/d3d.cpp:6241` `bufferPreLoad8` | No-op; no managed buffer pool |
| Direct3D 8 vertex buffers | 10 | `GetType` | Implemented | `src/d3d.cpp:6242` `bufferGetType8` | Reports vertex/index type from the stored buffer format |
| Direct3D 8 vertex buffers | 11 | `Lock` | Implemented | `src/d3d.cpp:1319` `bufferLock89` | Locks vertex-buffer bytes |
| Direct3D 8 vertex buffers | 12 | `Unlock` | Implemented | `src/d3d.cpp:6246` `bufferUnlock8` | Uploads the software buffer through the backend |
| Direct3D 8 vertex buffers | 13 | `GetDesc` | Implemented | `src/d3d.cpp:6247` `bufferGetDesc8` | Returns stored format, type, size and FVF |
Source: `src/d3d.cpp`; per-API notes: `docs/FEATURE_MATRIX_D3D8.md`. D3D8 adapter, mode, multisample, depth-stencil and monitor queries answer from a fixed software configuration; no driver, GPU, monitor or WSI is queried, and `GetAdapterMonitor` returns `nullptr`. The `D3DADAPTER_IDENTIFIER8` mirror matches the x86_64 SDK layout.
### Exports
| API/interface | Method/slot | Status | Evidence | Gap note |
| --- | --- | --- | --- | --- |
| Direct3D 8 | `Direct3DCreate8` | Implemented | `src/d3d.cpp:1607` `Direct3DCreate8` | Creates a D3D8 shim object; sdkVersion ignored |
## Direct3D 9 — merged
Direct3D 9 landed at `6266573`; the GUID-keyed private data from `e966850` is reflected below. Evidence line numbers are approximate historical pointers.
D3D9 object, 119-slot device, texture, texture-surface, state-block and query vtables. Queries validate types and flags and return a serial-derived result for type 8 (EVENT); pixel shaders have no shim path.
### IDirect3D9
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| Direct3D 9 object | 0 | `QueryInterface` | Implemented | `src/d3d.cpp:163` `d3dQuery` | COM identity; supported IIDs share one refcount |
| Direct3D 9 object | 1 | `AddRef` | Implemented | `src/d3d.cpp:157` `d3dAddRef` | Shared software refcount |
| Direct3D 9 object | 2 | `Release` | Implemented | `src/d3d.cpp:177` `d3dRelease` | Shared software refcount |
| Direct3D 9 object | 3 | `RegisterSoftwareDevice` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 object | 4 | `GetAdapterCount` | Approximated | `src/d3d.cpp:185` `d3dAdapterCount` | Reports one adapter |
| Direct3D 9 object | 5 | `GetAdapterIdentifier` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 object | 6 | `GetAdapterModeCount` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 object | 7 | `EnumAdapterModes` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 object | 8 | `GetAdapterDisplayMode` | Approximated | `src/d3d.cpp:187` `d3dDisplayMode` | Fixed software display mode |
| Direct3D 9 object | 9 | `CheckDeviceType` | Approximated | `src/d3d.cpp:194` `d3dCheck` | Always succeeds without real format/type validation |
| Direct3D 9 object | 10 | `CheckDeviceFormat` | Approximated | `src/d3d.cpp:195` `d3dCheckFormat` | Always succeeds without real format/type validation |
| Direct3D 9 object | 11 | `CheckDeviceMultiSampleType` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 object | 12 | `CheckDepthStencilMatch` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 object | 13 | `CheckDeviceFormatConversion` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 object | 14 | `GetDeviceCaps` | Approximated | `src/d3d.cpp:207` `d3dGetCaps` | Zeroed caps prefix |
| Direct3D 9 object | 15 | `GetAdapterMonitor` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 object | 16 | `CreateDevice` | Implemented | `src/d3d.cpp:1407` `d3dCreateDevice89` | d3dCreateDevice89 builds the version-9 vtable and software backend |
### IDirect3DDevice9
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| Direct3D 9 device | 0 | `QueryInterface` | Implemented | `src/d3d.cpp:259` `deviceQuery` | COM identity; supported IIDs share one refcount |
| Direct3D 9 device | 1 | `AddRef` | Implemented | `src/d3d.cpp:257` `deviceAddRef` | Shared software refcount |
| Direct3D 9 device | 2 | `Release` | Implemented | `src/d3d.cpp:273` `deviceRelease` | Shared software refcount |
| Direct3D 9 device | 3 | `TestCooperativeLevel` | Approximated | `src/d3d.cpp:6062` `deviceTestCooperativeLevel9` | No-op success; no device-loss tracking |
| Direct3D 9 device | 4 | `GetAvailableTextureMem` | Approximated | `src/d3d.cpp:6063` `deviceAvailableTextureMem9` | Fixed 64 MiB software value |
| Direct3D 9 device | 5 | `EvictManagedResources` | Approximated | `src/d3d.cpp:6064` `deviceEvictResources9` | No-op success; no managed resource pool |
| Direct3D 9 device | 6 | `GetDirect3D` | Implemented | `src/d3d.cpp:285` `deviceGetD3D` | Returns the owning D3D object |
| Direct3D 9 device | 7 | `GetDeviceCaps` | Approximated | `src/d3d.cpp:208` `deviceGetCaps` | Zeroed caps prefix |
| Direct3D 9 device | 8 | `GetDisplayMode` | Approximated | `src/d3d.cpp:210` `deviceDisplayMode` | Fixed software display mode |
| Direct3D 9 device | 9 | `GetCreationParameters` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 10 | `SetCursorProperties` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 11 | `SetCursorPosition` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 12 | `ShowCursor` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 13 | `CreateAdditionalSwapChain` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 14 | `GetSwapChain` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 15 | `GetNumberOfSwapChains` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 16 | `Reset` | Implemented | `src/d3d.cpp:6068` `deviceReset9` | Resizes the CPU target, clears bindings and reinitializes the backend; no GPU reset |
| Direct3D 9 device | 17 | `Present` | Approximated | `src/d3d.cpp:6069` `devicePresent9` | Calls backend->present() and copies the front surface; offscreen/CPU path only, no WSI/window output |
| Direct3D 9 device | 18 | `GetBackBuffer` | Implemented | `src/d3d.cpp:4775` `deviceGetBackBuffer9` | Returns a CPU-mirror snapshot surface of the front buffer; only swap chain 0, buffer 0 and D3DFMT_UNKNOWN (0) accepted; no swap-chain/WSI behavior |
| Direct3D 9 device | 19 | `GetRasterStatus` | Unsupported | `src/d3d.cpp:4823` `deviceUnavailableIn2` | Wired but returns D3DERR_NOTAVAILABLE; no raster status |
| Direct3D 9 device | 20 | `SetDialogBoxMode` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 21 | `SetGammaRamp` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 22 | `GetGammaRamp` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 23 | `CreateTexture` | Implemented | `src/d3d.cpp:1196` `makeTexture9` | Creates a software texture object |
| Direct3D 9 device | 24 | `CreateVolumeTexture` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 25 | `CreateCubeTexture` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 26 | `CreateVertexBuffer` | Implemented | `src/d3d.cpp:1247` `makeVertexBuffer9` | Creates a software vertex buffer object |
| Direct3D 9 device | 27 | `CreateIndexBuffer` | Implemented | `src/d3d.cpp:4985` `makeIndexBuffer9` | Validates 16/32-bit format and creates/registers a software index buffer |
| Direct3D 9 device | 28 | `CreateRenderTarget` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 29 | `CreateDepthStencilSurface` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 30 | `UpdateSurface` | Implemented | `src/d3d.cpp:6080` `deviceUpdateSurface9` | Software blit plus backend texture update; no GPU copy |
| Direct3D 9 device | 31 | `UpdateTexture` | Implemented | `src/d3d.cpp:6081` `deviceUpdateTexture9` | Copies software pixels and uploads through the backend texture |
| Direct3D 9 device | 32 | `GetRenderTargetData` | Implemented | `src/d3d.cpp:6082` `deviceGetRenderTargetData9` | Copies the CPU render target; no GPU readback |
| Direct3D 9 device | 33 | `GetFrontBufferData` | Implemented | `src/d3d.cpp:6083` `deviceGetFrontBufferData9` | Copies the backend front surface into software pixels |
| Direct3D 9 device | 34 | `StretchRect` | Implemented | `src/d3d.cpp:6084` `deviceStretchRect9` | Software stretch blit plus backend texture update; no GPU blit |
| Direct3D 9 device | 35 | `ColorFill` | Implemented | `src/d3d.cpp:6085` `deviceColorFill9` | Fills software pixels and updates the backend texture |
| Direct3D 9 device | 36 | `CreateOffscreenPlainSurface` | Implemented | `src/d3d.cpp:6086` `deviceCreateOffscreenSurface9` | Creates and registers a software texture surface |
| Direct3D 9 device | 37 | `SetRenderTarget` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 38 | `GetRenderTarget` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 39 | `SetDepthStencilSurface` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 40 | `GetDepthStencilSurface` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 41 | `BeginScene` | Approximated | `src/d3d.cpp:294` `deviceBegin` | No-op scene begin/end |
| Direct3D 9 device | 42 | `EndScene` | Approximated | `src/d3d.cpp:295` `deviceEnd` | No-op scene begin/end |
| Direct3D 9 device | 43 | `Clear` | Implemented | `src/d3d.cpp:6093` `deviceClear9` | Software clear plus backend clear; no GPU semantics |
| Direct3D 9 device | 44 | `SetTransform` | Implemented | `src/d3d.cpp:336` `deviceSetTransform` | Stores/returns/multiplies transform matrices |
| Direct3D 9 device | 45 | `GetTransform` | Implemented | `src/d3d.cpp:345` `deviceGetTransform` | Stores/returns/multiplies transform matrices |
| Direct3D 9 device | 46 | `MultiplyTransform` | Implemented | `src/d3d.cpp:6096` `deviceMultiplyTransform9` | Stores/returns/multiplies transform matrices and syncs backend |
| Direct3D 9 device | 47 | `SetViewport` | Implemented | `src/d3d.cpp:416` `deviceSetViewport` | Stores/returns viewport |
| Direct3D 9 device | 48 | `GetViewport` | Implemented | `src/d3d.cpp:428` `deviceGetViewport` | Stores/returns viewport |
| Direct3D 9 device | 49 | `SetMaterial` | Implemented | `src/d3d.cpp:6099` `deviceSetMaterial9` | Stores/returns material and syncs backend |
| Direct3D 9 device | 50 | `GetMaterial` | Implemented | `src/d3d.cpp:6100` `deviceGetMaterial` | Returns stored material |
| Direct3D 9 device | 51 | `SetLight` | Implemented | `src/d3d.cpp:6101` `deviceSetLight9` | Stores point/spot/directional lights and syncs backend |
| Direct3D 9 device | 52 | `GetLight` | Implemented | `src/d3d.cpp:6102` `deviceGetLight` | Returns stored light |
| Direct3D 9 device | 53 | `LightEnable` | Implemented | `src/d3d.cpp:6103` `deviceLightEnable9` | Stores/returns light enable state and syncs backend |
| Direct3D 9 device | 54 | `GetLightEnable` | Implemented | `src/d3d.cpp:6104` `deviceGetLightEnable9` | Returns stored light enable state |
| Direct3D 9 device | 55 | `SetClipPlane` | Unsupported | `src/d3d.cpp:4823` `deviceUnavailableIn2` | Wired but returns D3DERR_NOTAVAILABLE; no clip planes |
| Direct3D 9 device | 56 | `GetClipPlane` | Unsupported | `src/d3d.cpp:4823` `deviceUnavailableIn2` | Wired but returns D3DERR_NOTAVAILABLE; no clip planes |
| Direct3D 9 device | 57 | `SetRenderState` | Implemented | `src/d3d.cpp:477` `deviceSetRenderState` | Stores/returns render state |
| Direct3D 9 device | 58 | `GetRenderState` | Implemented | `src/d3d.cpp:485` `deviceGetRenderState` | Stores/returns render state |
| Direct3D 9 device | 59 | `CreateStateBlock` | Approximated | `src/d3d.cpp:3250` `deviceCreateStateBlock9` | Full capture: render/stage states, FVF, transforms, lights, viewport, scissor, textures, sampler states and backend state |
| Direct3D 9 device | 60 | `BeginStateBlock` | Approximated | `src/d3d.cpp:653` `deviceBeginStateBlock9` | Captures render states, texture-stage states and FVF only |
| Direct3D 9 device | 61 | `EndStateBlock` | Approximated | `src/d3d.cpp:655` `deviceEndStateBlock9` | Captures render states, texture-stage states and FVF only |
| Direct3D 9 device | 62 | `SetClipStatus` | Implemented | `src/d3d.cpp:6112` `deviceSetClipStatus` | Stores/returns clip status |
| Direct3D 9 device | 63 | `GetClipStatus` | Implemented | `src/d3d.cpp:6113` `deviceGetClipStatus` | Stores/returns clip status |
| Direct3D 9 device | 64 | `GetTexture` | Implemented | `src/d3d.cpp:492` `deviceGetTexture` | Returns/sets texture stage binding |
| Direct3D 9 device | 65 | `SetTexture` | Implemented | `src/d3d.cpp:506` `deviceSetTexture` | Returns/sets texture stage binding |
| Direct3D 9 device | 66 | `GetTextureStageState` | Implemented | `src/d3d.cpp:544` `deviceGetTextureStageState` | Stores/returns texture-stage state |
| Direct3D 9 device | 67 | `SetTextureStageState` | Implemented | `src/d3d.cpp:537` `deviceSetTextureStageState` | Stores/returns texture-stage state |
| Direct3D 9 device | 68 | `GetSamplerState` | Implemented | `src/d3d.cpp:6118` `deviceGetSamplerState9` | Stores/returns sampler state |
| Direct3D 9 device | 69 | `SetSamplerState` | Implemented | `src/d3d.cpp:6119` `deviceSetSamplerState9` | Stores/returns sampler state and syncs backend |
| Direct3D 9 device | 70 | `ValidateDevice` | Approximated | `src/d3d.cpp:6120` `deviceValidateDevice9` | Always reports one pass without GPU validation |
| Direct3D 9 device | 71 | `SetPaletteEntries` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 72 | `GetPaletteEntries` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 73 | `SetCurrentTexturePalette` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 74 | `GetCurrentTexturePalette` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 75 | `SetScissorRect` | Implemented | `src/d3d.cpp:6121` `deviceSetScissorRect9` | Stores the scissor rect and syncs backend; no GPU scissor validation |
| Direct3D 9 device | 76 | `GetScissorRect` | Implemented | `src/d3d.cpp:6122` `deviceGetScissorRect9` | Returns stored scissor rect |
| Direct3D 9 device | 77 | `SetSoftwareVertexProcessing` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 78 | `GetSoftwareVertexProcessing` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 79 | `SetNPatchMode` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 80 | `GetNPatchMode` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 81 | `DrawPrimitive` | Implemented | `src/d3d.cpp:976` `deviceDrawPrimitive` | FVF-decoded software draw path |
| Direct3D 9 device | 82 | `DrawIndexedPrimitive` | Implemented | `src/d3d.cpp:4347` `deviceDrawIndexedPrimitive9` | Decodes 16/32-bit bound indices, validates ranges and submits an indexed software draw |
| Direct3D 9 device | 83 | `DrawPrimitiveUP` | Implemented | `src/d3d.cpp:992` `deviceDrawPrimitiveUP` | FVF-decoded software draw path |
| Direct3D 9 device | 84 | `DrawIndexedPrimitiveUP` | Implemented | `src/d3d.cpp:4388` `deviceDrawIndexedPrimitiveUP9` | Decodes user-pointer indices, validates ranges and submits an indexed software draw |
| Direct3D 9 device | 85 | `ProcessVertices` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 86 | `CreateVertexDeclaration` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 87 | `SetVertexDeclaration` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 88 | `GetVertexDeclaration` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 89 | `SetFVF` | Implemented | `src/d3d.cpp:525` `deviceSetFVF` | Stores/returns FVF |
| Direct3D 9 device | 90 | `GetFVF` | Implemented | `src/d3d.cpp:530` `deviceGetFVF` | Stores/returns FVF |
| Direct3D 9 device | 91 | `CreateVertexShader` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 92 | `SetVertexShader` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 93 | `GetVertexShader` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 94 | `SetVertexShaderConstantF` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 95 | `GetVertexShaderConstantF` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 96 | `SetVertexShaderConstantI` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 97 | `GetVertexShaderConstantI` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 98 | `SetVertexShaderConstantB` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 99 | `GetVertexShaderConstantB` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 100 | `SetStreamSource` | Implemented | `src/d3d.cpp:828` `deviceSetStreamSource9` | Binds stream source for draw path |
| Direct3D 9 device | 101 | `GetStreamSource` | Implemented | `src/d3d.cpp:6143` `deviceGetStreamSource9` | Returns the bound stream source with offset, stride and a COM reference |
| Direct3D 9 device | 102 | `SetStreamSourceFreq` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 103 | `GetStreamSourceFreq` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 104 | `SetIndices` | Implemented | `src/d3d.cpp:6144` `deviceSetIndices9` | Validates and stores the bound index buffer |
| Direct3D 9 device | 105 | `GetIndices` | Implemented | `src/d3d.cpp:6145` `deviceGetIndices9` | Returns the bound index buffer with a COM reference |
| Direct3D 9 device | 106 | `CreatePixelShader` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 107 | `SetPixelShader` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 108 | `GetPixelShader` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 109 | `SetPixelShaderConstantF` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 110 | `GetPixelShaderConstantF` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 111 | `SetPixelShaderConstantI` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 112 | `GetPixelShaderConstantI` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 113 | `SetPixelShaderConstantB` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 114 | `GetPixelShaderConstantB` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 115 | `DrawRectPatch` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 116 | `DrawTriPatch` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 117 | `DeletePatch` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 device | 118 | `CreateQuery` | Implemented | `src/d3d.cpp:727` `deviceCreateQuery9` | Explicit setter in initVtables |
### IDirect3DTexture9
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| Direct3D 9 textures | 0 | `QueryInterface` | Implemented | `src/d3d.cpp:1266` `textureQuery` | COM identity; supported IIDs share one refcount |
| Direct3D 9 textures | 1 | `AddRef` | Implemented | `src/d3d.cpp:158` `textureAddRef` | Shared software refcount |
| Direct3D 9 textures | 2 | `Release` | Implemented | `src/d3d.cpp:159` `textureRelease` | Shared software refcount |
| Direct3D 9 textures | 3 | `GetDevice` | Implemented | `src/d3d.cpp:6200` `textureGetDevice9` | Returns the owning device with a COM reference; E_FAIL when absent |
| Direct3D 9 textures | 4 | `SetPrivateData` | Implemented | `src/d3d.cpp:5173` `resourceSetPrivateData` | GUID-keyed CPU-side bytes; D3DSPD_IUNKNOWN AddRefs; null/zero-size clears |
| Direct3D 9 textures | 5 | `GetPrivateData` | Implemented | `src/d3d.cpp:5178` `resourceGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL, short buffer E_INVALIDARG with needed size |
| Direct3D 9 textures | 6 | `FreePrivateData` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 textures | 7 | `SetPriority` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 textures | 8 | `GetPriority` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 textures | 9 | `PreLoad` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 textures | 10 | `GetType` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 textures | 11 | `SetLOD` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 textures | 12 | `GetLOD` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 textures | 13 | `GetLevelCount` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 textures | 14 | `SetAutoGenFilterType` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 textures | 15 | `GetAutoGenFilterType` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 textures | 16 | `GenerateMipSubLevels` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 textures | 17 | `GetLevelDesc` | Implemented | `src/d3d.cpp:6201` `textureGetLevelDesc9` | Returns the level-0 software surface desc; other levels rejected |
| Direct3D 9 textures | 18 | `GetSurfaceLevel` | Implemented | `src/d3d.cpp:1163` `textureGetLevel` | Returns a texture surface level face |
| Direct3D 9 textures | 19 | `LockRect` | Implemented | `src/d3d.cpp:6203` `textureLockRect9` | Locks level-0 software texture pixels |
| Direct3D 9 textures | 20 | `UnlockRect` | Implemented | `src/d3d.cpp:6204` `textureUnlockRect9` | Unlocks and uploads the software texture through the backend |
| Direct3D 9 textures | 21 | `AddDirtyRect` | Implemented | `src/d3d.cpp:6205` `textureAddDirtyRect9` | Uploads the software texture through the backend; dirty rect ignored |
### IDirect3DSurface9
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| Direct3D 9 texture surfaces | 0 | `QueryInterface` | Implemented | `src/d3d.cpp:4462` `surfaceQuery` | COM identity; supported IIDs share one refcount |
| Direct3D 9 texture surfaces | 1 | `AddRef` | Implemented | `src/d3d.cpp:4476` `surfaceAddRef` | Shared software refcount |
| Direct3D 9 texture surfaces | 2 | `Release` | Implemented | `src/d3d.cpp:4478` `surfaceRelease` | Shared software refcount |
| Direct3D 9 texture surfaces | 3 | `GetDevice` | Implemented | `src/d3d.cpp:6217` `surfaceGetDevice9` | Returns the owning device with a COM reference; E_FAIL when absent |
| Direct3D 9 texture surfaces | 4 | `SetPrivateData` | Implemented | `src/d3d.cpp:5182` `textureSurfaceSetPrivateData` | GUID-keyed CPU-side bytes; D3DSPD_IUNKNOWN AddRefs; null/zero-size clears |
| Direct3D 9 texture surfaces | 5 | `GetPrivateData` | Implemented | `src/d3d.cpp:5187` `textureSurfaceGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL, short buffer E_INVALIDARG with needed size |
| Direct3D 9 texture surfaces | 6 | `FreePrivateData` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 texture surfaces | 7 | `SetPriority` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 texture surfaces | 8 | `GetPriority` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 texture surfaces | 9 | `PreLoad` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 texture surfaces | 10 | `GetType` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 texture surfaces | 11 | `GetContainer` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 texture surfaces | 12 | `GetDesc` | Implemented | `src/d3d.cpp:1135` `surfaceGetDesc9` | Returns D3D8/D3D9 surface desc |
| Direct3D 9 texture surfaces | 13 | `LockRect` | Implemented | `src/d3d.cpp:1144` `surfaceLockRect` | Locks texture pixels |
| Direct3D 9 texture surfaces | 14 | `UnlockRect` | Implemented | `src/d3d.cpp:6223` `surfaceUnlockRect9` | Unlocks and uploads the software texture through the backend |
| Direct3D 9 texture surfaces | 15 | `GetDC` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| Direct3D 9 texture surfaces | 16 | `ReleaseDC` | Unsupported | `src/d3d.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
### IDirect3DStateBlock9
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| Direct3D 9 state blocks | 0 | `QueryInterface` | Implemented | `src/d3d.cpp:667` `stateBlockQuery` | COM identity; supported IIDs share one refcount |
| Direct3D 9 state blocks | 1 | `AddRef` | Implemented | `src/d3d.cpp:160` `stateBlockAddRef` | Shared software refcount |
| Direct3D 9 state blocks | 2 | `Release` | Implemented | `src/d3d.cpp:686` `stateBlockRelease` | Shared software refcount |
| Direct3D 9 state blocks | 3 | `GetDevice` | Implemented | `src/d3d.cpp:699` `stateBlockGetDevice` | Returns owning device from state block/query |
| Direct3D 9 state blocks | 4 | `Capture` | Approximated | `src/d3d.cpp:3320` `stateBlockCapture` | Captures full D3D9 state, including transforms, lights, viewport, scissor, textures and backend state |
| Direct3D 9 state blocks | 5 | `Apply` | Approximated | `src/d3d.cpp:3331` `stateBlockApply` | Restores full D3D9 state, including backend state |
### IDirect3DQuery9
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| Direct3D 9 queries | 0 | `QueryInterface` | Implemented | `src/d3d.cpp:741` `queryQuery` | COM identity; supported IIDs share one refcount |
| Direct3D 9 queries | 1 | `AddRef` | Implemented | `src/d3d.cpp:161` `queryAddRef` | Shared software refcount |
| Direct3D 9 queries | 2 | `Release` | Implemented | `src/d3d.cpp:760` `queryRelease` | Shared software refcount |
| Direct3D 9 queries | 3 | `GetDevice` | Implemented | `src/d3d.cpp:773` `queryGetDevice` | Returns owning device from state block/query |
| Direct3D 9 queries | 4 | `GetType` | Approximated | `src/d3d.cpp:785` `queryGetType` | Returns the type validated at `CreateQuery` |
| Direct3D 9 queries | 5 | `GetDataSize` | Approximated | `src/d3d.cpp:790` `queryGetDataSize` | Returns the size for the validated stored type |
| Direct3D 9 queries | 6 | `Issue` | Approximated | `src/d3d.cpp:795` `queryIssue` | Accepts flags 1 (begin) and 2 (end); other flags return `D3DERR_INVALIDCALL` |
| Direct3D 9 queries | 7 | `GetData` | Approximated | `src/d3d.cpp:803` `queryGetData` | Rejects invalid flags; type 8 (EVENT) returns a result derived from the device event serial, other types return `D3DERR_NOTAVAILABLE` |
### Exports
| API/interface | Method/slot | Status | Evidence | Gap note |
| --- | --- | --- | --- | --- |
| Direct3D 9 | `Direct3DCreate9` | Implemented | `src/d3d.cpp:1616` `Direct3DCreate9` | Creates a D3D9 shim object; sdkVersion ignored |
## Direct3D 10 — merged
Source: `src/d3d10.cpp`; per-API notes: `docs/FEATURE_MATRIX_D3D10.md`. Private data is implemented as CPU-side GUID-keyed shim storage on the device, swapchain, resources, views and states; device slots 66-68 are wired to the same helpers. Stub rows remain `Unsupported` or `Hardware-only` where correct semantics need GPU/driver/WSI.
D3D10 device, DXGI swapchain, buffer, Texture2D, RTV/DSV/SRV and four state-object vtables. D3D10 stubs are generated by fillSlots with void, UINT-zero or E_NOTIMPL returns; all three are recorded as gaps below.
### ID3D10Device
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D10 device | 0 | `QueryInterface` | Implemented | `src/d3d.cpp:259` `deviceQuery` | COM identity; supported IIDs share one refcount |
| D3D10 device | 1 | `AddRef` | Implemented | `src/d3d.cpp:257` `deviceAddRef` | Shared software refcount |
| D3D10 device | 2 | `Release` | Implemented | `src/d3d.cpp:273` `deviceRelease` | Shared software refcount |
| D3D10 device | 3 | `VSSetConstantBuffers` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 4 | `PSSetShaderResources` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 5 | `PSSetShader` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 6 | `PSSetSamplers` | Approximated | `src/d3d10.cpp:1254` `devicePSSetSamplers` | Stores sampler objects for 16 slots; slot 0 filter and addressU reach BackendState; no texture sampling |
| D3D10 device | 7 | `VSSetShader` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 8 | `DrawIndexed` | Implemented | `src/d3d10.cpp:1129` `deviceDrawIndexed` | Decodes 16/32-bit indices and draws through Backend; fixed vertex layout and back-buffer RTV only |
| D3D10 device | 9 | `Draw` | Implemented | `src/d3d10.cpp:1119` `deviceDraw` | Builds vertices from bound slot 0 and draws through Backend; fixed BackendVertex layout only |
| D3D10 device | 10 | `PSSetConstantBuffers` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 11 | `IASetInputLayout` | Approximated | `src/d3d10.cpp:1101` `deviceIASetInputLayout` | Stores the layout object only; vertex decoding remains fixed |
| D3D10 device | 12 | `IASetVertexBuffers` | Implemented | `src/d3d10.cpp:1085` `deviceIASetVertexBuffers` | Stores buffers, strides and offsets for up to 16 slots; draw path reads slot 0 only |
| D3D10 device | 13 | `IASetIndexBuffer` | Implemented | `src/d3d10.cpp:1095` `deviceIASetIndexBuffer` | Stores buffer, format and offset for DrawIndexed |
| D3D10 device | 14 | `DrawIndexedInstanced` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 15 | `DrawInstanced` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 16 | `GSSetConstantBuffers` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 17 | `GSSetShader` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 18 | `IASetPrimitiveTopology` | Implemented | `src/d3d10.cpp:1082` `deviceIASetPrimitiveTopology` | Stores topology translated for Draw/DrawIndexed; unsupported values fall back on draw |
| D3D10 device | 19 | `VSSetShaderResources` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 20 | `VSSetSamplers` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 21 | `SetPredication` | Hardware-only | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Correct behavior needs GPU/driver/WSI; no backend at this commit |
| D3D10 device | 22 | `GSSetShaderResources` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 23 | `GSSetSamplers` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 24 | `OMSetRenderTargets` | Approximated | `src/d3d10.cpp:1044` `deviceOMSetRenderTargets` | Stores RTVs/DSV with retained handles; draws require a back-buffer RTV and ignore depth-stencil |
| D3D10 device | 25 | `OMSetBlendState` | Approximated | `src/d3d10.cpp:1071` `deviceOMSetBlendState` | Stores state and maps supported blend ops; blend factor and sample mask are not applied |
| D3D10 device | 26 | `OMSetDepthStencilState` | Approximated | `src/d3d10.cpp:1077` `deviceOMSetDepthStencilState` | Maps depth enable/write only; stencil ops and stencil ref are not applied |
| D3D10 device | 27 | `SOSetTargets` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 28 | `DrawAuto` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 29 | `RSSetState` | Approximated | `src/d3d10.cpp:1054` `deviceRSSetState` | Maps cull mode and scissor enable only; fill mode and depth bias ignored |
| D3D10 device | 30 | `RSSetViewports` | Implemented | `src/d3d10.cpp:1058` `deviceRSSetViewports` | Stores up to 16 viewports; first viewport is mapped to BackendState |
| D3D10 device | 31 | `RSSetScissorRects` | Implemented | `src/d3d10.cpp:1063` `deviceRSSetScissorRects` | Stores up to 16 rects; first rect is mapped when scissor is enabled |
| D3D10 device | 32 | `CopySubresourceRegion` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 33 | `CopyResource` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 34 | `UpdateSubresource` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 35 | `ClearRenderTargetView` | Implemented | `src/d3d10.cpp:722` `deviceClearRenderTargetView` | Software render-target clear |
| D3D10 device | 36 | `ClearDepthStencilView` | Approximated | `src/d3d10.cpp:737` `deviceClearDepthStencilView` | No depth-stencil buffer; clear is a no-op |
| D3D10 device | 37 | `GenerateMips` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 38 | `ResolveSubresource` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 39 | `VSGetConstantBuffers` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 40 | `PSGetShaderResources` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 41 | `PSGetShader` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 42 | `PSGetSamplers` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 43 | `VSGetShader` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 44 | `PSGetConstantBuffers` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 45 | `IAGetInputLayout` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 46 | `IAGetVertexBuffers` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 47 | `IAGetIndexBuffer` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 48 | `GSGetConstantBuffers` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 49 | `GSGetShader` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 50 | `IAGetPrimitiveTopology` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 51 | `VSGetShaderResources` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 52 | `VSGetSamplers` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 53 | `GetPredication` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 54 | `GSGetShaderResources` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 55 | `GSGetSamplers` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 56 | `OMGetRenderTargets` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 57 | `OMGetBlendState` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 58 | `OMGetDepthStencilState` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 59 | `SOGetTargets` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 60 | `RSGetState` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 61 | `RSGetViewports` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 62 | `RSGetScissorRects` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 63 | `GetDeviceRemovedReason` | Approximated | `src/d3d10.cpp:825` `deviceGetDeviceRemovedReason` | Always reports no device removal |
| D3D10 device | 64 | `SetExceptionMode` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 65 | `GetExceptionMode` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 66 | `GetPrivateData` | Implemented | `src/d3d10.cpp:1193` `deviceGetPrivateData` | Reads GUID-keyed CPU shim bytes; null data queries size |
| D3D10 device | 67 | `SetPrivateData` | Implemented | `src/d3d10.cpp:1187` `deviceSetPrivateData` | Copies bytes or clears the entry for null data with size 0 |
| D3D10 device | 68 | `SetPrivateDataInterface` | Implemented | `src/d3d10.cpp:1190` `deviceSetPrivateDataInterface` | Stores an AddRef'd shim interface or clears the entry |
| D3D10 device | 69 | `ClearState` | Approximated | `src/d3d10.cpp:1482` `deviceClearState`; `1550` vtbl | Resets shim `DeviceState` only; no real GPU/backend state reset. |
| D3D10 device | 70 | `Flush` | Approximated | `src/d3d10.cpp:1486` `deviceFlush`; `1551` vtbl | Explicit no-op because replay is synchronous; no GPU timeline is modeled. |
| D3D10 device | 71 | `CreateBuffer` | Implemented | `src/d3d10.cpp:739` `deviceCreateBuffer` | Creates a limited software D3D11 buffer |
| D3D10 device | 72 | `CreateTexture1D` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 73 | `CreateTexture2D` | Implemented | `src/d3d10.cpp:750` `deviceCreateTexture2D` | Creates a limited RGBA8 D3D11 Texture2D |
| D3D10 device | 74 | `CreateTexture3D` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 75 | `CreateShaderResourceView` | Implemented | `src/d3d10.cpp:790` `deviceCreateShaderResourceView` | Creates a render-target or shader-resource view face |
| D3D10 device | 76 | `CreateRenderTargetView` | Implemented | `src/d3d10.cpp:770` `deviceCreateRenderTargetView` | Creates a render-target or shader-resource view face |
| D3D10 device | 77 | `CreateDepthStencilView` | Implemented | `src/d3d10.cpp:780` `deviceCreateDepthStencilView` | Creates an RTV/DSV/SRV face for a shim resource |
| D3D10 device | 78 | `CreateInputLayout` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 79 | `CreateVertexShader` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 80 | `CreateGeometryShader` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 81 | `CreateGeometryShaderWithStreamOutput` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 82 | `CreatePixelShader` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 83 | `CreateBlendState` | Approximated | `src/d3d10.cpp:800` `deviceCreateBlendState` | State object created; desc contents ignored |
| D3D10 device | 84 | `CreateDepthStencilState` | Approximated | `src/d3d10.cpp:806` `deviceCreateDepthStencilState` | State object created; desc contents ignored |
| D3D10 device | 85 | `CreateRasterizerState` | Approximated | `src/d3d10.cpp:812` `deviceCreateRasterizerState` | State object created; desc contents ignored |
| D3D10 device | 86 | `CreateSamplerState` | Approximated | `src/d3d10.cpp:818` `deviceCreateSamplerState` | State object created; desc contents ignored |
| D3D10 device | 87 | `CreateQuery` | Hardware-only | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Correct behavior needs GPU/driver/WSI; no backend at this commit |
| D3D10 device | 88 | `CreatePredicate` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 89 | `CreateCounter` | Hardware-only | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Correct behavior needs GPU/driver/WSI; no backend at this commit |
| D3D10 device | 90 | `CheckFormatSupport` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 91 | `CheckMultisampleQualityLevels` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 92 | `CheckCounterInfo` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 93 | `CheckCounter` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 94 | `GetCreationFlags` | Approximated | `src/d3d10.cpp:1276` `deviceGetCreationFlags` | Always returns 0; creation flags are ignored |
| D3D10 device | 95 | `OpenSharedResource` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 96 | `SetTextFilterSize` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
| D3D10 device | 97 | `GetTextFilterSize` | Unsupported | `src/d3d10.cpp:fillSlots/hstubFor/vstubFor/ustubFor` | Arity-correct stub; no shim behavior |
### IDXGISwapChain
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| DXGI swapchain | 0 | `QueryInterface` | Implemented | `src/d3d10.cpp:137` `swapChainQuery` | COM identity; supported IIDs share one refcount |
| DXGI swapchain | 1 | `AddRef` | Implemented | `src/d3d10.cpp:104` `swapChainAddRef` | Shared software refcount |
| DXGI swapchain | 2 | `Release` | Implemented | `src/d3d10.cpp:105` `swapChainRelease` | Shared software refcount |
| DXGI swapchain | 3 | `SetPrivateData` | Implemented | `src/d3d10.cpp:1175` `swapChainSetPrivateData` | GUID-keyed CPU-side bytes copied; null data with zero size clears the tag |
| DXGI swapchain | 4 | `SetPrivateDataInterface` | Implemented | `src/d3d10.cpp:1178` `swapChainSetPrivateDataInterface` | AddRefs the stored interface; released on replacement/clear/destruction |
| DXGI swapchain | 5 | `GetPrivateData` | Implemented | `src/d3d10.cpp:1181` `swapChainGetPrivateData` | GUID-keyed CPU-side bytes; absent tag and interface-as-bytes E_FAIL |
| DXGI swapchain | 6 | `GetParent` | Unsupported | `src/d3d10.cpp:fillSlots/vstubFor/hstubFor` | Arity-correct stub; no shim behavior |
| DXGI swapchain | 7 | `GetDevice` | Implemented | `src/d3d10.cpp:856` `swapChainGetDevice` | Returns the owning D3D10 device |
| DXGI swapchain | 8 | `Present` | Approximated | `src/d3d10.cpp:swapChainPresent` | Presents the swapchain's explicit render target, updates the CPU mirror, and uses the Windows Software backend's GDI HWND blit when an output window is supplied; no GPU presentation, DXGI WSI or VSync |
| DXGI swapchain | 9 | `GetBuffer` | Implemented | `src/d3d10.cpp:839` `swapChainGetBuffer` | Returns a resource face for the swapchain buffer |
| DXGI swapchain | 10 | `SetFullscreenState` | Unsupported | `src/d3d10.cpp:fillSlots/vstubFor/hstubFor` | Arity-correct stub; no shim behavior |
| DXGI swapchain | 11 | `GetFullscreenState` | Unsupported | `src/d3d10.cpp:fillSlots/vstubFor/hstubFor` | Arity-correct stub; no shim behavior |
| DXGI swapchain | 12 | `GetDesc` | Implemented | `src/d3d10.cpp:849` `swapChainGetDesc` | Returns fixed swapchain desc |
| DXGI swapchain | 13 | `ResizeBuffers` | Approximated | `src/d3d10.cpp:swapChainResizeBuffers` | Resizes the single explicit backbuffer target for the supported buffer-count/format/flag subset; rejects mapped or externally retained buffers |
| DXGI swapchain | 14 | `ResizeTarget` | Unsupported | `src/d3d10.cpp:fillSlots/vstubFor/hstubFor` | Arity-correct stub; no shim behavior |
| DXGI swapchain | 15 | `GetContainingOutput` | Unsupported | `src/d3d10.cpp:fillSlots/vstubFor/hstubFor` | Arity-correct stub; no shim behavior |
| DXGI swapchain | 16 | `GetFrameStatistics` | Hardware-only | `src/d3d10.cpp:fillSlots/vstubFor/hstubFor` | Correct behavior needs GPU/driver/WSI; no backend at this commit |
| DXGI swapchain | 17 | `GetLastPresentCount` | Unsupported | `src/d3d10.cpp:fillSlots/vstubFor/hstubFor` | Arity-correct stub; no shim behavior |
### ID3D10Buffer
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D10 buffer | 0 | `QueryInterface` | Implemented | `src/d3d.cpp:1297` `bufferQuery` | COM identity; supported IIDs share one refcount |
| D3D10 buffer | 1 | `AddRef` | Implemented | `src/d3d.cpp:1287` `bufferAddRef` | Shared software refcount |
| D3D10 buffer | 2 | `Release` | Implemented | `src/d3d.cpp:1289` `bufferRelease` | Shared software refcount |
| D3D10 buffer | 3 | `GetDevice` | Implemented | `src/d3d10.cpp:642` `bufferGetDevice` | Returns owning device from resource/view/state |
| D3D10 buffer | 4 | `GetPrivateData` | Implemented | `src/d3d10.cpp:1151` `bufferGetPrivateData` | GUID-keyed CPU-side bytes; absent tag and interface-as-bytes E_FAIL |
| D3D10 buffer | 5 | `SetPrivateData` | Implemented | `src/d3d10.cpp:1145` `bufferSetPrivateData` | GUID-keyed CPU-side bytes copied; null data with zero size clears the tag |
| D3D10 buffer | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d10.cpp:1148` `bufferSetPrivateDataInterface` | AddRefs the stored interface; released on replacement/clear/destruction |
| D3D10 buffer | 7 | `GetType` | Unsupported | `src/d3d10.cpp:fillSlots/vstubFor/hstubFor` | Arity-correct stub; no shim behavior |
| D3D10 buffer | 8 | `SetEvictionPriority` | Unsupported | `src/d3d10.cpp:fillSlots/vstubFor/hstubFor` | Arity-correct stub; no shim behavior |
| D3D10 buffer | 9 | `GetEvictionPriority` | Unsupported | `src/d3d10.cpp:fillSlots/vstubFor/hstubFor` | Arity-correct stub; no shim behavior |
| D3D10 buffer | 10 | `Map` | Implemented | `src/d3d10.cpp:698` `bufferMap` | Maps shim resource bytes via D3D10_MAP |
| D3D10 buffer | 11 | `Unmap` | Approximated | `src/d3d10.cpp:707` `bufferUnmap` | Uploads mapped bytes via Backend::updateBuffer when a backend handle exists; CPU-side mapping only |
| D3D10 buffer | 12 | `GetDesc` | Implemented | `src/d3d10.cpp:692` `bufferGetDesc` | Returns stored D3D11 buffer/texture desc |
### ID3D10Texture2D
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D10 Texture2D | 0 | `QueryInterface` | Implemented | `src/d3d.cpp:1266` `textureQuery` | COM identity; supported IIDs share one refcount |
| D3D10 Texture2D | 1 | `AddRef` | Implemented | `src/d3d.cpp:158` `textureAddRef` | Shared software refcount |
| D3D10 Texture2D | 2 | `Release` | Implemented | `src/d3d.cpp:159` `textureRelease` | Shared software refcount |
| D3D10 Texture2D | 3 | `GetDevice` | Implemented | `src/d3d10.cpp:633` `textureGetDevice` | Returns owning device from resource/view/state |
| D3D10 Texture2D | 4 | `GetPrivateData` | Implemented | `src/d3d10.cpp:1141` `textureGetPrivateData` | GUID-keyed CPU-side bytes; absent tag and interface-as-bytes E_FAIL |
| D3D10 Texture2D | 5 | `SetPrivateData` | Implemented | `src/d3d10.cpp:1135` `textureSetPrivateData` | GUID-keyed CPU-side bytes copied; null data with zero size clears the tag |
| D3D10 Texture2D | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d10.cpp:1138` `textureSetPrivateDataInterface` | AddRefs the stored interface; released on replacement/clear/destruction |
| D3D10 Texture2D | 7 | `GetType` | Unsupported | `src/d3d10.cpp:fillSlots/vstubFor/hstubFor` | Arity-correct stub; no shim behavior |
| D3D10 Texture2D | 8 | `SetEvictionPriority` | Unsupported | `src/d3d10.cpp:fillSlots/vstubFor/hstubFor` | Arity-correct stub; no shim behavior |
| D3D10 Texture2D | 9 | `GetEvictionPriority` | Unsupported | `src/d3d10.cpp:fillSlots/vstubFor/hstubFor` | Arity-correct stub; no shim behavior |
| D3D10 Texture2D | 10 | `Map` | Implemented | `src/d3d10.cpp:675` `textureMap` | Maps shim resource bytes via D3D10_MAP |
| D3D10 Texture2D | 11 | `Unmap` | Approximated | `src/d3d10.cpp:690` `textureUnmap` | Uploads mapped pixels via Backend::updateTexture when a backend handle exists; CPU-side mapping only |
| D3D10 Texture2D | 12 | `GetDesc` | Implemented | `src/d3d10.cpp:669` `textureGetDesc` | Returns stored D3D11 buffer/texture desc |
### ID3D10RenderTargetView
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D10 RTV | 0 | `QueryInterface` | Implemented | `src/d3d10.cpp:222` `viewQuery` | COM identity; supported IIDs share one refcount |
| D3D10 RTV | 1 | `AddRef` | Implemented | `src/d3d10.cpp:110` `viewAddRef` | Shared software refcount |
| D3D10 RTV | 2 | `Release` | Implemented | `src/d3d10.cpp:111` `viewRelease` | Shared software refcount |
| D3D10 RTV | 3 | `GetDevice` | Implemented | `src/d3d10.cpp:651` `viewGetDevice` | Returns owning device from resource/view/state |
| D3D10 RTV | 4 | `GetPrivateData` | Implemented | `src/d3d10.cpp:1161` `viewGetPrivateData` | GUID-keyed CPU-side bytes; absent tag and interface-as-bytes E_FAIL |
| D3D10 RTV | 5 | `SetPrivateData` | Implemented | `src/d3d10.cpp:1155` `viewSetPrivateData` | GUID-keyed CPU-side bytes copied; null data with zero size clears the tag |
| D3D10 RTV | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d10.cpp:1158` `viewSetPrivateDataInterface` | AddRefs the stored interface; released on replacement/clear/destruction |
| D3D10 RTV | 7 | `GetResource` | Implemented | `src/d3d10.cpp:709` `viewGetResource` | Returns the resource behind a view |
| D3D10 RTV | 8 | `GetDesc` | Approximated | `src/d3d10.cpp:718` `viewGetDesc` | Copies stored view desc bytes; no GPU view semantics |
### ID3D10DepthStencilView
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D10 DSV | 0 | `QueryInterface` | Implemented | `src/d3d10.cpp:222` `viewQuery` | COM identity; supported IIDs share one refcount |
| D3D10 DSV | 1 | `AddRef` | Implemented | `src/d3d10.cpp:110` `viewAddRef` | Shared software refcount |
| D3D10 DSV | 2 | `Release` | Implemented | `src/d3d10.cpp:111` `viewRelease` | Shared software refcount |
| D3D10 DSV | 3 | `GetDevice` | Implemented | `src/d3d10.cpp:651` `viewGetDevice` | Returns owning device from resource/view/state |
| D3D10 DSV | 4 | `GetPrivateData` | Implemented | `src/d3d10.cpp:1161` `viewGetPrivateData` | GUID-keyed CPU-side bytes; absent tag and interface-as-bytes E_FAIL |
| D3D10 DSV | 5 | `SetPrivateData` | Implemented | `src/d3d10.cpp:1155` `viewSetPrivateData` | GUID-keyed CPU-side bytes copied; null data with zero size clears the tag |
| D3D10 DSV | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d10.cpp:1158` `viewSetPrivateDataInterface` | AddRefs the stored interface; released on replacement/clear/destruction |
| D3D10 DSV | 7 | `GetResource` | Implemented | `src/d3d10.cpp:709` `viewGetResource` | Returns the resource behind a view |
| D3D10 DSV | 8 | `GetDesc` | Approximated | `src/d3d10.cpp:718` `viewGetDesc` | Copies stored view desc bytes; no GPU view semantics |
### ID3D10ShaderResourceView
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D10 SRV | 0 | `QueryInterface` | Implemented | `src/d3d10.cpp:222` `viewQuery` | COM identity; supported IIDs share one refcount |
| D3D10 SRV | 1 | `AddRef` | Implemented | `src/d3d10.cpp:110` `viewAddRef` | Shared software refcount |
| D3D10 SRV | 2 | `Release` | Implemented | `src/d3d10.cpp:111` `viewRelease` | Shared software refcount |
| D3D10 SRV | 3 | `GetDevice` | Implemented | `src/d3d10.cpp:651` `viewGetDevice` | Returns owning device from resource/view/state |
| D3D10 SRV | 4 | `GetPrivateData` | Implemented | `src/d3d10.cpp:1161` `viewGetPrivateData` | GUID-keyed CPU-side bytes; absent tag and interface-as-bytes E_FAIL |
| D3D10 SRV | 5 | `SetPrivateData` | Implemented | `src/d3d10.cpp:1155` `viewSetPrivateData` | GUID-keyed CPU-side bytes copied; null data with zero size clears the tag |
| D3D10 SRV | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d10.cpp:1158` `viewSetPrivateDataInterface` | AddRefs the stored interface; released on replacement/clear/destruction |
| D3D10 SRV | 7 | `GetResource` | Implemented | `src/d3d10.cpp:709` `viewGetResource` | Returns the resource behind a view |
| D3D10 SRV | 8 | `GetDesc` | Approximated | `src/d3d10.cpp:718` `viewGetDesc` | Copies stored view desc bytes; no GPU view semantics |
### ID3D10BlendState
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D10 blend state | 0 | `QueryInterface` | Implemented | `src/d3d10.cpp:256` `stateQuery` | COM identity; supported IIDs share one refcount |
| D3D10 blend state | 1 | `AddRef` | Implemented | `src/d3d10.cpp:112` `stateAddRef` | Shared software refcount |
| D3D10 blend state | 2 | `Release` | Implemented | `src/d3d10.cpp:113` `stateRelease` | Shared software refcount |
| D3D10 blend state | 3 | `GetDevice` | Implemented | `src/d3d10.cpp:660` `stateGetDevice` | Returns owning device from resource/view/state |
| D3D10 blend state | 4 | `GetPrivateData` | Implemented | `src/d3d10.cpp:1171` `stateGetPrivateData` | GUID-keyed CPU-side bytes; absent tag and interface-as-bytes E_FAIL |
| D3D10 blend state | 5 | `SetPrivateData` | Implemented | `src/d3d10.cpp:1165` `stateSetPrivateData` | GUID-keyed CPU-side bytes copied; null data with zero size clears the tag |
| D3D10 blend state | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d10.cpp:1168` `stateSetPrivateDataInterface` | AddRefs the stored interface; released on replacement/clear/destruction |
| D3D10 blend state | 7 | `GetDesc` | Approximated | `src/d3d10.cpp:720` `stateGetDesc` | Copies stored state desc bytes; no GPU-visible state |
### ID3D10DepthStencilState
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D10 depth-stencil state | 0 | `QueryInterface` | Implemented | `src/d3d10.cpp:256` `stateQuery` | COM identity; supported IIDs share one refcount |
| D3D10 depth-stencil state | 1 | `AddRef` | Implemented | `src/d3d10.cpp:112` `stateAddRef` | Shared software refcount |
| D3D10 depth-stencil state | 2 | `Release` | Implemented | `src/d3d10.cpp:113` `stateRelease` | Shared software refcount |
| D3D10 depth-stencil state | 3 | `GetDevice` | Implemented | `src/d3d10.cpp:660` `stateGetDevice` | Returns owning device from resource/view/state |
| D3D10 depth-stencil state | 4 | `GetPrivateData` | Implemented | `src/d3d10.cpp:1171` `stateGetPrivateData` | GUID-keyed CPU-side bytes; absent tag and interface-as-bytes E_FAIL |
| D3D10 depth-stencil state | 5 | `SetPrivateData` | Implemented | `src/d3d10.cpp:1165` `stateSetPrivateData` | GUID-keyed CPU-side bytes copied; null data with zero size clears the tag |
| D3D10 depth-stencil state | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d10.cpp:1168` `stateSetPrivateDataInterface` | AddRefs the stored interface; released on replacement/clear/destruction |
| D3D10 depth-stencil state | 7 | `GetDesc` | Approximated | `src/d3d10.cpp:720` `stateGetDesc` | Copies stored state desc bytes; no GPU-visible state |
### ID3D10RasterizerState
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D10 rasterizer state | 0 | `QueryInterface` | Implemented | `src/d3d10.cpp:256` `stateQuery` | COM identity; supported IIDs share one refcount |
| D3D10 rasterizer state | 1 | `AddRef` | Implemented | `src/d3d10.cpp:112` `stateAddRef` | Shared software refcount |
| D3D10 rasterizer state | 2 | `Release` | Implemented | `src/d3d10.cpp:113` `stateRelease` | Shared software refcount |
| D3D10 rasterizer state | 3 | `GetDevice` | Implemented | `src/d3d10.cpp:660` `stateGetDevice` | Returns owning device from resource/view/state |
| D3D10 rasterizer state | 4 | `GetPrivateData` | Implemented | `src/d3d10.cpp:1171` `stateGetPrivateData` | GUID-keyed CPU-side bytes; absent tag and interface-as-bytes E_FAIL |
| D3D10 rasterizer state | 5 | `SetPrivateData` | Implemented | `src/d3d10.cpp:1165` `stateSetPrivateData` | GUID-keyed CPU-side bytes copied; null data with zero size clears the tag |
| D3D10 rasterizer state | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d10.cpp:1168` `stateSetPrivateDataInterface` | AddRefs the stored interface; released on replacement/clear/destruction |
| D3D10 rasterizer state | 7 | `GetDesc` | Approximated | `src/d3d10.cpp:720` `stateGetDesc` | Copies stored state desc bytes; no GPU-visible state |
### ID3D10SamplerState
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D10 sampler state | 0 | `QueryInterface` | Implemented | `src/d3d10.cpp:256` `stateQuery` | COM identity; supported IIDs share one refcount |
| D3D10 sampler state | 1 | `AddRef` | Implemented | `src/d3d10.cpp:112` `stateAddRef` | Shared software refcount |
| D3D10 sampler state | 2 | `Release` | Implemented | `src/d3d10.cpp:113` `stateRelease` | Shared software refcount |
| D3D10 sampler state | 3 | `GetDevice` | Implemented | `src/d3d10.cpp:660` `stateGetDevice` | Returns owning device from resource/view/state |
| D3D10 sampler state | 4 | `GetPrivateData` | Implemented | `src/d3d10.cpp:1171` `stateGetPrivateData` | GUID-keyed CPU-side bytes; absent tag and interface-as-bytes E_FAIL |
| D3D10 sampler state | 5 | `SetPrivateData` | Implemented | `src/d3d10.cpp:1165` `stateSetPrivateData` | GUID-keyed CPU-side bytes copied; null data with zero size clears the tag |
| D3D10 sampler state | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d10.cpp:1168` `stateSetPrivateDataInterface` | AddRefs the stored interface; released on replacement/clear/destruction |
| D3D10 sampler state | 7 | `GetDesc` | Approximated | `src/d3d10.cpp:720` `stateGetDesc` | Copies stored state desc bytes; no GPU-visible state |
### Exports
| API/interface | Method/slot | Status | Evidence | Gap note |
| --- | --- | --- | --- | --- |
| Direct3D 10 | `D3D10CreateDevice` | Approximated | `src/d3d10.cpp:995` `D3D10CreateDevice` | Creates a software device; adapter, driver type and swrast inputs ignored |
| Direct3D 10 | `D3D10CreateDeviceAndSwapChain` | Approximated | `src/d3d10.cpp:1008` `D3D10CreateDeviceAndSwapChain` | Creates shim device and swapchain; WSI arguments ignored |
## Direct3D 11 — merged
Source: `src/d3d11.cpp`; per-API notes: `docs/FEATURE_MATRIX_D3D11.md`. Swapchain slots follow the SDK vtable: slot 3 (`SetPrivateData`) uses the same CPU-side private-data store as resources, views and states, and slot 7 (`GetDevice`) returns the owning D3D11 device. The shim also shares one 8-slot state vtable for input layouts, shaders and queries: the header has no slot 7 for layouts/shaders, and `ID3D11Query::GetDesc` (header slot 8) has no source row. No shader bytecode is retained or compiled and no GPU query result is produced. Device slots 41/42 implement a zero-only CPU exception mode; no exception flag constants are accepted or fabricated.
D3D11 device, immediate context, DXGI swapchain, buffer/Texture2D resources, RTV/SRV/DSV views and four state-object vtables. No deferred or compute context exists.
### ID3D11Device
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D11 device | 0 | `QueryInterface` | Implemented | `src/d3d11.cpp:494` `deviceQuery` | COM identity; supported IIDs share one refcount |
| D3D11 device | 1 | `AddRef` | Implemented | `src/d3d11.cpp:486` `deviceAddRef` | Shared shim refcount |
| D3D11 device | 2 | `Release` | Implemented | `src/d3d11.cpp:508` `deviceRelease` | Shared shim refcount |
| D3D11 device | 3 | `CreateBuffer` | Implemented | `src/d3d11.cpp:603` `deviceCreateBuffer` | CPU buffer plus backend buffer handle; only fixed vertex layout is decoded |
| D3D11 device | 4 | `CreateTexture1D` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 device | 5 | `CreateTexture2D` | Implemented | `src/d3d11.cpp:626` `deviceCreateTexture2D` | Single ARGB8888 mip-0 Texture2D; other formats and sample counts rejected |
| D3D11 device | 6 | `CreateTexture3D` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 device | 7 | `CreateShaderResourceView` | Implemented | `src/d3d11.cpp:706` `deviceCreateShaderResourceView` | SRV holds resource and backend handle; view desc is not validated |
| D3D11 device | 8 | `CreateUnorderedAccessView` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 device | 9 | `CreateRenderTargetView` | Implemented | `src/d3d11.cpp:695` `deviceCreateRenderTargetView` | RTV targets the backend output; offscreen RTVs use the software mirror only |
| D3D11 device | 10 | `CreateDepthStencilView` | Implemented | `src/d3d11.cpp:716` `deviceCreateDepthStencilView` | Creates a DSV face when the texture has D3D11_BIND_DEPTH_STENCIL; no real depth/stencil buffer |
| D3D11 device | 11 | `CreateInputLayout` | Approximated | `src/d3d11.cpp:759` `deviceCreateInputLayout` | Stores element descriptions after a non-empty check; vertex decoding stays fixed |
| D3D11 device | 12 | `CreateVertexShader` | Approximated | `src/d3d11.cpp:781` `deviceCreateVertexShader` | Opaque shader object stores the bytecode size only; no bytecode bytes are retained, compiled or executed |
| D3D11 device | 13 | `CreateGeometryShader` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 device | 14 | `CreateGeometryShaderWithStreamOutput` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 device | 15 | `CreatePixelShader` | Approximated | `src/d3d11.cpp:786` `deviceCreatePixelShader` | Opaque shader object stores the bytecode size only; no bytecode bytes are retained, compiled or executed |
| D3D11 device | 16 | `CreateHullShader` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 device | 17 | `CreateDomainShader` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 device | 18 | `CreateComputeShader` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 device | 19 | `CreateClassLinkage` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 device | 20 | `CreateBlendState` | Approximated | `src/d3d11.cpp:727` `deviceCreateBlendState` | State object created; only a subset of desc fields maps to BackendState |
| D3D11 device | 21 | `CreateDepthStencilState` | Approximated | `src/d3d11.cpp:735` `deviceCreateDepthStencilState` | State object created; only a subset of desc fields maps to BackendState |
| D3D11 device | 22 | `CreateRasterizerState` | Approximated | `src/d3d11.cpp:743` `deviceCreateRasterizerState` | State object created; only a subset of desc fields maps to BackendState |
| D3D11 device | 23 | `CreateSamplerState` | Approximated | `src/d3d11.cpp:751` `deviceCreateSamplerState` | State object created; only a subset of desc fields maps to BackendState |
| D3D11 device | 24 | `CreateQuery` | Approximated | `src/d3d11.cpp:791` `deviceCreateQuery` | Opaque query object stores only the first u32 (queryType) of the desc; Begin/End/GetData remain stubs and no GPU result is produced |
| D3D11 device | 25 | `CreatePredicate` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 device | 26 | `CreateCounter` | Hardware-only | `src/d3d11.cpp:initVtables/fillStubs` | GPU counters need driver state; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D11 device | 27 | `CreateDeferredContext` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 device | 28 | `OpenSharedResource` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 device | 29 | `CheckFormatSupport` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 device | 30 | `CheckMultisampleQualityLevels` | Approximated | `src/d3d11.cpp:800` `deviceCheckMultisampleQualityLevels` | Reports zero quality levels for count 1 and rejects higher counts |
| D3D11 device | 31 | `CheckCounterInfo` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 device | 32 | `CheckCounter` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 device | 33 | `CheckFeatureSupport` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 device | 34 | `GetPrivateData` | Implemented | `src/d3d11.cpp:1871` `objectGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL; short buffer rejected |
| D3D11 device | 35 | `SetPrivateData` | Implemented | `src/d3d11.cpp:1872` `objectSetPrivateData` | GUID-keyed CPU-side bytes; null/zero-size clears the tag |
| D3D11 device | 36 | `SetPrivateDataInterface` | Implemented | `src/d3d11.cpp:1873` `objectSetPrivateDataInterface` | AddRefs the stored IUnknown in the CPU-side store; no backend visibility |
| D3D11 device | 37 | `GetFeatureLevel` | Implemented | `src/d3d11.cpp:809` `deviceGetFeatureLevel` | Returns stored feature level |
| D3D11 device | 38 | `GetCreationFlags` | Implemented | `src/d3d11.cpp:810` `deviceGetCreationFlags` | Returns stored creation flags |
| D3D11 device | 39 | `GetDeviceRemovedReason` | Approximated | `src/d3d11.cpp:811` `deviceGetDeviceRemovedReason` | Always reports no device removal; no driver state |
| D3D11 device | 40 | `GetImmediateContext` | Implemented | `src/d3d11.cpp:813` `deviceGetImmediateContext` | Returns the shim immediate context |
| D3D11 device | 41 | `SetExceptionMode` | Implemented | `src/d3d11.cpp:1050` `deviceSetExceptionMode` | Zero-only CPU mode; nonzero flags return `E_INVALIDARG` |
| D3D11 device | 42 | `GetExceptionMode` | Implemented | `src/d3d11.cpp:1057` `deviceGetExceptionMode` | Returns the stored CPU-side mode |
### ID3D11DeviceContext
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D11 immediate context | 0 | `QueryInterface` | Implemented | `src/d3d11.cpp:523` `contextQuery` | COM identity; supported IIDs share one refcount |
| D3D11 immediate context | 1 | `AddRef` | Implemented | `src/d3d11.cpp:487` `contextAddRef` | Shared shim refcount |
| D3D11 immediate context | 2 | `Release` | Implemented | `src/d3d11.cpp:488` `contextRelease` | Shared shim refcount |
| D3D11 immediate context | 3 | `GetDevice` | Implemented | `src/d3d11.cpp:553` `contextGetDevice` | Returns the owning D3D11 device |
| D3D11 immediate context | 4 | `GetPrivateData` | Implemented | `src/d3d11.cpp:1884` `objectGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL; short buffer rejected |
| D3D11 immediate context | 5 | `SetPrivateData` | Implemented | `src/d3d11.cpp:1885` `objectSetPrivateData` | GUID-keyed CPU-side bytes; null/zero-size clears the tag |
| D3D11 immediate context | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d11.cpp:1886` `objectSetPrivateDataInterface` | AddRefs the stored IUnknown in the CPU-side store; no backend visibility |
| D3D11 immediate context | 7 | `VSSetConstantBuffers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 8 | `PSSetShaderResources` | Implemented | `src/d3d11.cpp:1010` `contextPSSetShaderResources` | Binds SRV texture handle to BackendState; only the fixed shader-resource slot is represented |
| D3D11 immediate context | 9 | `PSSetShader` | Approximated | `src/d3d11.cpp:1003` `contextPSSetShader` | Opaque shader binding recorded; no shader execution |
| D3D11 immediate context | 10 | `PSSetSamplers` | Approximated | `src/d3d11.cpp:1020` `contextPSSetSamplers` | Maps filter and U address only; border, LOD, anisotropy and V/W are ignored |
| D3D11 immediate context | 11 | `VSSetShader` | Approximated | `src/d3d11.cpp:996` `contextVSSetShader` | Opaque shader binding recorded; no shader execution |
| D3D11 immediate context | 12 | `DrawIndexed` | Implemented | `src/d3d11.cpp:1188` `contextDrawIndexed` | Decodes 16/32-bit indices and draws through Backend; fixed vertex layout only |
| D3D11 immediate context | 13 | `Draw` | Implemented | `src/d3d11.cpp:1184` `contextDraw` | Draws bound vertices through Backend; instanced/indirect paths remain stubs |
| D3D11 immediate context | 14 | `Map` | Implemented | `src/d3d11.cpp:915` `contextMap` | Maps the CPU mirror only when a front surface is available; no GPU readback or hardware claim |
| D3D11 immediate context | 15 | `Unmap` | Approximated | `src/d3d11.cpp:940` `contextUnmap` | Backend sync on write maps; read maps use the CPU mirror |
| D3D11 immediate context | 16 | `PSSetConstantBuffers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 17 | `IASetInputLayout` | Approximated | `src/d3d11.cpp:984` `contextIASetInputLayout` | Stores layout object; vertex decoding remains fixed |
| D3D11 immediate context | 18 | `IASetVertexBuffers` | Implemented | `src/d3d11.cpp:952` `contextIASetVertexBuffers` | Binds vertex buffers for the draw path |
| D3D11 immediate context | 19 | `IASetIndexBuffer` | Implemented | `src/d3d11.cpp:970` `contextIASetIndexBuffer` | Binds an index buffer for DrawIndexed |
| D3D11 immediate context | 20 | `DrawIndexedInstanced` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 21 | `DrawInstanced` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 22 | `GSSetConstantBuffers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 23 | `GSSetShader` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 24 | `IASetPrimitiveTopology` | Implemented | `src/d3d11.cpp:1030` `contextIASetPrimitiveTopology` | Maps point/line/triangle list/strip/fan to BackendPrimitive |
| D3D11 immediate context | 25 | `VSSetShaderResources` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 26 | `VSSetSamplers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 27 | `Begin` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 28 | `End` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 29 | `GetData` | Hardware-only | `src/d3d11.cpp:initVtables/fillStubs` | Opaque query/predicate semantics need GPU timing; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D11 immediate context | 30 | `SetPredication` | Hardware-only | `src/d3d11.cpp:initVtables/fillStubs` | Opaque query/predicate semantics need GPU timing; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D11 immediate context | 31 | `GSSetShaderResources` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 32 | `GSSetSamplers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 33 | `OMSetRenderTargets` | Approximated | `src/d3d11.cpp:1035` `contextOMSetRenderTargets` | Binds render targets to backend output; depth-stencil view ignored |
| D3D11 immediate context | 34 | `OMSetRenderTargetsAndUnorderedAccessViews` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 35 | `OMSetBlendState` | Approximated | `src/d3d11.cpp:1052` `contextOMSetBlendState` | Maps supported blend modes; blend factor and per-target masks ignored |
| D3D11 immediate context | 36 | `OMSetDepthStencilState` | Approximated | `src/d3d11.cpp:1060` `contextOMSetDepthStencilState` | Maps depth enable/write only; stencil ops ignored |
| D3D11 immediate context | 37 | `SOSetTargets` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 38 | `DrawAuto` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 39 | `DrawIndexedInstancedIndirect` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 40 | `DrawInstancedIndirect` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 41 | `Dispatch` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 42 | `DispatchIndirect` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 43 | `RSSetState` | Approximated | `src/d3d11.cpp:1068` `contextRSSetState` | Maps cull and scissor-enable only; fill mode and depth bias ignored |
| D3D11 immediate context | 44 | `RSSetViewports` | Implemented | `src/d3d11.cpp:1076` `contextRSSetViewports` | Maps first viewport to BackendState |
| D3D11 immediate context | 45 | `RSSetScissorRects` | Implemented | `src/d3d11.cpp:1091` `contextRSSetScissorRects` | Maps first scissor rect to BackendState |
| D3D11 immediate context | 46 | `CopySubresourceRegion` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 47 | `CopyResource` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 48 | `UpdateSubresource` | Implemented | `src/d3d11.cpp:1136` `contextUpdateSubresource` | Copies bytes into resource bytes and backend handle |
| D3D11 immediate context | 49 | `CopyStructureCount` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 50 | `ClearRenderTargetView` | Implemented | `src/d3d11.cpp:1099` `contextClearRenderTargetView` | Clears through Backend; software mirror cleared on local path |
| D3D11 immediate context | 51 | `ClearUnorderedAccessViewUint` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 52 | `ClearUnorderedAccessViewFloat` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 53 | `ClearDepthStencilView` | Approximated | `src/d3d11.cpp:1120` `contextClearDepthStencilView` | Forwards depth value to Backend::clear; returns E_NOTIMPL for stencil clear |
| D3D11 immediate context | 54 | `GenerateMips` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 55 | `SetResourceMinLOD` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 56 | `GetResourceMinLOD` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 57 | `ResolveSubresource` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 58 | `ExecuteCommandList` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 59 | `HSSetShaderResources` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 60 | `HSSetShader` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 61 | `HSSetSamplers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 62 | `HSSetConstantBuffers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 63 | `DSSetShaderResources` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 64 | `DSSetShader` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 65 | `DSSetSamplers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 66 | `DSSetConstantBuffers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 67 | `CSSetShaderResources` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 68 | `CSSetUnorderedAccessViews` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 69 | `CSSetShader` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 70 | `CSSetSamplers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 71 | `CSSetConstantBuffers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 72 | `VSGetConstantBuffers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 73 | `PSGetShaderResources` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 74 | `PSGetShader` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 75 | `PSGetSamplers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 76 | `VSGetShader` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 77 | `PSGetConstantBuffers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 78 | `IAGetInputLayout` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 79 | `IAGetVertexBuffers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 80 | `IAGetIndexBuffer` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 81 | `GSGetConstantBuffers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 82 | `GSGetShader` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 83 | `IAGetPrimitiveTopology` | Implemented | `src/d3d11.cpp:1212` `contextIAGetPrimitiveTopology` | Returns the last stored primitive topology |
| D3D11 immediate context | 84 | `VSGetShaderResources` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 85 | `VSGetSamplers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 86 | `GetPredication` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 87 | `GSGetShaderResources` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 88 | `GSGetSamplers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 89 | `OMGetRenderTargets` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 90 | `OMGetRenderTargetsAndUnorderedAccessViews` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 91 | `OMGetBlendState` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 92 | `OMGetDepthStencilState` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 93 | `SOGetTargets` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 94 | `RSGetState` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 95 | `RSGetViewports` | Implemented | `src/d3d11.cpp:1217` `contextRSGetViewports` | Returns the first stored viewport |
| D3D11 immediate context | 96 | `RSGetScissorRects` | Implemented | `src/d3d11.cpp:1227` `contextRSGetScissorRects` | Returns the first stored scissor rect |
| D3D11 immediate context | 97 | `HSGetShaderResources` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 98 | `HSGetShader` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 99 | `HSGetSamplers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 100 | `HSGetConstantBuffers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 101 | `DSGetShaderResources` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 102 | `DSGetShader` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 103 | `DSGetSamplers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 104 | `DSGetConstantBuffers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 105 | `CSGetShaderResources` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 106 | `CSGetUnorderedAccessViews` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 107 | `CSGetShader` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 108 | `CSGetSamplers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 109 | `CSGetConstantBuffers` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 immediate context | 110 | `ClearState` | Implemented | `src/d3d11.cpp:1237` `contextClearState` | Restores seeded BackendState |
| D3D11 immediate context | 111 | `Flush` | Approximated | `src/d3d11.cpp:1268` `contextFlush` | Re-applies backend state; no command buffering |
| D3D11 immediate context | 112 | `GetType` | Implemented | `src/d3d11.cpp:1264` `contextGetType` | Returns immediate-context type |
| D3D11 immediate context | 113 | `GetContextFlags` | Implemented | `src/d3d11.cpp:1266` `contextGetContextFlags` | Returns stored context flags |
| D3D11 immediate context | 114 | `FinishCommandList` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
### IDXGISwapChain
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| DXGI swapchain | 0 | `QueryInterface` | Implemented | `src/d3d11.cpp:1393` `swapQuery` | COM identity; supported IIDs share one refcount |
| DXGI swapchain | 1 | `AddRef` | Implemented | `src/d3d11.cpp:492` `swapAddRef` | Shared shim refcount |
| DXGI swapchain | 2 | `Release` | Implemented | `src/d3d11.cpp:1408` `swapRelease` | Shared shim refcount |
| DXGI swapchain | 3 | `SetPrivateData` | Implemented | `src/d3d11.cpp:1920` `objectSetPrivateData` | GUID-keyed CPU-side bytes; null/zero-size clears the tag |
| DXGI swapchain | 4 | `SetPrivateDataInterface` | Implemented | `src/d3d11.cpp:1921` `objectSetPrivateDataInterface` | AddRefs the stored IUnknown in the CPU-side store; no backend visibility |
| DXGI swapchain | 5 | `GetPrivateData` | Implemented | `src/d3d11.cpp:1922` `objectGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL; short buffer rejected |
| DXGI swapchain | 6 | `GetParent` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DXGI swapchain | 7 | `GetDevice` | Implemented | `src/d3d11.cpp:1537` `swapGetDevice` | Returns the owning D3D11 device for IID_IUnknown/IID_ID3D11Device |
| DXGI swapchain | 8 | `Present` | Approximated | `src/d3d11.cpp:swapPresent` | Presents the explicit backbuffer render target, maintains a CPU surface mirror, and uses Windows Software-backend GDI HWND output when configured; no GPU presentation, DXGI WSI or VSync |
| DXGI swapchain | 9 | `GetBuffer` | Implemented | `src/d3d11.cpp:1452` `swapGetBuffer` | Returns a resource face for swapchain buffer 0 |
| DXGI swapchain | 10 | `SetFullscreenState` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DXGI swapchain | 11 | `GetFullscreenState` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DXGI swapchain | 12 | `GetDesc` | Implemented | `src/d3d11.cpp:1467` `swapGetDesc` | Returns the stored swapchain desc |
| DXGI swapchain | 13 | `ResizeBuffers` | Approximated | `src/d3d11.cpp:swapResizeBuffers` | Resizes the single explicit backbuffer target for the supported buffer-count/format/flag subset; rejects mapped or externally retained buffers |
| DXGI swapchain | 14 | `ResizeTarget` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DXGI swapchain | 15 | `GetContainingOutput` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| DXGI swapchain | 16 | `GetFrameStatistics` | Hardware-only | `src/d3d11.cpp:initVtables/fillStubs` | Frame statistics require GPU/WSI counters; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| DXGI swapchain | 17 | `GetLastPresentCount` | Unsupported | `src/d3d11.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
### ID3D11Buffer
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D11 buffer | 0 | `QueryInterface` | Implemented | `src/d3d11.cpp:1273` `resourceQuery` | COM identity; supported IIDs share one refcount |
| D3D11 buffer | 1 | `AddRef` | Implemented | `src/d3d11.cpp:489` `resourceAddRef` | Shared shim refcount |
| D3D11 buffer | 2 | `Release` | Implemented | `src/d3d11.cpp:1293` `resourceRelease` | Shared shim refcount |
| D3D11 buffer | 3 | `GetDevice` | Approximated | `src/d3d11.cpp:1420` `resourceGetDevice` | Writes nullptr; no owning device is returned |
| D3D11 buffer | 4 | `GetPrivateData` | Implemented | `src/d3d11.cpp:1824` `objectGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL; short buffer rejected |
| D3D11 buffer | 5 | `SetPrivateData` | Implemented | `src/d3d11.cpp:1825` `objectSetPrivateData` | GUID-keyed CPU-side bytes; null/zero-size clears the tag |
| D3D11 buffer | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d11.cpp:1826` `objectSetPrivateDataInterface` | AddRefs the stored IUnknown in the CPU-side store; no backend visibility |
| D3D11 buffer | 7 | `GetType` | Implemented | `src/d3d11.cpp:1301` `resourceGetType` | Returns resource dimension/type |
| D3D11 buffer | 8 | `SetEvictionPriority` | Unsupported | `src/d3d11.cpp:initResourceVtbl/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 buffer | 9 | `GetEvictionPriority` | Unsupported | `src/d3d11.cpp:initResourceVtbl/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 buffer | 10 | `GetDesc` | Implemented | `src/d3d11.cpp:1314` `bufferGetDesc` | Returns stored buffer/texture desc |
### ID3D11Texture2D
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D11 Texture2D | 0 | `QueryInterface` | Implemented | `src/d3d11.cpp:1273` `resourceQuery` | COM identity; supported IIDs share one refcount |
| D3D11 Texture2D | 1 | `AddRef` | Implemented | `src/d3d11.cpp:489` `resourceAddRef` | Shared shim refcount |
| D3D11 Texture2D | 2 | `Release` | Implemented | `src/d3d11.cpp:1293` `resourceRelease` | Shared shim refcount |
| D3D11 Texture2D | 3 | `GetDevice` | Approximated | `src/d3d11.cpp:1420` `resourceGetDevice` | Writes nullptr; no owning device is returned |
| D3D11 Texture2D | 4 | `GetPrivateData` | Implemented | `src/d3d11.cpp:1824` `objectGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL; short buffer rejected |
| D3D11 Texture2D | 5 | `SetPrivateData` | Implemented | `src/d3d11.cpp:1825` `objectSetPrivateData` | GUID-keyed CPU-side bytes; null/zero-size clears the tag |
| D3D11 Texture2D | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d11.cpp:1826` `objectSetPrivateDataInterface` | AddRefs the stored IUnknown in the CPU-side store; no backend visibility |
| D3D11 Texture2D | 7 | `GetType` | Implemented | `src/d3d11.cpp:1301` `resourceGetType` | Returns resource dimension/type |
| D3D11 Texture2D | 8 | `SetEvictionPriority` | Unsupported | `src/d3d11.cpp:initResourceVtbl/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 Texture2D | 9 | `GetEvictionPriority` | Unsupported | `src/d3d11.cpp:initResourceVtbl/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 Texture2D | 10 | `GetDesc` | Implemented | `src/d3d11.cpp:1321` `textureGetDesc` | Returns stored buffer/texture desc |
### ID3D11RenderTargetView
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D11 RTV | 0 | `QueryInterface` | Implemented | `src/d3d11.cpp:1328` `viewQuery` | COM identity; supported IIDs share one refcount |
| D3D11 RTV | 1 | `AddRef` | Implemented | `src/d3d11.cpp:490` `viewAddRef` | Shared shim refcount |
| D3D11 RTV | 2 | `Release` | Implemented | `src/d3d11.cpp:1347` `viewRelease` | Shared shim refcount |
| D3D11 RTV | 3 | `GetDevice` | Unsupported | `src/d3d11.cpp:initViewVtbl/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 RTV | 4 | `GetPrivateData` | Implemented | `src/d3d11.cpp:1835` `objectGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL; short buffer rejected |
| D3D11 RTV | 5 | `SetPrivateData` | Implemented | `src/d3d11.cpp:1836` `objectSetPrivateData` | GUID-keyed CPU-side bytes; null/zero-size clears the tag |
| D3D11 RTV | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d11.cpp:1837` `objectSetPrivateDataInterface` | AddRefs the stored IUnknown in the CPU-side store; no backend visibility |
| D3D11 RTV | 7 | `GetResource` | Implemented | `src/d3d11.cpp:1355` `viewGetResource` | Returns the resource behind the view |
| D3D11 RTV | 8 | `GetDesc` | Unsupported | `src/d3d11.cpp:initViewVtbl/fillStubs` | Arity-correct stub; no shim behavior |
### ID3D11ShaderResourceView
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D11 SRV | 0 | `QueryInterface` | Implemented | `src/d3d11.cpp:1328` `viewQuery` | COM identity; supported IIDs share one refcount |
| D3D11 SRV | 1 | `AddRef` | Implemented | `src/d3d11.cpp:490` `viewAddRef` | Shared shim refcount |
| D3D11 SRV | 2 | `Release` | Implemented | `src/d3d11.cpp:1347` `viewRelease` | Shared shim refcount |
| D3D11 SRV | 3 | `GetDevice` | Unsupported | `src/d3d11.cpp:initViewVtbl/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 SRV | 4 | `GetPrivateData` | Implemented | `src/d3d11.cpp:1835` `objectGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL; short buffer rejected |
| D3D11 SRV | 5 | `SetPrivateData` | Implemented | `src/d3d11.cpp:1836` `objectSetPrivateData` | GUID-keyed CPU-side bytes; null/zero-size clears the tag |
| D3D11 SRV | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d11.cpp:1837` `objectSetPrivateDataInterface` | AddRefs the stored IUnknown in the CPU-side store; no backend visibility |
| D3D11 SRV | 7 | `GetResource` | Implemented | `src/d3d11.cpp:1355` `viewGetResource` | Returns the resource behind the view |
| D3D11 SRV | 8 | `GetDesc` | Unsupported | `src/d3d11.cpp:initViewVtbl/fillStubs` | Arity-correct stub; no shim behavior |
### ID3D11DepthStencilView
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D11 DSV | 0 | `QueryInterface` | Implemented | `src/d3d11.cpp:1328` `viewQuery` | COM identity; supported IIDs share one refcount |
| D3D11 DSV | 1 | `AddRef` | Implemented | `src/d3d11.cpp:490` `viewAddRef` | Shared shim refcount |
| D3D11 DSV | 2 | `Release` | Implemented | `src/d3d11.cpp:1347` `viewRelease` | Shared shim refcount |
| D3D11 DSV | 3 | `GetDevice` | Unsupported | `src/d3d11.cpp:initViewVtbl/fillStubs` | Arity-correct stub; no shim behavior |
| D3D11 DSV | 4 | `GetPrivateData` | Implemented | `src/d3d11.cpp:1835` `objectGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL; short buffer rejected |
| D3D11 DSV | 5 | `SetPrivateData` | Implemented | `src/d3d11.cpp:1836` `objectSetPrivateData` | GUID-keyed CPU-side bytes; null/zero-size clears the tag |
| D3D11 DSV | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d11.cpp:1837` `objectSetPrivateDataInterface` | AddRefs the stored IUnknown in the CPU-side store; no backend visibility |
| D3D11 DSV | 7 | `GetResource` | Implemented | `src/d3d11.cpp:1355` `viewGetResource` | Returns the resource behind the view |
| D3D11 DSV | 8 | `GetDesc` | Unsupported | `src/d3d11.cpp:initViewVtbl/fillStubs` | Arity-correct stub; no shim behavior |
### ID3D11BlendState
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D11 blend state | 0 | `QueryInterface` | Implemented | `src/d3d11.cpp:1364` `stateQuery` | COM identity; supported IIDs share one refcount |
| D3D11 blend state | 1 | `AddRef` | Implemented | `src/d3d11.cpp:491` `stateAddRef` | Shared shim refcount |
| D3D11 blend state | 2 | `Release` | Implemented | `src/d3d11.cpp:1379` `stateRelease` | Shared shim refcount |
| D3D11 blend state | 3 | `GetDevice` | Approximated | `src/d3d11.cpp:1499` `stateGetDevice` | Writes nullptr; no owning device is returned |
| D3D11 blend state | 4 | `GetPrivateData` | Implemented | `src/d3d11.cpp:1847` `objectGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL; short buffer rejected |
| D3D11 blend state | 5 | `SetPrivateData` | Implemented | `src/d3d11.cpp:1848` `objectSetPrivateData` | GUID-keyed CPU-side bytes; null/zero-size clears the tag |
| D3D11 blend state | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d11.cpp:1849` `objectSetPrivateDataInterface` | AddRefs the stored IUnknown in the CPU-side store; no backend visibility |
| D3D11 blend state | 7 | `GetDesc` | Unsupported | `src/d3d11.cpp:initStateVtbl/fillStubs` | Arity-correct stub; GetDesc is kept as a stub for the existing ABI test |
### ID3D11DepthStencilState
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D11 depth-stencil state | 0 | `QueryInterface` | Implemented | `src/d3d11.cpp:1364` `stateQuery` | COM identity; supported IIDs share one refcount |
| D3D11 depth-stencil state | 1 | `AddRef` | Implemented | `src/d3d11.cpp:491` `stateAddRef` | Shared shim refcount |
| D3D11 depth-stencil state | 2 | `Release` | Implemented | `src/d3d11.cpp:1379` `stateRelease` | Shared shim refcount |
| D3D11 depth-stencil state | 3 | `GetDevice` | Approximated | `src/d3d11.cpp:1499` `stateGetDevice` | Writes nullptr; no owning device is returned |
| D3D11 depth-stencil state | 4 | `GetPrivateData` | Implemented | `src/d3d11.cpp:1847` `objectGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL; short buffer rejected |
| D3D11 depth-stencil state | 5 | `SetPrivateData` | Implemented | `src/d3d11.cpp:1848` `objectSetPrivateData` | GUID-keyed CPU-side bytes; null/zero-size clears the tag |
| D3D11 depth-stencil state | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d11.cpp:1849` `objectSetPrivateDataInterface` | AddRefs the stored IUnknown in the CPU-side store; no backend visibility |
| D3D11 depth-stencil state | 7 | `GetDesc` | Unsupported | `src/d3d11.cpp:initStateVtbl/fillStubs` | Arity-correct stub; GetDesc is kept as a stub for the existing ABI test |
### ID3D11RasterizerState
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D11 rasterizer state | 0 | `QueryInterface` | Implemented | `src/d3d11.cpp:1364` `stateQuery` | COM identity; supported IIDs share one refcount |
| D3D11 rasterizer state | 1 | `AddRef` | Implemented | `src/d3d11.cpp:491` `stateAddRef` | Shared shim refcount |
| D3D11 rasterizer state | 2 | `Release` | Implemented | `src/d3d11.cpp:1379` `stateRelease` | Shared shim refcount |
| D3D11 rasterizer state | 3 | `GetDevice` | Approximated | `src/d3d11.cpp:1499` `stateGetDevice` | Writes nullptr; no owning device is returned |
| D3D11 rasterizer state | 4 | `GetPrivateData` | Implemented | `src/d3d11.cpp:1847` `objectGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL; short buffer rejected |
| D3D11 rasterizer state | 5 | `SetPrivateData` | Implemented | `src/d3d11.cpp:1848` `objectSetPrivateData` | GUID-keyed CPU-side bytes; null/zero-size clears the tag |
| D3D11 rasterizer state | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d11.cpp:1849` `objectSetPrivateDataInterface` | AddRefs the stored IUnknown in the CPU-side store; no backend visibility |
| D3D11 rasterizer state | 7 | `GetDesc` | Unsupported | `src/d3d11.cpp:initStateVtbl/fillStubs` | Arity-correct stub; GetDesc is kept as a stub for the existing ABI test |
### ID3D11SamplerState
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D11 sampler state | 0 | `QueryInterface` | Implemented | `src/d3d11.cpp:1364` `stateQuery` | COM identity; supported IIDs share one refcount |
| D3D11 sampler state | 1 | `AddRef` | Implemented | `src/d3d11.cpp:491` `stateAddRef` | Shared shim refcount |
| D3D11 sampler state | 2 | `Release` | Implemented | `src/d3d11.cpp:1379` `stateRelease` | Shared shim refcount |
| D3D11 sampler state | 3 | `GetDevice` | Approximated | `src/d3d11.cpp:1499` `stateGetDevice` | Writes nullptr; no owning device is returned |
| D3D11 sampler state | 4 | `GetPrivateData` | Implemented | `src/d3d11.cpp:1847` `objectGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL; short buffer rejected |
| D3D11 sampler state | 5 | `SetPrivateData` | Implemented | `src/d3d11.cpp:1848` `objectSetPrivateData` | GUID-keyed CPU-side bytes; null/zero-size clears the tag |
| D3D11 sampler state | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d11.cpp:1849` `objectSetPrivateDataInterface` | AddRefs the stored IUnknown in the CPU-side store; no backend visibility |
| D3D11 sampler state | 7 | `GetDesc` | Unsupported | `src/d3d11.cpp:initStateVtbl/fillStubs` | Arity-correct stub; GetDesc is kept as a stub for the existing ABI test |

### ID3D11InputLayout
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D11 input layout | 0 | `QueryInterface` | Implemented | `src/d3d11.cpp:1364` `stateQuery` | COM identity; supported IIDs share one refcount |
| D3D11 input layout | 1 | `AddRef` | Implemented | `src/d3d11.cpp:491` `stateAddRef` | Shared shim refcount |
| D3D11 input layout | 2 | `Release` | Implemented | `src/d3d11.cpp:1379` `stateRelease` | Shared shim refcount |
| D3D11 input layout | 3 | `GetDevice` | Approximated | `src/d3d11.cpp:1499` `stateGetDevice` | Writes nullptr; no owning device is returned |
| D3D11 input layout | 4 | `GetPrivateData` | Implemented | `src/d3d11.cpp:1847` `objectGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL; short buffer rejected |
| D3D11 input layout | 5 | `SetPrivateData` | Implemented | `src/d3d11.cpp:1848` `objectSetPrivateData` | GUID-keyed CPU-side bytes; null/zero-size clears the tag |
| D3D11 input layout | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d11.cpp:1849` `objectSetPrivateDataInterface` | AddRefs the stored IUnknown in the CPU-side store; no backend visibility |
| D3D11 input layout | 7 | `(source-only state-vtable slot)` | Unsupported | `src/d3d11.cpp:initStateVtbl/fillStubs` | Source-only eighth slot from the shared state vtable; the header has no method here |

### ID3D11VertexShader
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D11 vertex shader | 0 | `QueryInterface` | Implemented | `src/d3d11.cpp:1364` `stateQuery` | COM identity; supported IIDs share one refcount |
| D3D11 vertex shader | 1 | `AddRef` | Implemented | `src/d3d11.cpp:491` `stateAddRef` | Shared shim refcount |
| D3D11 vertex shader | 2 | `Release` | Implemented | `src/d3d11.cpp:1379` `stateRelease` | Shared shim refcount |
| D3D11 vertex shader | 3 | `GetDevice` | Approximated | `src/d3d11.cpp:1499` `stateGetDevice` | Writes nullptr; no owning device is returned |
| D3D11 vertex shader | 4 | `GetPrivateData` | Implemented | `src/d3d11.cpp:1847` `objectGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL; short buffer rejected |
| D3D11 vertex shader | 5 | `SetPrivateData` | Implemented | `src/d3d11.cpp:1848` `objectSetPrivateData` | GUID-keyed CPU-side bytes; null/zero-size clears the tag |
| D3D11 vertex shader | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d11.cpp:1849` `objectSetPrivateDataInterface` | AddRefs the stored IUnknown in the CPU-side store; no backend visibility |
| D3D11 vertex shader | 7 | `(source-only state-vtable slot)` | Unsupported | `src/d3d11.cpp:initStateVtbl/fillStubs` | Source-only eighth slot from the shared state vtable; the header has no method here |

### ID3D11PixelShader
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D11 pixel shader | 0 | `QueryInterface` | Implemented | `src/d3d11.cpp:1364` `stateQuery` | COM identity; supported IIDs share one refcount |
| D3D11 pixel shader | 1 | `AddRef` | Implemented | `src/d3d11.cpp:491` `stateAddRef` | Shared shim refcount |
| D3D11 pixel shader | 2 | `Release` | Implemented | `src/d3d11.cpp:1379` `stateRelease` | Shared shim refcount |
| D3D11 pixel shader | 3 | `GetDevice` | Approximated | `src/d3d11.cpp:1499` `stateGetDevice` | Writes nullptr; no owning device is returned |
| D3D11 pixel shader | 4 | `GetPrivateData` | Implemented | `src/d3d11.cpp:1847` `objectGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL; short buffer rejected |
| D3D11 pixel shader | 5 | `SetPrivateData` | Implemented | `src/d3d11.cpp:1848` `objectSetPrivateData` | GUID-keyed CPU-side bytes; null/zero-size clears the tag |
| D3D11 pixel shader | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d11.cpp:1849` `objectSetPrivateDataInterface` | AddRefs the stored IUnknown in the CPU-side store; no backend visibility |
| D3D11 pixel shader | 7 | `(source-only state-vtable slot)` | Unsupported | `src/d3d11.cpp:initStateVtbl/fillStubs` | Source-only eighth slot from the shared state vtable; the header has no method here |

### ID3D11Query
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D11 query | 0 | `QueryInterface` | Implemented | `src/d3d11.cpp:1364` `stateQuery` | COM identity; supported IIDs share one refcount |
| D3D11 query | 1 | `AddRef` | Implemented | `src/d3d11.cpp:491` `stateAddRef` | Shared shim refcount |
| D3D11 query | 2 | `Release` | Implemented | `src/d3d11.cpp:1379` `stateRelease` | Shared shim refcount |
| D3D11 query | 3 | `GetDevice` | Approximated | `src/d3d11.cpp:1499` `stateGetDevice` | Writes nullptr; no owning device is returned |
| D3D11 query | 4 | `GetPrivateData` | Implemented | `src/d3d11.cpp:1847` `objectGetPrivateData` | GUID-keyed CPU-side bytes; absent tag E_FAIL; short buffer rejected |
| D3D11 query | 5 | `SetPrivateData` | Implemented | `src/d3d11.cpp:1848` `objectSetPrivateData` | GUID-keyed CPU-side bytes; null/zero-size clears the tag |
| D3D11 query | 6 | `SetPrivateDataInterface` | Implemented | `src/d3d11.cpp:1849` `objectSetPrivateDataInterface` | AddRefs the stored IUnknown in the CPU-side store; no backend visibility |
| D3D11 query | 7 | `GetDataSize` | Unsupported | `src/d3d11.cpp:initStateVtbl/fillStubs` | Arity-correct stub; no shim behavior |

### Exports
| API/interface | Method/slot | Status | Evidence | Gap note |
| --- | --- | --- | --- | --- |
| Direct3D 11 | `D3D11CreateDevice` | Approximated | `src/d3d11.cpp:822` `D3D11CreateDevice` | Creates shim device/context; adapter and driver type ignored |
| Direct3D 11 | `D3D11CreateDeviceAndSwapChain` | Approximated | `src/d3d11.cpp:848` `D3D11CreateDeviceAndSwapChain` | Creates shim device/context/swapchain; WSI arguments ignored |
## Direct3D 12 — merged
Source: `src/d3d12.cpp`; per-API notes: `docs/FEATURE_MATRIX_D3D12.md`. Device slots 3-5 implement CPU-side GUID-keyed private data; slot 6 `SetName` remains an arity-correct stub. Fences, heaps, query heaps and root signatures are CPU-side objects; descriptor heaps accept four heap types as CPU-token heaps with shim (not driver) increments; no GPU timeline, GPU-visible descriptor or swapchain is fabricated.
D3D12 device, command queue, allocator, graphics command list, descriptor heap, resource and debug vtables. Commands replay through the software rasterizer; no GPU queue is present.
### ID3D12Device
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D12 device | 0 | `QueryInterface` | Implemented | `src/d3d12.cpp:613` `deviceQuery` | COM identity; supported IIDs share one refcount |
| D3D12 device | 1 | `AddRef` | Implemented | `src/d3d12.cpp:581` `deviceAddRef` | Shared shim refcount |
| D3D12 device | 2 | `Release` | Implemented | `src/d3d12.cpp:623` `deviceRelease` | Shared shim refcount |
| D3D12 device | 3 | `GetPrivateData` | Implemented | `src/d3d12.cpp:754` `deviceGetPrivateData` | Reads GUID-keyed CPU shim bytes; null data queries size |
| D3D12 device | 4 | `SetPrivateData` | Implemented | `src/d3d12.cpp:760` `deviceSetPrivateData` | Copies bytes or clears the entry for null data with size 0 |
| D3D12 device | 5 | `SetPrivateDataInterface` | Implemented | `src/d3d12.cpp:767` `deviceSetPrivateDataInterface` | Stores an AddRef'd shim interface or clears the entry |
| D3D12 device | 6 | `SetName` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 device | 7 | `GetNodeCount` | Approximated | `src/d3d12.cpp:625` `deviceGetNodeCount` | Fixed one-node topology value |
| D3D12 device | 8 | `CreateCommandQueue` | Implemented | `src/d3d12.cpp:636` `deviceCreateQueue` | Creates a software command queue |
| D3D12 device | 9 | `CreateCommandAllocator` | Implemented | `src/d3d12.cpp:655` `deviceCreateAllocator` | Creates a command allocator |
| D3D12 device | 10 | `CreateGraphicsPipelineState` | Implemented | `src/d3d12.cpp:897` `deviceCreatePipelineState` | Stores blend/cull/depth state and topology; shader bytecode is not compiled |
| D3D12 device | 11 | `CreateComputePipelineState` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 device | 12 | `CreateCommandList` | Implemented | `src/d3d12.cpp:672` `deviceCreateList` | Creates a graphics command list |
| D3D12 device | 13 | `CheckFeatureSupport` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 device | 14 | `CreateDescriptorHeap` | Implemented | `src/d3d12.cpp:696` `deviceCreateHeap` | CPU descriptor storage for CBV_SRV_UAV/SAMPLER/RTV/DSV; FLAG_NONE and SHADER_VISIBLE are CPU-token heaps; NUM_TYPES and other invalid types/flags rejected; no GPU descriptors |
| D3D12 device | 15 | `GetDescriptorHandleIncrementSize` | Approximated | `src/d3d12.cpp:719` `deviceHandleIncrement` | Same nonzero shim stride for all four valid heap types, 0 otherwise; not driver increments |
| D3D12 device | 16 | `CreateRootSignature` | Approximated | `src/d3d12.cpp:925` `deviceCreateRootSignature` | Stores opaque bytecode blob; no GPU-visible root signature |
| D3D12 device | 17 | `CreateConstantBufferView` | Implemented | `src/d3d12.cpp:819` `deviceCreateCbv` | CPU descriptor entry write/copy; handles are address tokens, not GPU descriptors |
| D3D12 device | 18 | `CreateShaderResourceView` | Implemented | `src/d3d12.cpp:798` `deviceCreateSrv` | CPU descriptor entry write/copy; handles are address tokens, not GPU descriptors |
| D3D12 device | 19 | `CreateUnorderedAccessView` | Implemented | `src/d3d12.cpp:808` `deviceCreateUav` | CPU descriptor entry write/copy; handles are address tokens, not GPU descriptors |
| D3D12 device | 20 | `CreateRenderTargetView` | Implemented | `src/d3d12.cpp:788` `deviceCreateRtv` | CPU descriptor entry write/copy; handles are address tokens, not GPU descriptors |
| D3D12 device | 21 | `CreateDepthStencilView` | Implemented | `src/d3d12.cpp:826` `deviceCreateDsv` | CPU descriptor entry write/copy; handles are address tokens, not GPU descriptors |
| D3D12 device | 22 | `CreateSampler` | Implemented | `src/d3d12.cpp:836` `deviceCreateSampler` | CPU descriptor entry write/copy; handles are address tokens, not GPU descriptors |
| D3D12 device | 23 | `CopyDescriptors` | Implemented | `src/d3d12.cpp:843` `deviceCopyDescriptors` | CPU descriptor entry write/copy for all four valid heap types; handles are address tokens, not GPU descriptors |
| D3D12 device | 24 | `CopyDescriptorsSimple` | Implemented | `src/d3d12.cpp:879` `deviceCopyDescriptorsSimple` | CPU descriptor entry write/copy for all four valid heap types; handles are address tokens, not GPU descriptors |
| D3D12 device | 25 | `GetResourceAllocationInfo` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Hidden result pointer included in arity; arity-correct stub; no shim behavior |
| D3D12 device | 26 | `GetCustomHeapProperties` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Hidden result pointer included in arity; arity-correct stub; no shim behavior |
| D3D12 device | 27 | `CreateCommittedResource` | Implemented | `src/d3d12.cpp:724` `deviceCreateResource` | Creates a committed buffer/Texture2D with CPU mirror and optional backend handle |
| D3D12 device | 28 | `CreateHeap` | Implemented | `src/d3d12.cpp:983` `deviceCreateNativeHeap` | CPU-only heap object; no GPU memory is allocated |
| D3D12 device | 29 | `CreatePlacedResource` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Correct behavior needs GPU memory/driver state; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 device | 30 | `CreateReservedResource` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Correct behavior needs GPU memory/driver state; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 device | 31 | `CreateSharedHandle` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Correct behavior needs GPU memory/driver state; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 device | 32 | `OpenSharedHandle` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Correct behavior needs GPU memory/driver state; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 device | 33 | `OpenSharedHandleByName` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Correct behavior needs GPU memory/driver state; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 device | 34 | `MakeResident` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Correct behavior needs GPU memory/driver state; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 device | 35 | `Evict` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Correct behavior needs GPU memory/driver state; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 device | 36 | `CreateFence` | Implemented | `src/d3d12.cpp:944` `deviceCreateFence` | CPU-side fence object with mutex/condition variable; no GPU timeline |
| D3D12 device | 37 | `GetDeviceRemovedReason` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Correct behavior needs GPU memory/driver state; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 device | 38 | `GetCopyableFootprints` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 device | 39 | `CreateQueryHeap` | Implemented | `src/d3d12.cpp:962` `deviceCreateQueryHeap` | CPU-side query-heap object only; no GPU query results |
| D3D12 device | 40 | `SetStablePowerState` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Correct behavior needs GPU memory/driver state; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 device | 41 | `CreateCommandSignature` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Correct behavior needs GPU memory/driver state; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 device | 42 | `GetResourceTiling` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Correct behavior needs GPU memory/driver state; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 device | 43 | `GetAdapterLuid` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Correct behavior needs GPU memory/driver state; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
### ID3D12CommandQueue
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D12 command queue | 0 | `QueryInterface` | Implemented | `src/d3d12.cpp:1567` `queueQuery` | COM identity; supported IIDs share one refcount |
| D3D12 command queue | 1 | `AddRef` | Implemented | `src/d3d12.cpp:586` `queueAddRef` | Shared shim refcount |
| D3D12 command queue | 2 | `Release` | Implemented | `src/d3d12.cpp:1579` `queueRelease` | Shared shim refcount |
| D3D12 command queue | 3 | `GetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 command queue | 4 | `SetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 command queue | 5 | `SetPrivateDataInterface` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 command queue | 6 | `SetName` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 command queue | 7 | `GetDevice` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 command queue | 8 | `UpdateTileMappings` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Tile mappings require GPU memory management; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 command queue | 9 | `CopyTileMappings` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Tile mappings require GPU memory management; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 command queue | 10 | `ExecuteCommandLists` | Implemented | `src/d3d12.cpp:1637` `queueExecute` | Replays recorded commands synchronously through CPU mirror and optional Backend |
| D3D12 command queue | 11 | `SetMarker` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 command queue | 12 | `BeginEvent` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 command queue | 13 | `EndEvent` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 command queue | 14 | `Signal` | Implemented | `src/d3d12.cpp:1659` `queueSignal` | CPU-side fence signal under mutex; no GPU timeline |
| D3D12 command queue | 15 | `Wait` | Implemented | `src/d3d12.cpp:1674` `queueWait` | CPU-side condition-variable wait; no GPU timeline |
| D3D12 command queue | 16 | `GetTimestampFrequency` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | GPU timestamp counters need driver state; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 command queue | 17 | `GetClockCalibration` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | GPU timestamp counters need driver state; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 command queue | 18 | `GetDesc` | Implemented | `src/d3d12.cpp:1653` `queueGetDesc` | Returns the stored command queue desc |
### ID3D12CommandAllocator
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D12 command allocator | 0 | `QueryInterface` | Implemented | `src/d3d12.cpp:1098` `allocatorQuery` | COM identity; supported IIDs share one refcount |
| D3D12 command allocator | 1 | `AddRef` | Implemented | `src/d3d12.cpp:584` `allocatorAddRef` | Shared shim refcount |
| D3D12 command allocator | 2 | `Release` | Implemented | `src/d3d12.cpp:1110` `allocatorRelease` | Shared shim refcount |
| D3D12 command allocator | 3 | `GetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 command allocator | 4 | `SetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 command allocator | 5 | `SetPrivateDataInterface` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 command allocator | 6 | `SetName` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 command allocator | 7 | `GetDevice` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 command allocator | 8 | `Reset` | Approximated | `src/d3d12.cpp:1114` `allocatorReset` | Only validates the allocator face and returns S_OK/E_INVALIDARG; no command state is reset |
### ID3D12GraphicsCommandList
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D12 graphics command list | 0 | `QueryInterface` | Implemented | `src/d3d12.cpp:1136` `listQuery` | COM identity; supported IIDs share one refcount |
| D3D12 graphics command list | 1 | `AddRef` | Implemented | `src/d3d12.cpp:585` `listAddRef` | Shared shim refcount |
| D3D12 graphics command list | 2 | `Release` | Implemented | `src/d3d12.cpp:1148` `listRelease` | Shared shim refcount |
| D3D12 graphics command list | 3 | `GetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 4 | `SetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 5 | `SetPrivateDataInterface` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 6 | `SetName` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 7 | `GetDevice` | Implemented | `src/d3d12.cpp:1158` `listGetDevice` | Returns the owning D3D12 device |
| D3D12 graphics command list | 8 | `GetType` | Implemented | `src/d3d12.cpp:1150` `listGetType` | Returns the recorded command-list type |
| D3D12 graphics command list | 9 | `Close` | Approximated | `src/d3d12.cpp:1163` `listClose` | Tracks minimal command-list state; no GPU command buffer |
| D3D12 graphics command list | 10 | `Reset` | Approximated | `src/d3d12.cpp:1173` `listReset` | Tracks minimal command-list state; no GPU command buffer |
| D3D12 graphics command list | 11 | `ClearState` | Approximated | `src/d3d12.cpp:1183` `listClearState` | Tracks minimal command-list state; no GPU command buffer |
| D3D12 graphics command list | 12 | `DrawInstanced` | Implemented | `src/d3d12.cpp:1440` `listDraw` | Records a draw command for synchronous replay |
| D3D12 graphics command list | 13 | `DrawIndexedInstanced` | Implemented | `src/d3d12.cpp:1448` `listDrawIndexed` | Records an indexed draw command for synchronous replay |
| D3D12 graphics command list | 14 | `Dispatch` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 15 | `CopyBufferRegion` | Implemented | `src/d3d12.cpp:1473` `listCopyBufferRegion` | Records a buffer copy replayed on the CPU mirror |
| D3D12 graphics command list | 16 | `CopyTextureRegion` | Implemented | `src/d3d12.cpp:1517` `listCopyTextureRegion` | Records a texture copy replayed on the CPU mirror |
| D3D12 graphics command list | 17 | `CopyResource` | Implemented | `src/d3d12.cpp:1499` `listCopyResource` | Records a whole-resource copy replayed on the CPU mirror |
| D3D12 graphics command list | 18 | `CopyTiles` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Tile mappings require GPU memory management; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 graphics command list | 19 | `ResolveSubresource` | Approximated | `src/d3d12.cpp:1548` `listResolve` | MSAA resolve is a whole-resource copy; no sampled-resolve shader |
| D3D12 graphics command list | 20 | `IASetPrimitiveTopology` | Implemented | `src/d3d12.cpp:1190` `listTopology` | Records state for synchronous replay through CPU mirror and optional Backend |
| D3D12 graphics command list | 21 | `RSSetViewports` | Implemented | `src/d3d12.cpp:1198` `listViewports` | Records state for synchronous replay through CPU mirror and optional Backend |
| D3D12 graphics command list | 22 | `RSSetScissorRects` | Implemented | `src/d3d12.cpp:1212` `listScissors` | Records state for synchronous replay through CPU mirror and optional Backend |
| D3D12 graphics command list | 23 | `OMSetBlendFactor` | Approximated | `src/d3d12.cpp:1225` `listBlendFactor` | Value recorded but backend blend/stencil equation is fixed |
| D3D12 graphics command list | 24 | `OMSetStencilRef` | Approximated | `src/d3d12.cpp:1232` `listStencilRef` | Value recorded but backend blend/stencil equation is fixed |
| D3D12 graphics command list | 25 | `SetPipelineState` | Implemented | `src/d3d12.cpp:1238` `listPipelineState` | Binds stored pipeline blend/cull/depth state for replay |
| D3D12 graphics command list | 26 | `ResourceBarrier` | Approximated | `src/d3d12.cpp:1252` `listResourceBarrier` | Resource barriers and discard are explicit no-ops |
| D3D12 graphics command list | 27 | `ExecuteBundle` | Implemented | `src/d3d12.cpp:1259` `listExecuteBundle` | Replays a recorded bundle synchronously |
| D3D12 graphics command list | 28 | `SetDescriptorHeaps` | Implemented | `src/d3d12.cpp:1269` `listSetHeaps` | Records CPU descriptor heaps for root-table routing |
| D3D12 graphics command list | 29 | `SetComputeRootSignature` | Approximated | `src/d3d12.cpp:1283` `listRootSignature` | Source installs the graphics root-signature binder in the compute signature slot; no compute signature behavior |
| D3D12 graphics command list | 30 | `SetGraphicsRootSignature` | Implemented | `src/d3d12.cpp:1283` `listRootSignature` | Binds the stored root-signature blob for graphics |
| D3D12 graphics command list | 31 | `SetComputeRootDescriptorTable` | Approximated | `src/d3d12.cpp:1291` `listRootTable` | Source installs the graphics root-table binder in the compute root-table slot; no compute table behavior |
| D3D12 graphics command list | 32 | `SetGraphicsRootDescriptorTable` | Implemented | `src/d3d12.cpp:1291` `listRootTable` | Routes a graphics root table through CPU descriptor tokens |
| D3D12 graphics command list | 33 | `SetComputeRoot32BitConstant` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct `E_NOTIMPL` stub; no shim behavior |
| D3D12 graphics command list | 34 | `SetGraphicsRoot32BitConstant` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 35 | `SetComputeRoot32BitConstants` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 36 | `SetGraphicsRoot32BitConstants` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 37 | `SetComputeRootConstantBufferView` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 38 | `SetGraphicsRootConstantBufferView` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 39 | `SetComputeRootShaderResourceView` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 40 | `SetGraphicsRootShaderResourceView` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 41 | `SetComputeRootUnorderedAccessView` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 42 | `SetGraphicsRootUnorderedAccessView` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 43 | `IASetIndexBuffer` | Implemented | `src/d3d12.cpp:1326` `listIndexBuffer` | Records state for synchronous replay through CPU mirror and optional Backend |
| D3D12 graphics command list | 44 | `IASetVertexBuffers` | Implemented | `src/d3d12.cpp:1305` `listVertexBuffers` | Records state for synchronous replay through CPU mirror and optional Backend |
| D3D12 graphics command list | 45 | `SOSetTargets` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 46 | `OMSetRenderTargets` | Implemented | `src/d3d12.cpp:1346` `listRenderTargets` | Records state for synchronous replay through CPU mirror and optional Backend |
| D3D12 graphics command list | 47 | `ClearDepthStencilView` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 48 | `ClearRenderTargetView` | Implemented | `src/d3d12.cpp:1364` `listClear` | Records a render-target clear that clears the CPU surface, then uploads it via mirrorResource; no direct Backend::clear |
| D3D12 graphics command list | 49 | `ClearUnorderedAccessViewUint` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 50 | `ClearUnorderedAccessViewFloat` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 51 | `DiscardResource` | Approximated | `src/d3d12.cpp:1252` `listResourceBarrier` | Resource barriers and discard are explicit no-ops |
| D3D12 graphics command list | 52 | `BeginQuery` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Query/predication semantics need GPU timing; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 graphics command list | 53 | `EndQuery` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Query/predication semantics need GPU timing; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 graphics command list | 54 | `ResolveQueryData` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Query timing/result state needs GPU/driver state; source stub; no fabricated GPU results |
| D3D12 graphics command list | 55 | `SetPredication` | Hardware-only | `src/d3d12.cpp:initVtables/fillStubs` | Query/predication semantics need GPU timing; source stub; no hardware GPU ICD (SwiftShader software ICD via VK_ICD_FILENAMES) |
| D3D12 graphics command list | 56 | `SetMarker` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 57 | `BeginEvent` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 58 | `EndEvent` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 graphics command list | 59 | `ExecuteIndirect` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
### ID3D12DescriptorHeap
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D12 descriptor heap | 0 | `QueryInterface` | Implemented | `src/d3d12.cpp:1053` `heapQuery` | COM identity; supported IIDs share one refcount |
| D3D12 descriptor heap | 1 | `AddRef` | Implemented | `src/d3d12.cpp:583` `heapAddRef` | Shared shim refcount |
| D3D12 descriptor heap | 2 | `Release` | Implemented | `src/d3d12.cpp:1065` `heapRelease` | Shared shim refcount |
| D3D12 descriptor heap | 3 | `GetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 descriptor heap | 4 | `SetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 descriptor heap | 5 | `SetPrivateDataInterface` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 descriptor heap | 6 | `SetName` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 descriptor heap | 7 | `GetDevice` | Implemented | `src/d3d12.cpp:1069` `heapGetDevice` | Returns stored heap state or CPU descriptor handle |
| D3D12 descriptor heap | 8 | `GetDesc` | Implemented | `src/d3d12.cpp:1074` `heapGetDesc` | Returns stored heap state or CPU descriptor handle |
| D3D12 descriptor heap | 9 | `GetCPUDescriptorHandleForHeapStart` | Implemented | `src/d3d12.cpp:1082` `heapCpuStart` | Returns stored heap state or CPU descriptor handle |
| D3D12 descriptor heap | 10 | `GetGPUDescriptorHandleForHeapStart` | Approximated | `src/d3d12.cpp:1089` `heapGpuStart` | Returns zero GPU descriptor handle; no GPU-visible descriptors |
### ID3D12Resource
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D12 resource | 0 | `QueryInterface` | Implemented | `src/d3d12.cpp:1005` `resourceQuery` | COM identity; supported IIDs share one refcount |
| D3D12 resource | 1 | `AddRef` | Implemented | `src/d3d12.cpp:582` `resourceAddRef` | Shared shim refcount |
| D3D12 resource | 2 | `Release` | Implemented | `src/d3d12.cpp:1017` `resourceRelease` | Shared shim refcount |
| D3D12 resource | 3 | `GetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 resource | 4 | `SetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 resource | 5 | `SetPrivateDataInterface` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 resource | 6 | `SetName` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 resource | 7 | `GetDevice` | Implemented | `src/d3d12.cpp:1019` `resourceGetDevice` | Returns the owning D3D12 device |
| D3D12 resource | 8 | `Map` | Implemented | `src/d3d12.cpp:1024` `resourceMap` | Maps committed resource CPU mirror bytes |
| D3D12 resource | 9 | `Unmap` | Approximated | `src/d3d12.cpp:1038` `resourceUnmap` | Unmap is a no-op; CPU mirror stays authoritative |
| D3D12 resource | 10 | `GetDesc` | Implemented | `src/d3d12.cpp:1045` `resourceGetDesc` | Returns the stored resource desc |
| D3D12 resource | 11 | `GetGPUVirtualAddress` | Approximated | `src/d3d12.cpp:1040` `resourceAddress` | Returns the CPU surface pointer as a u64; no GPU allocation |
| D3D12 resource | 12 | `WriteToSubresource` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 resource | 13 | `ReadFromSubresource` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 resource | 14 | `GetHeapProperties` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
### ID3D12Debug
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D12 debug | 0 | `QueryInterface` | Implemented | `src/d3d12.cpp:1784` `debugQuery` | COM identity; supported IIDs share one refcount |
| D3D12 debug | 1 | `AddRef` | Implemented | `src/d3d12.cpp:587` `debugAddRef` | Shared shim refcount |
| D3D12 debug | 2 | `Release` | Implemented | `src/d3d12.cpp:1793` `debugRelease` | Shared shim refcount |
| D3D12 debug | 3 | `EnableDebugLayer` | Approximated | `src/d3d12.cpp:1795` `debugEnableLayer` | No debug layer is loaded |

### ID3D12PipelineState
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D12 pipeline state | 0 | `QueryInterface` | Implemented | `src/d3d12.cpp:1710` `pipelineQuery` | COM identity; supported IIDs share one refcount |
| D3D12 pipeline state | 1 | `AddRef` | Implemented | `src/d3d12.cpp:588` `pipelineAddRef` | Shared shim refcount |
| D3D12 pipeline state | 2 | `Release` | Implemented | `src/d3d12.cpp:1722` `pipelineRelease` | Shared shim refcount |
| D3D12 pipeline state | 3 | `GetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 pipeline state | 4 | `SetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 pipeline state | 5 | `SetPrivateDataInterface` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 pipeline state | 6 | `SetName` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 pipeline state | 7 | `GetDevice` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 pipeline state | 8 | `GetCachedBlob` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |

### ID3D12RootSignature
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D12 root signature | 0 | `QueryInterface` | Implemented | `src/d3d12.cpp:1726` `rootQuery` | COM identity; supported IIDs share one refcount |
| D3D12 root signature | 1 | `AddRef` | Implemented | `src/d3d12.cpp:589` `rootAddRef` | Shared shim refcount |
| D3D12 root signature | 2 | `Release` | Implemented | `src/d3d12.cpp:1738` `rootRelease` | Shared shim refcount |
| D3D12 root signature | 3 | `GetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 root signature | 4 | `SetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 root signature | 5 | `SetPrivateDataInterface` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 root signature | 6 | `SetName` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 root signature | 7 | `GetDevice` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |

### ID3D12Fence
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D12 fence | 0 | `QueryInterface` | Implemented | `src/d3d12.cpp:1740` `fenceQuery` | COM identity; supported IIDs share one refcount |
| D3D12 fence | 1 | `AddRef` | Implemented | `src/d3d12.cpp:590` `fenceAddRef` | Shared shim refcount |
| D3D12 fence | 2 | `Release` | Implemented | `src/d3d12.cpp:1752` `fenceRelease` | Shared shim refcount |
| D3D12 fence | 3 | `GetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 fence | 4 | `SetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 fence | 5 | `SetPrivateDataInterface` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 fence | 6 | `SetName` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 fence | 7 | `GetDevice` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 fence | 8 | `GetCompletedValue` | Implemented | `src/d3d12.cpp:1684` `fenceValue` | CPU-side fence value; no GPU timeline |
| D3D12 fence | 9 | `SetEventOnCompletion` | Unsupported | `src/d3d12.cpp:1706` `fenceSetEvent` | Explicit E_NOTIMPL; no event signaling on CPU-only fences |
| D3D12 fence | 10 | `Signal` | Implemented | `src/d3d12.cpp:1692` `fenceSignal` | CPU-side signal under mutex; no GPU timeline |

### ID3D12QueryHeap
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D12 query heap | 0 | `QueryInterface` | Implemented | `src/d3d12.cpp:1754` `queryHeapQuery` | COM identity; supported IIDs share one refcount |
| D3D12 query heap | 1 | `AddRef` | Implemented | `src/d3d12.cpp:591` `queryAddRef` | Shared shim refcount |
| D3D12 query heap | 2 | `Release` | Implemented | `src/d3d12.cpp:1766` `queryRelease` | Shared shim refcount |
| D3D12 query heap | 3 | `GetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 query heap | 4 | `SetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 query heap | 5 | `SetPrivateDataInterface` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 query heap | 6 | `SetName` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 query heap | 7 | `GetDevice` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |

### ID3D12Heap
| API/interface | Slot | Method | Status | Evidence | Gap note |
| --- | ---: | --- | --- | --- | --- |
| D3D12 heap | 0 | `QueryInterface` | Implemented | `src/d3d12.cpp:1768` `nativeHeapQuery` | COM identity; supported IIDs share one refcount |
| D3D12 heap | 1 | `AddRef` | Implemented | `src/d3d12.cpp:592` `nativeHeapAddRef` | Shared shim refcount |
| D3D12 heap | 2 | `Release` | Implemented | `src/d3d12.cpp:1780` `nativeHeapRelease` | Shared shim refcount |
| D3D12 heap | 3 | `GetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 heap | 4 | `SetPrivateData` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 heap | 5 | `SetPrivateDataInterface` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 heap | 6 | `SetName` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 heap | 7 | `GetDevice` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |
| D3D12 heap | 8 | `GetDesc` | Unsupported | `src/d3d12.cpp:initVtables/fillStubs` | Arity-correct stub; no shim behavior |

### Exports
| API/interface | Method/slot | Status | Evidence | Gap note |
| --- | --- | --- | --- | --- |
| Direct3D 12 | `D3D12CreateDevice` | Approximated | `src/d3d12.cpp:776` `D3D12CreateDevice` | Creates a software device; adapter and feature level ignored |
| Direct3D 12 | `D3D12GetDebugInterface` | Implemented | `src/d3d12.cpp:793` `D3D12GetDebugInterface` | Creates shim debug face for the supported IID only |
## Glide — merged
Source: `src/glide.cpp`; per-API notes: `docs/FEATURE_MATRIX_GLIDE.md`. The 43 declared Glide 2.x/3.x exports plus 19 additional Glide/diagnostic exports are listed below. Vertex/texture/state/draw calls are routed through `ov::Backend`; software fallback is never reported as hardware output. Unexported Glide 2.x/3.x entry points listed as absent in the per-API matrix have no row here because this tree does not declare or export them.
### Exports
| API/interface | Method/slot | Status | Evidence | Gap note |
| --- | --- | --- | --- | --- |
| Glide | `grGlideInit` | Implemented | `src/glide.cpp:763` `grGlideInit` | Selects hardware backend when available, otherwise the internal software backend |
| Glide | `grGlideShutdown` | Implemented | `src/glide.cpp:800` `grGlideShutdown` | Releases backend resources |
| Glide | `grSstWinOpen` | Approximated | `src/glide.cpp:810` `grSstWinOpen` | Creates an ARGB8888 target from resolution enum; window/refresh/format/buffer args ignored |
| Glide | `grSstWinClose` | Approximated | `src/glide.cpp:843` `grSstWinClose` | No-op close; rendering state survives |
| Glide | `grColorPackRGBA` | Implemented | `src/glide.cpp:845` `grColorPackRGBA` | Packs low 8 bits of each component into ARGB |
| Glide | `grVertexLayout` | Approximated | `src/glide.cpp:849` `grVertexLayout` | Redirects field words; vertex decoding remains the fixed classic GrVertex layout |
| Glide | `grDrawPoint` | Implemented | `src/glide.cpp:860` `grDrawPoint` | Submits one point to Backend; no texture or fog sampling for points |
| Glide | `grDrawLine` | Implemented | `src/glide.cpp:868` `grDrawLine` | Submits one line to Backend; no texture or fog sampling for lines |
| Glide | `grDrawTriangle` | Implemented | `src/glide.cpp:876` `grDrawTriangle` | Submits one textured/fogged/clipped triangle to Backend |
| Glide | `grDrawVertexArray` | Approximated | `src/glide.cpp:885` `grDrawVertexArray` | Draws point/line/triangle/line-strip arrays; GR_POLYGON is rejected |
| Glide | `grDrawVertexArrayLinear` | Approximated | `src/glide.cpp:905` `grDrawVertexArrayLinear` | Draws with caller byte stride; GR_POLYGON is rejected |
| Glide | `guDrawTriangleWithClip` | Approximated | `src/glide.cpp:919` `guDrawTriangleWithClip` | Delegates to grDrawTriangle; void return; no separate clipping path |
| Glide | `grBufferClear` | Implemented | `src/glide.cpp:924` `grBufferClear` | Clears color and normalized depth through Backend |
| Glide | `grBufferNumPending` | Approximated | `src/glide.cpp:935` `grBufferNumPending` | Always 0; submission is synchronous |
| Glide | `grBufferSwap` | Approximated | `src/glide.cpp:937` `grBufferSwap` | Calls Backend::present and counts the swap; no WSI/window output |
| Glide | `grFinish` | Approximated | `src/glide.cpp:951` `grFinish` | No-op; synchronous backend |
| Glide | `grSstIdle` | Approximated | `src/glide.cpp:953` `grSstIdle` | No-op; synchronous backend |
| Glide | `grSstIsBusy` | Approximated | `src/glide.cpp:955` `grSstIsBusy` | Always FXFALSE; no queued GPU work is modeled |
| Glide | `grSstVideoLine` | Approximated | `src/glide.cpp:957` `grSstVideoLine` | Always 0; no scanout source |
| Glide | `grSstVRetraceOn` | Approximated | `src/glide.cpp:959` `grSstVRetraceOn` | Always FXFALSE; no retrace source |
| Glide | `grSstScreenHeight` | Implemented | `src/glide.cpp:961` `grSstScreenHeight` | Returns current target height |
| Glide | `grSstScreenWidth` | Implemented | `src/glide.cpp:967` `grSstScreenWidth` | Returns current target width |
| Glide | `grSstStatus` | Approximated | `src/glide.cpp:973` `grSstStatus` | Always 0; no hardware status register |
| Glide | `grAlphaBlendFunction` | Approximated | `src/glide.cpp:975` `grAlphaBlendFunction` | Only a fixed set of RGB blend pairs maps; alpha factors are tracked but not applied separately |
| Glide | `grAlphaTestFunction` | Approximated | `src/glide.cpp:988` `grAlphaTestFunction` | LESS/LEQUAL invert alpha; EQUAL/NOTEQUAL approximate; NEVER rejects draws |
| Glide | `grAlphaTestReferenceValue` | Implemented | `src/glide.cpp:998` `grAlphaTestReferenceValue` | Stores the alpha-test reference |
| Glide | `grClipWindow` | Implemented | `src/glide.cpp:1005` `grClipWindow` | Clamps to surface and sets scissor state |
| Glide | `grColorMask` | Approximated | `src/glide.cpp:1019` `grColorMask` | RGB mask suppresses draws; alpha writes cannot be isolated |
| Glide | `grCullMode` | Implemented | `src/glide.cpp:1025` `grCullMode` | Maps DISABLE/NEGATIVE/POSITIVE to backend cull state |
| Glide | `grDepthBufferFunction` | Approximated | `src/glide.cpp:1034` `grDepthBufferFunction` | Inverts or approximates unsupported comparisons; single rasterizer comparison |
| Glide | `grDepthBufferMode` | Approximated | `src/glide.cpp:1044` `grDepthBufferMode` | W-buffer converts oow to a usable depth; no separate w-buffer storage |
| Glide | `grDepthMask` | Implemented | `src/glide.cpp:1053` `grDepthMask` | Enables/disables depth writes through Backend |
| Glide | `grDisableAllEffects` | Implemented | `src/glide.cpp:1059` `grDisableAllEffects` | Resets blend, cull, depth, alpha, fog and texture bindings |
| Glide | `grFogColorValue` | Implemented | `src/glide.cpp:1064` `grFogColorValue` | Stores packed 0x00RRGGBB fog color |
| Glide | `grFogMode` | Approximated | `src/glide.cpp:1070` `grFogMode` | All fog modes share one linear range; points and lines are not fogged |
| Glide | `grTexClampMode` | Approximated | `src/glide.cpp:1079` `grTexClampMode` | Per-TMU state stored; only the most recently bound TMU affects drawing |
| Glide | `grTexFilterMode` | Approximated | `src/glide.cpp:1094` `grTexFilterMode` | Per-TMU state stored; min and mag collapse to one mode |
| Glide | `grGet` | Implemented | `src/glide.cpp:1108` `grGet` | Reports header pnames, fixed limits and live viewport |
| Glide | `grGetString` | Implemented | `src/glide.cpp:1149` `grGetString` | Reports vendor/renderer/version; renderer identifies software vs hardware |
| Glide | `grViewport` | Implemented | `src/glide.cpp:1164` `grViewport` | Bounds-checks and sets backend viewport |
| Glide | `grLfbReadRegion` | Approximated | `src/glide.cpp:1174` `grLfbReadRegion` | ARGB8888 rows from the CPU mirror only; back-buffer reads fail on hardware backends |
| Glide | `guEndianSwapBytes` | Implemented | `src/glide.cpp:1203` `guEndianSwapBytes` | 16-bit byte swap |
| Glide | `guEndianSwapWords` | Implemented | `src/glide.cpp:1207` `guEndianSwapWords` | 32-bit word swap |
| Glide | `grTexDownloadMipMap` | Approximated | `src/glide.cpp:1354` `grTexDownloadMipMap` | Base level only; evenOdd and info fields ignored |
| Glide | `grTexSource` | Implemented | `src/glide.cpp:1398` `grTexSource` | Binds a previously downloaded address to a TMU |
| Glide | `grTexDownloadTable` | Approximated | `src/glide.cpp:1343` `grTexDownloadTable` | Only type 0 with 256 packed ARGB8888 palette entries |
| Glide | `grTexCalcMemRequired` | Implemented | `src/glide.cpp:1327` `grTexCalcMemRequired` | Returns bytes for the base level; 0 for invalid inputs |
| Glide | `grTexMinAddress` | Approximated | `src/glide.cpp:1332` `grTexMinAddress` | Returns fixed flat range start 0 for TMU0/TMU1; ignores bound texture |
| Glide | `grTexMaxAddress` | Approximated | `src/glide.cpp:1337` `grTexMaxAddress` | Returns fixed flat range end 0x100000; ignores TMU and bound texture |
| Glide | `grTexMultibase` | Approximated | `src/glide.cpp:1418` `grTexMultibase` | Flag recorded and error set; no multibase addressing |
| Glide | `grTexLodBiasValue` | Approximated | `src/glide.cpp:1427` `grTexLodBiasValue` | Bias recorded and error set; no LOD selection |
| Glide | `grFogTable` | Approximated | `src/glide.cpp:1316` `grFogTable` | 64 entries converted to a linear fog range |
| Glide | `grLfbLock` | Approximated | `src/glide.cpp:1216` `grLfbLock` | Locks a CPU copy; SDK 2.x type/writeMode/origin arguments, no streaming argument; type and pixel pipeline ignored |
| Glide | `grLfbUnlock` | Implemented | `src/glide.cpp:1251` `grLfbUnlock` | SDK 2.x signature; writes the CPU copy back when lfbPtr still matches the internal mirror |
| Glide | `grLfbWriteRegion` | Implemented | `src/glide.cpp:1278` `grLfbWriteRegion` | Writes 565/1555/888/8888 source rows with byte stride |
| Glide | `grLfbConstantAlpha` | Approximated | `src/glide.cpp:1306` `grLfbConstantAlpha` | Stored for LFB writes; no constant-fill path is exposed |
| Glide | `grLfbConstantDepth` | Approximated | `src/glide.cpp:1311` `grLfbConstantDepth` | Stored for LFB writes; no constant-fill path is exposed |
| Glide | `grLoadGammaTable` | Unsupported | `src/glide.cpp:1436` `grLoadGammaTable` | Explicit error; no gamma stage in Backend |
| Glide | `grChromakeyMode` | Unsupported | `src/glide.cpp:1445` `grChromakeyMode` | Explicit error; no color-key stage |
| Glide | `grChromakeyValue` | Unsupported | `src/glide.cpp:1451` `grChromakeyValue` | Explicit error; no color-key stage |
| Glide | `ov_glideLastError` | Implemented | `src/glide.cpp:1457` `ov_glideLastError` | Diagnostic; returns the last error string or NULL |
| Glide | `ov_glideDiagnostics` | Implemented | `src/glide.cpp:1463` `ov_glideDiagnostics` | Diagnostic; returns thread-local backend/state/binding snapshot |
## C ABI
All 29 ov_* declarations in include/ov/ov.h are implemented in src/api.cpp.
### Exports
| API/interface | Method/slot | Status | Evidence | Gap note |
| --- | --- | --- | --- | --- |
| C ABI | `ov_version` | Implemented | `src/api.cpp:58` `ov_version` | Returns static 0.2.0 version string |
| C ABI | `ov_surface_create` | Implemented | `src/api.cpp:60` `ov_surface_create` | Creates a software surface for supported formats |
| C ABI | `ov_surface_destroy` | Implemented | `src/api.cpp:69` `ov_surface_destroy` | Frees a shim surface |
| C ABI | `ov_surface_width` | Implemented | `src/api.cpp:71` `ov_surface_width` | Returns stored width |
| C ABI | `ov_surface_height` | Implemented | `src/api.cpp:73` `ov_surface_height` | Returns stored height |
| C ABI | `ov_surface_clear` | Implemented | `src/api.cpp:75` `ov_surface_clear` | Fills surface with ARGB color |
| C ABI | `ov_surface_pixel` | Implemented | `src/api.cpp:79` `ov_surface_pixel` | Reads one converted ARGB pixel |
| C ABI | `ov_surface_set` | Implemented | `src/api.cpp:83` `ov_surface_set` | Writes one converted ARGB pixel |
| C ABI | `ov_surface_blit` | Implemented | `src/api.cpp:87` `ov_surface_blit` | Software blit with keys, clipping and stretch |
| C ABI | `ov_rasterizer_create` | Implemented | `src/api.cpp:99` `ov_rasterizer_create` | Creates rasterizer bound to a target surface |
| C ABI | `ov_rasterizer_destroy` | Implemented | `src/api.cpp:103` `ov_rasterizer_destroy` | Frees rasterizer |
| C ABI | `ov_rasterizer_set_viewport` | Implemented | `src/api.cpp:105` `ov_rasterizer_set_viewport` | Sets software viewport |
| C ABI | `ov_rasterizer_set_transform` | Implemented | `src/api.cpp:110` `ov_rasterizer_set_transform` | Stores view/projection/world matrix |
| C ABI | `ov_rasterizer_set_texture` | Implemented | `src/api.cpp:117` `ov_rasterizer_set_texture` | Binds a surface texture; caller must keep it alive |
| C ABI | `ov_rasterizer_set_blend` | Implemented | `src/api.cpp:121` `ov_rasterizer_set_blend` | Selects software blend mode |
| C ABI | `ov_rasterizer_set_depth_test` | Implemented | `src/api.cpp:125` `ov_rasterizer_set_depth_test` | Enables/disables software depth test |
| C ABI | `ov_rasterizer_set_fog` | Implemented | `src/api.cpp:129` `ov_rasterizer_set_fog` | Configures software fog |
| C ABI | `ov_rasterizer_clear` | Implemented | `src/api.cpp:134` `ov_rasterizer_clear` | Clears color and depth |
| C ABI | `ov_rasterizer_draw_triangles` | Implemented | `src/api.cpp:138` `ov_rasterizer_draw_triangles` | Draws 10-float-vertex triangles |
| C ABI | `ov_rasterizer_draw_lines` | Implemented | `src/api.cpp:144` `ov_rasterizer_draw_lines` | Draws 10-float-vertex lines |
| C ABI | `ov_config_load` | Implemented | `src/api.cpp:149` `ov_config_load` | Parses INI-style key=value text |
| C ABI | `ov_config_free` | Implemented | `src/api.cpp:158` `ov_config_free` | Frees config object |
| C ABI | `ov_config_get_int` | Implemented | `src/api.cpp:160` `ov_config_get_int` | Returns integer value or fallback |
| C ABI | `ov_config_get_bool` | Implemented | `src/api.cpp:164` `ov_config_get_bool` | Returns boolean value or fallback |
| C ABI | `ov_config_get_string` | Implemented | `src/api.cpp:168` `ov_config_get_string` | Returns value or fallback in thread-local buffer |
| C ABI | `ov_config_set_int` | Implemented | `src/api.cpp:175` `ov_config_set_int` | Stores integer value |
| C ABI | `ov_config_set_bool` | Implemented | `src/api.cpp:179` `ov_config_set_bool` | Stores boolean value |
| C ABI | `ov_config_set_string` | Implemented | `src/api.cpp:183` `ov_config_set_string` | Stores string value |
| C ABI | `ov_config_save` | Implemented | `src/api.cpp:187` `ov_config_save` | Writes INI-style key=value text |
## Rust wrapper
The safe Rust crate declares all 29 C ABI functions and exposes 30 public wrapper methods/functions. Constants are not counted as methods.
### Exports
| API/interface | Method/slot | Status | Evidence | Gap note |
| --- | --- | --- | --- | --- |
| Rust wrapper | `version` | Implemented | `../../rust/src/lib.rs` | Wraps ov_version into an owned String |
| Rust wrapper | `Surface::new` | Implemented | `../../rust/src/lib.rs` | Returns Option from null-check of ov_surface_create |
| Rust wrapper | `Surface::as_ptr` | Implemented | `../../rust/src/lib.rs` | Exposes the raw pointer for FFI use |
| Rust wrapper | `Surface::width` | Implemented | `../../rust/src/lib.rs` | Wraps ov_surface_width |
| Rust wrapper | `Surface::height` | Implemented | `../../rust/src/lib.rs` | Wraps ov_surface_height |
| Rust wrapper | `Surface::clear` | Implemented | `../../rust/src/lib.rs` | Wraps ov_surface_clear |
| Rust wrapper | `Surface::pixel` | Implemented | `../../rust/src/lib.rs` | Wraps ov_surface_pixel |
| Rust wrapper | `Surface::set` | Implemented | `../../rust/src/lib.rs` | Wraps ov_surface_set |
| Rust wrapper | `Surface::blit` | Implemented | `../../rust/src/lib.rs` | Wraps ov_surface_blit; converts nonzero result to bool |
| Rust wrapper | `Surface::drop` | Implemented | `../../rust/src/lib.rs` | Calls ov_surface_destroy |
| Rust wrapper | `Rasterizer<'a>::new` | Implemented | `../../rust/src/lib.rs` | Creates rasterizer with borrow of target surface |
| Rust wrapper | `Rasterizer::set_viewport` | Implemented | `../../rust/src/lib.rs` | Wraps ov_rasterizer_set_viewport |
| Rust wrapper | `Rasterizer::set_transform` | Implemented | `../../rust/src/lib.rs` | Wraps ov_rasterizer_set_transform with &[f32;16] |
| Rust wrapper | `Rasterizer::set_texture` | Implemented | `../../rust/src/lib.rs` | Wraps ov_rasterizer_set_texture; texture lifetime is not pinned |
| Rust wrapper | `Rasterizer::set_blend` | Implemented | `../../rust/src/lib.rs` | Wraps ov_rasterizer_set_blend |
| Rust wrapper | `Rasterizer::set_depth_test` | Implemented | `../../rust/src/lib.rs` | Wraps ov_rasterizer_set_depth_test |
| Rust wrapper | `Rasterizer::set_fog` | Implemented | `../../rust/src/lib.rs` | Wraps ov_rasterizer_set_fog |
| Rust wrapper | `Rasterizer::clear` | Implemented | `../../rust/src/lib.rs` | Wraps ov_rasterizer_clear |
| Rust wrapper | `Rasterizer::draw_triangles` | Implemented | `../../rust/src/lib.rs` | Asserts 10 floats per vertex then wraps draw call |
| Rust wrapper | `Rasterizer::draw_lines` | Implemented | `../../rust/src/lib.rs` | Asserts 10 floats per vertex then wraps draw call |
| Rust wrapper | `Rasterizer<'a>::drop` | Implemented | `../../rust/src/lib.rs` | Calls ov_rasterizer_destroy |
| Rust wrapper | `Config::load` | Implemented | `../../rust/src/lib.rs` | C-string conversion plus null-check of ov_config_load |
| Rust wrapper | `Config::get_int` | Implemented | `../../rust/src/lib.rs` | Wraps ov_config_get_int |
| Rust wrapper | `Config::get_bool` | Implemented | `../../rust/src/lib.rs` | Wraps ov_config_get_bool and converts to bool |
| Rust wrapper | `Config::get_string` | Implemented | `../../rust/src/lib.rs` | Copies C result immediately; wrapper comment documents thread-local buffer |
| Rust wrapper | `Config::set_int` | Implemented | `../../rust/src/lib.rs` | Wraps ov_config_set_int |
| Rust wrapper | `Config::set_bool` | Implemented | `../../rust/src/lib.rs` | Wraps ov_config_set_bool |
| Rust wrapper | `Config::set_string` | Implemented | `../../rust/src/lib.rs` | Wraps ov_config_set_string |
| Rust wrapper | `Config::save` | Implemented | `../../rust/src/lib.rs` | Wraps ov_config_save and converts result to bool |
| Rust wrapper | `Config::drop` | Implemented | `../../rust/src/lib.rs` | Calls ov_config_free |
## Verification status
Tests present in this tree (15 CMake targets: core, backend, vulkan_runtime, input, opengl_input, d3d12, d3d10, d3d11, d3d7, d3d8, d3d9, ddraw, glide, app_corpus and panel):
- `tests/test_core.cpp`: `testSurface`, `testRasterizer`, `testConfig`, `testDrawAbi`, `testCapi`, `testD3dAbi`, `testD3d7VertexBuffer`, `testD3d7StateBlocks`, `testD3d9StateBlocksAndQueries`, `testD3d8StateBlocks`, `testD3d12Abi`, `testD3d11Abi`, `testD3d7DeviceMethods`, `testDraw2345Abi`, `testD3d10Abi`, `testDrawCaps`, `testDrawOverlay`, `testDrawV1Abi`, `testDrawV1Semantics`, `testGlideAbi`, `testGlideState`, `testAbiLayoutAndVtables`, `testD3dStateBlockNonCapture`, `testDeterministicPixels`.
- `tests/test_backend.cpp`: `testFactory`, `testStateRoundTrip`, `testResources`, `testPrimitives`, `testTexturedDrawAndBuffers`, `testCullStateReachesRasterizer`.
- `tests/test_vulkan_runtime.cpp`: fake-provider tests for deterministic device selection, API/feature/queue rejection, loader and instance failures, empty/error enumeration, partial cleanup, idempotent shutdown, and software fallback. No GPU or Vulkan loader is required.
- `tests/test_d3d11.cpp`: `testAbiAndExports`, `testHardwareResourcesAndState`, `testHardwarePresentPath`, `testSoftwareFallbackPixels`, `testSoftwarePresentPathWithFake`, `testRealBackendFallback`. This file is a CMake target; its hardware paths inject a fake backend and prove routing/state translation only.
- `tests/test_d3d12.cpp`: `testLayoutAndArity`, `testResourceLifecycle`, `testCommandReplay`, `testStateRoundTrip`, `testPresentSelection`, `testUnmangledExports`. `testPresentSelection` checks software rejection and a directly injected Vulkan-kind fake backend, not real hardware.
- `tests/test_glide.cpp`: `testExports`, `testBackendFactoryIntegration`, `testBackendSelection`, `testStateRoundTrip`, `testTextureSampling`, `testVertexArraysAndLayout`, `testDepthBlendAlphaAndFog`, `testLfbAndSwap`, `testDeterministicPixels`, `testUnsupportedEntriesReport`.
- `tests/test_input_backend.cpp`: `testReasonNames`, `testSurfaceConversion`, `testRasterizerMapping`, `testD3DMapping`, `testGlideMapping`, `testVertexMapping`, `testSoftwareFallback`, `testAdapterLifecycleAndPropagation`, `testFallbackReportingAndErrors`.
- `tests/test_d3d7.cpp`, `tests/test_d3d8.cpp`, `tests/test_d3d9.cpp` and `tests/test_ddraw.cpp`: ABI, backend-routing and state/draw tests for the merged shims; they do not exercise every vtable slot.
- `tests/test_app_corpus.cpp`: `testDirectDrawFrame`, `testGlideFrame`, `testD3D12Frame`.
- Rust wrapper tests in `rust/src/lib.rs`: `surface_clear_and_pixel`, `rasterizer_clear_and_pixel_via_surface`, `config_save_and_load`, `version_is_non_empty`.

This documentation refresh did not run a build or ctest; no runtime result from this pass is claimed. The tree now registers 15 CMake test targets, but target presence is not proof that every row is covered. No test executes every vtable slot; `Unsupported` and `Hardware-only` rows have no positive named test by design. Stub presence is checked by source setters and the slot-index sanity check below.

No dgVoodoo2 binaries, runtime traces or equivalence suite were used. This matrix claims source-level coverage only.
## Hardware and backend status
- `include/ov/backend.h` defines the renderer contract; `src/backend_software.cpp` is the only working backend. `createBackend(BackendKind::Vulkan)` returns `nullptr`, and automatic selection remains on Software regardless of whether Vulkan discovery is enabled.
- The optional `ov::VulkanRuntime` loads the process-architecture-matched loader dynamically, creates an instance, enumerates physical devices, queries properties, API versions, queue families, device extensions and core features, and deterministically selects a discovery candidate. Its result and diagnostics are separate from renderer availability; `rendererAvailable` is always false.
- A graphics queue is not proof of presentation support. No window surface, surface capabilities, swapchain, logical device, graphics pipeline, command submission, rendering, or frame presentation is implemented or claimed.
- The discovery tests use an injected fake provider, so they do not require a physical GPU, loader, or Vulkan ICD. Enabled-build compilation is separate evidence from real hardware execution. x86 and x64 loader binaries are architecture-specific; build/runtime evidence must be reported per architecture.
- DXVK is an independent, user-managed Direct3D translation system. OpenVoodoo's native Vulkan runtime neither loads nor stages DXVK DLLs.

## Gaps and risk flags
- DirectDraw `5b76d01`, D3D7 `3ebfc14`/`e6458d5`, D3D8 `c3d09e8`, D3D9 `6266573`, D3D10/11/12, Glide and the app corpus are all merged; their rows were carried forward, and selected placeholder methods were re-scored here. DDraw5 still shares the IDirectDraw4 vtable; DDraw1-4 surface/palette interfaces are not separate from the shared 49-slot surface table.
- D3D10 has no shader/effect execution, input-layout semantics, depth buffer, multisampling, UAVs or queries. Draw/DrawIndexed consume the shim's fixed vertex layout; rendering routes to the selected RTV, and swapchain Present/ResizeBuffers operate on the explicit backbuffer target. Windows Software-backend output is a CPU GDI HWND blit, not GPU or DXGI WSI presentation.
- D3D11 retains shader objects but does not execute shader bytecode; compute/deferred contexts and real depth/stencil remain unsupported. Draw uses fixed vertex decoding and routes to RTV[0] (multiple active RTV outputs are unsupported); CPU-mirror `Map(READ)`, explicit-target Present and the supported ResizeBuffers subset are implemented. Windows Software-backend output uses GDI HWND blits, not GPU or DXGI WSI presentation. The swapchain follows SDK slot order: `SetPrivateData` at slot 3 and `GetDevice` at slot 7.
- D3D12 has no GPU execution or GPU timeline. Fence signal/wait and heaps are CPU-side objects; descriptor handles are CPU address tokens, including in `FLAG_SHADER_VISIBLE` heaps, and increments are shim strides rather than driver values; there is no swapchain/DXGI, shader compilation, real resolve or GPU query result.
- Glide uses redirected but fixed `GrVertex`, one bound TMU, a shared RGB blend mode, a linearized fog table, no real retrace and no WSI buffer swap. `grBufferSwap` submits through `Backend::present` only.
- D3D7 state blocks restore render state, viewport/clip state and the bound texture but keep current transforms and lights; D3D8/9 legacy state blocks capture render states, texture-stage states and FVF only, while `CreateStateBlock` captures the full state. D3D9 queries validate types and flags, and type 8 (EVENT) returns a result derived from the device event serial, not general GPU timing.
- Rust `Rasterizer::set_texture` does not pin texture lifetime; the caller must keep the surface alive.
## Slot-index sanity procedure
`python3 /tmp/opencode/check_matrix.py` parses every `set<N>` assignment and every `fillStubs`/`fillSlots` count from `src/*.cpp`, groups matrix rows by concrete vtable section, and asserts that each section's slots are a unique contiguous `0..N-1` range, that every source fill count has a section of that size, and that every explicit source `set<N>` index appears in the matrix. Status totals are counted separately; see the report for this change. Results and commands are reported with this change; no dgVoodoo2 equivalence is claimed.
