# Glide 2.x-compatible ABI matrix

Scope: `src/glide.cpp`, the exported surface in `include/ov/compat/glide_abi.h`, and the additional
Glide entry points exported from the same object. Public signatures and shared structs follow the
Glide 2.x SDK; where 2.x and 3.x conflict, this tree deliberately resolves to 2.x. Every function is
exported unmangled from `libopenvoodoo.so`. This is not an exact Glide 3.x ABI and no dgVoodoo2
equivalence is claimed. The software path is a CPU fallback, not a hardware Glide driver.

## ABI scope and residual gaps

| Gap | Current behavior | App impact |
| --- | --- | --- |
| 3.x contiguous draw name | Only the 2.x `grDrawVertexArrayLinear` is exported. | 3.x callers of `grDrawVertexArrayContiguous` fail at load/link with an unresolved symbol. |
| 3.x context calls | `grSstWinOpen` is `FxBool` with seven arguments and `grSstWinClose` is zero-argument `void`; no `GrContext_t` or `grSelectContext` support. | 3.x code cannot pass a context to close/select or use the returned handle; window setup is 2.x-only. |
| `grGet` selectors | `FxBool` with the 2.x values only: viewport, busy, pending swaps, depth/RGBA bits, fog entries, max texture size and TMU count. | Other 2.x selectors return `FXFALSE`; 3.x selector values are not served. |
| Texture-format constants | The header does not declare `GR_TEXFMT_*`; the implementation accepts private numeric tokens 0..6, and `grTexDownloadTable` accepts only `type == 0`. | SDK format tokens such as `RGB_565` (0xa) are unknown and decode as magenta; SDK palette-table token 2 is rejected; apps using SDK constants cannot compile against this header. |
| `GR_PARAM_*` semantics | Constants exist, but `grVertexLayout` still treats the first argument as a classic `GrVertex` word index and the third as enable/disable (0 or 1). | 3.x attribute-bitmask layouts (e.g. `GR_PARAM_ST0` 0x40) are rejected; callers get the fixed word-offset layout, not 3.x vertex parameters. |
| Software LFB behavior | LFB is a CPU mirror with `grLfbReadRegion` ARGB8888 rows only; front/back reads alias the current target; lock type and pixel pipeline are ignored; unlock writes the CPU copy back. | No hardware-visible LFB, real readback formats, per-lock metadata or hardware back-buffer reads; writes stay in the CPU mirror. |
| Hardware / WSI validation | No hardware GPU ICD; `present()` is offscreen and SwiftShader is software-only. | No window-system swap, hardware LFB readback or GPU/driver behavior was validated; software output is reported as software. |

## Backend policy

All vertex data, textures and render state go through `ov::Backend` (`include/ov/backend.h`).

- `grGlideInit` probes `ov::createBestBackend` through a weak reference. If a hardware backend is
  linked, available and initialises successfully, its kind is used and `grGetString(GR_RENDERER)`
  reports `OpenVoodoo Vulkan backend`.
- If no hardware backend is linked, if the candidate reports unavailable, or if `initialize` fails,
  the shim falls back to an internal `ov::Backend` implementation backed by `ov::Rasterizer` +
  `ov::Surface`. A factory-provided software backend is not used because Glide needs its
  CPU-visible LFB mirror. `ov_glideDiagnostics()` reports `backend=software` and the factory's
  rejection reason. Software output is never reported as hardware output.
- Resources are created with `createTexture` / `createBuffer`; state is read with `saveState` and
  applied with `restoreState`; draws and swaps go through `draw` / `present`. A backend failure is
  reported through `ov_glideLastError()` rather than silently ignored.
- CPU-visible LFB reads use `frontSurface()` on hardware backends. Hardware back buffers are not
  CPU readable; `grLfbReadRegion(GR_BUFFER_BACKBUFFER, ...)` returns `FXFALSE` with a clear error.

## Conventions and limitations that affect semantics

- Vertex positions are screen-space pixels in Glide coordinates. `x`, `y` are converted to NDC;
  `z` in `[0,1]` is mapped to the rasteriser depth range. Vertex colour components are floats in
  `[0,255]` to match the Glide vertex-colour convention (not the normalized `[0,1]` convention).
- `grVertexLayout` takes `void(FxU32 param, FxI32 offset, FxU32 mode)` and treats `param` as a
  classic `GrVertex` word offset, not a 3.x `GR_PARAM_*` bitmask. An enabled parameter redirects
  that field to a different 32-bit word; disabled falls back to the classic word. Offsets are
  limited to 0..255 words. The declared `GR_PARAM_*` constants are not full bitmask semantics.
- Only the most recently bound TMU (`grTexSource`) supplies texture coordinates and filtering.
  Each TMU keeps its own filter, clamp, bound address and texture handle; simultaneous
  multitexturing is not available in `ov::Backend`.
- Texture upload uses the base level only. `largeLod` selects the base size (`1 << largeLod`, up to
  8192), `aspectRatio` reduces the height (1:1, 2:1, 4:1, 8:1, 16:1 for 0..4, higher values
  clamped). Mip levels below the base, `evenOdd` interleaving and `info` in `grTexSource` are
  ignored.
- Supported texture tokens (private numeric values, not SDK `GR_TEXFMT_*`): `ARGB8888` (5),
  `RGB565` (4), `ARGB1555` (0), `ARGB4444` (1), index-8 with a palette from `grTexDownloadTable`
  (3), and alpha-intensity 88 (6). Unknown formats decode as magenta.
- W-buffer converts `oow` to `1 - clamp(oow,0,1)` so the existing LESS comparison still means
  "nearer wins". When `GR_VERTEX_OOW_OFFSET` is not enabled, Z is used instead.
- Depth comparisons: LESS and ALWAYS are exact. GREATER, GEQUAL and LEQUAL invert the depth value
  (and the clear depth) so the rasteriser's LESS path gives the right ordering; NEVER rejects draws.
  EQUAL and NOTEQUAL are approximated by GEQUAL because `ov::Rasterizer` has a single comparison.
- Alpha comparisons: GEQUAL and GREATER are exact (a reference of 255 for GREATER rejects all).
  LESS and LEQUAL invert the operand, which also inverts the alpha written to the framebuffer;
  NEVER rejects draws. EQUAL and NOTEQUAL are approximated by GEQUAL.
- RGB blend pairs `ZERO/ZERO`, `ZERO/ONE`, `ONE/ZERO`, `SRC_ALPHA/ONE_MINUS_SRC_ALPHA`, `ONE/ONE`
  and `DST_COLOR/ZERO` are honoured. Other pairs fall back to no blending and record an error.
  Separate alpha blend factors are stored and reported but cannot be applied independently.
- Fog table values are approximated by a linear start/end range derived from the first non-zero
  and last non-fully-fogged entries. `GR_FOG_WITH_ITERATED_ALPHA`, `GR_FOG_WITH_ITERATED_Z` and
  `GR_FOG_WITH_TABLE` use the same path. Points and lines do not receive fog (rasteriser limit);
  triangles do.
- The CPU mirror is single-buffered: both `GR_BUFFER_FRONTBUFFER` and `GR_BUFFER_BACKBUFFER`
  reads see the current render target. `grBufferSwap` calls `backend->present()` and counts the
  swap; `grBufferNumPending` remains 0 because submission is synchronous.
- `grFinish`, `grSstIdle`, `grSstIsBusy`, `grSstVideoLine`, `grSstVRetraceOn` and `grSstStatus`
  reflect a synchronous backend (no pending work, scanline 0, no retrace, status 0).

## Published ABI (`glide_abi.h`)

| Entry point | Status | Notes |
| --- | --- | --- |
| `grGlideInit` | Implemented | `void` return; selects hardware or software backend; resets effects. |
| `grGlideShutdown` | Implemented | Releases backend resources. |
| `grSstWinOpen` | Partial | 2.x `FxBool` with seven arguments, no context handle; known enums 0x0..0xF and packed `width<<16\|height`; ignores `hWnd`, refresh, colour format, origin and buffer counts. |
| `grSstWinClose` | No-op | 2.x zero-argument `void`; no 3.x context argument; rendering state survives. |
| `grColorPackRGBA` | Implemented | Packs low 8 bits of each argument. |
| `grVertexLayout` | Implemented | `void(FxU32,FxI32,FxU32)`; word-offset redirection, offsets 0..255; classic layout is the fallback; see `GR_PARAM_*` gap. |
| `grDrawPoint` | Implemented | No texture/fog sampling for points. |
| `grDrawLine` | Implemented | No texture/fog sampling for lines. |
| `grDrawTriangle` | Implemented | Textured, fogged, clipped via backend. |
| `grDrawVertexArray` | Implemented | Array of vertex pointers. |
| `grDrawVertexArrayLinear` | Implemented | 2.x name; `stride` is bytes between vertices; 3.x `grDrawVertexArrayContiguous` is not exported. |
| `guDrawTriangleWithClip` | Implemented | `void` return; same path as `grDrawTriangle`. |
| `grBufferClear` | Implemented | FARTHEST=0 => depth 1, NEAREST=0xffff => depth 0. |
| `grBufferNumPending` | Implemented | Always 0 (synchronous). |
| `grBufferSwap` | Implemented | Calls `present()`, records interval and swap count. |
| `grFinish` | Synchronous no-op | No queued work. |
| `grSstIdle` | Synchronous no-op | No queued work. |
| `grSstIsBusy` | Implemented | Always `FXFALSE`. |
| `grSstVideoLine` | Unsupported value | Always 0; no scanline source in this environment. |
| `grSstVRetraceOn` | Unsupported value | Always `FXFALSE`; no retrace source. |
| `grSstScreenHeight` | Implemented | 0 before window open. |
| `grSstScreenWidth` | Implemented | 0 before window open. |
| `grSstStatus` | Unsupported value | Always 0; no hardware status register. |
| `grAlphaBlendFunction` | Partial | RGB factor pairs listed above; alpha factors tracked only. |
| `grAlphaTestFunction` | Partial | LESS/LEQUAL invert alpha; EQUAL/NOTEQUAL approximated; NEVER skips draws. |
| `grAlphaTestReferenceValue` | Implemented | Applies on next state sync. |
| `grClipWindow` | Implemented | Clamps to surface; scissor state. |
| `grColorMask` | Partial | RGB mask suppresses draws; alpha mask is tracked only. |
| `grCullMode` | Implemented | DISABLE / NEGATIVE / POSITIVE. |
| `grDepthBufferFunction` | Partial | Inversion/approximation as described above. |
| `grDepthBufferMode` | Partial | DISABLE/ZBUFFER/WBUFFER; no separate w-buffer storage. |
| `grDepthMask` | Implemented | Depth writes through backend state. |
| `grDisableAllEffects` | Implemented | Resets blend, cull, depth, alpha, fog, filters and bindings. |
| `grFogColorValue` | Implemented | Packed 0x00RRGGBB. |
| `grFogMode` | Partial | All modes share one fog path; no iterated-alpha/z variant. |
| `grTexClampMode` | Partial | Per-TMU WRAP/CLAMP; one axis is enough to select CLAMP. |
| `grTexFilterMode` | Partial | Per-TMU POINT/BILINEAR; min and mag collapse to one mode. |
| `grGet` | Partial | 2.x selector values only; viewport, busy, pending swaps, depth/RGBA bits, fog entries, max texture size and TMU count. Other selectors return `FXFALSE`. |
| `grGetString` | Implemented | Vendor/renderer/version; renderer identifies software vs hardware. |
| `grViewport` | Implemented | Bounds-checked against the surface. |
| `grLfbReadRegion` | Partial | ARGB8888 rows only; both buffers alias the CPU mirror. |
| `guEndianSwapBytes` | Implemented | 16-bit byte swap. |
| `guEndianSwapWords` | Implemented | 32-bit word swap. |

## Additional exports (not declared in the minimal header)

| Entry point | Status | Notes |
| --- | --- | --- |
| `grTexDownloadMipMap(tmu,startAddress,evenOdd,info)` | Implemented | Base level only; `info` is the SDK 2.x `GrTexInfo` layout below (24 bytes, `data` at offset 16 on 64-bit). |
| `grTexSource(tmu,startAddress,evenOdd,info)` | Implemented | SDK 2.x `GrTexInfo`; binds a previously downloaded address; `evenOdd`/`info` ignored. |
| `grTexDownloadTable(tmu,type,data)` | Partial | 2.x signature; only `type == 0` accepted, 256 packed ARGB8888 palette entries; SDK palette token 2 is rejected. |
| `grTexCalcMemRequired(smallLod,largeLod,aspect,format)` | Implemented | Bytes for the base level; 0 for invalid inputs. |
| `grTexMinAddress(tmu)` / `grTexMaxAddress(tmu)` | Approximated | Fixed flat address range 0..0x100000; no bound-texture address mapping. |
| `grTexMultibase(tmu,enable)` | Tracked only | Records the flag and sets an error; no multibase addressing. |
| `grTexLodBiasValue(tmu,bias)` | Tracked only | Records the bias and sets an error; no LOD selection. |
| `grFogTable(table)` | Partial | 64 entries; converted to linear fog range. |
| `grLfbLock(type,buffer,writeMode,origin,pipeline,info)` | Partial | 2.x argument order and SDK LFB format values; locks a CPU copy; `type` and pixel pipeline ignored; `info` fields are filled by the shim. |
| `grLfbUnlock(type,buffer)` | Implemented | 2.x signature; writes the CPU copy back when `lfbPtr` still matches the internal mirror. |
| `grLfbWriteRegion(dst_buffer,dst_x,dst_y,src_format,src_width,src_height,src_stride,src_data)` | Implemented | 2.x signature with `FxI32 src_stride`; SDK `GR_LFB_SRC_FMT_*` values 0/1/2/4/5 for 565/555/1555/888/8888. |
| `grLfbConstantAlpha(alpha)` / `grLfbConstantDepth(depth)` | Tracked only | Stored for LFB writes; no constant-fill path is exported. |
| `grLoadGammaTable(...)` | Unsupported | Sets `grLoadGammaTable is unsupported by the backend`. |
| `grChromakeyMode(mode)` / `grChromakeyValue(value)` | Unsupported | Set an explicit error; no colour-key path. |
| `ov_glideLastError()` | Diagnostic | Returns the last error string or `NULL`; valid until the next Glide call. |
| `ov_glideDiagnostics()` | Diagnostic | Returns a thread-local snapshot (backend, state, bindings, swaps, lock state). |

### `GrTexInfo` layout used by `grTexDownloadMipMap`

SDK Glide 2.x layout: four `FxI32` fields then a pointer, 24 bytes with `data` at offset 16 on 64-bit
(20 bytes on 32-bit).

| Offset (bytes) | Type | Field |
| --- | --- | --- |
| 0 | `GrLOD_t` (`FxI32`) | `smallLod` |
| 4 | `GrLOD_t` (`FxI32`) | `largeLod` |
| 8 | `GrAspectRatio_t` (`FxI32`) | `aspectRatio` |
| 12 | `GrTextureFormat_t` (`FxI32`) | `format` |
| 16 | `void *` | `data` |

### `GrLfbInfo_t` layout used by `grLfbLock` / `grLfbUnlock`

`int size; void *lfbPtr; FxU32 strideInBytes; GrLfbWriteMode_t writeMode; GrOriginLocation_t origin;`

SDK Glide 2.x layout on 64-bit: `size` at 0, `lfbPtr` at 8, `strideInBytes` at 16, `writeMode` at 20,
`origin` at 24, `sizeof(GrLfbInfo_t) == 32`. `grLfbLock` fills these fields; `lfbPtr` points to a CPU
copy of the surface in the requested write format and `grLfbUnlock` copies it back. This is a CPU
mirror, not a hardware-visible LFB.

## Unsupported entry points (not exported, no stub)

These additional Glide 2.x/3.x entry points are deliberately absent from this 2.x-shaped ABI.
Calling them by name fails at load/link time with an unresolved symbol instead of silently doing
nothing.

| Family | Entry points | Reason |
| --- | --- | --- |
| Glide 3 draws / context | `grDrawVertexArrayContiguous`, `grSelectContext` | Only 2.x `grDrawVertexArrayLinear` is exported; no 3.x context management. |
| Texture download | `grTexDownloadMipMapLevel`, `grTexDownloadTablePartial`, `grTexTextureMemRequired`, `grTexTableAddress`, `grTexConfigInit`, `grTexConfigDiscontinuity` | No per-level or table-range upload in `ov::Backend`. |
| Multibase / LOD | `grTexMultibaseAddress`, `grTexDetailControl`, `grTexCombine` | Not representable by the single-texture backend state. |
| Combiners | `grAlphaCombine`, `grColorCombine`, `guColorCombineFunction` | Rasteriser has fixed modulate/combine behaviour. |
| LFB extras | `grLfbWriteColorFormat`, `grLfbWriteColorSwizzle`, `grLfbGetReadPtr` | No hardware pixel-format or swizzle control. |
| Gamma / keys | `grGammaCorrectionRGB`, `grChromakeyValueRange` | No gamma or colour-key stage in the backend. |
| Resolution | `grQueryResolutions`, `grResolution`, `grSetRes`, `grSstSelect`, `grSstDetectResources`, `grSstReset`, `grSstControl`, `grSstOrigin` | Window/system integration is outside this compatibility layer. |
| Utility generators | `guFogGenerateExp`, `guFogGenerateExp2`, `guFogGenerateLinear`, `guGammaCorrectionRGB` | Callers can build the 64-entry fog table directly with `grFogTable`. |
| Misc | `grSplash`, `grColorUnpackRGBA`, `grGetGammaTable` | No splash/framebuffer or gamma-readback surface. |

## Verification

This docs-only re-scope ran `git diff --check` and overclaim/stale-claim greps; no build was run.
Statuses above describe the local software/hardware-routing implementation, not SDK or hardware
validation.
