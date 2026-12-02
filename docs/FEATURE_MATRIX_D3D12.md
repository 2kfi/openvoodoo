# D3D12 shim feature matrix

Scope: `src/d3d12.cpp`. ABI source of truth: `include/ov/compat/d3d12_abi.h`
plus Microsoft's `d3d12.h`/`d3d12.idl`, cross-checked with the installed MinGW
`d3d12.h`, for slot order, arity and GUIDs. The shim is a compatibility layer
over `ov::Backend`, not a D3D12 driver.

## ABI audit

Slot counts and arities were checked against Microsoft's `d3d12.h` vtable
declarations and `/usr/x86_64-w64-mingw32/include/d3d12.h`:

| Interface | Slots | Arity source | Result |
| --- | ---: | --- | --- |
| `ID3D12Device` | 44 | `ID3D12DeviceVtbl` | exact match |
| `ID3D12Resource` | 15 | `ID3D12ResourceVtbl` | exact match |
| `ID3D12DescriptorHeap` | 11 | `ID3D12DescriptorHeapVtbl` | exact match |
| `ID3D12CommandAllocator` | 9 | `ID3D12CommandAllocatorVtbl` | exact match |
| `ID3D12CommandList` / `ID3D12GraphicsCommandList` | 60 | `ID3D12GraphicsCommandListVtbl` | exact match |
| `ID3D12CommandQueue` | 19 | `ID3D12CommandQueueVtbl` | exact match |
| `ID3D12Debug` | 4 | `ID3D12DebugVtbl` | exact match |

Struct-returning methods (`GetDesc`, `GetResourceAllocationInfo`,
`GetCustomHeapProperties`) count the hidden result pointer, so device slots 25
and 26 have 4 and 3 total parameters. Enum-returning methods (`GetType`,
`GetCompletedValue`) do not. Command-list slots 29-33 are
`SetComputeRootSignature` (1), `SetGraphicsRootSignature` (1),
`SetComputeRootDescriptorTable` (2), `SetGraphicsRootDescriptorTable` (2) and
`SetComputeRoot32BitConstant` (3 explicit parameters); the compat header pins
`D3D12_SDK_VERSION = 617`. Every unimplemented slot is a non-null arity-correct
stub returning `E_NOTIMPL`. GUIDs and the published struct layouts are asserted
in `tests/test_d3d12.cpp`.

Additional interfaces created by this shim follow the same rule:
`ID3D12PipelineState` (9), `ID3D12RootSignature` (8), `ID3D12Fence` (11),
`ID3D12QueryHeap` (8) and `ID3D12Heap` (9).

## Implemented

- Device: queue, allocator, graphics/bundle command list, descriptor heap,
  committed resource, RTV/SRV/UAV/CBV/DSV/sampler descriptor writes, descriptor
  copies, pipeline state, root signature, heap, fence and query heap creation;
  node count. Descriptor heaps accept CBV_SRV_UAV, SAMPLER, RTV and DSV with
  `FLAG_NONE` or `FLAG_SHADER_VISIBLE`; both flags are CPU-token heaps, not GPU
  descriptors. All four valid types report the same nonzero shim increment
  (Approximated in the matrix, not a driver increment); `NUM_TYPES` and other
  invalid types or flags return `E_INVALIDARG`.
- Resource lifecycle: `Map`, `Unmap`, `GetDesc`, `GetGPUVirtualAddress`.
  Committed resources own both a CPU mirror surface and, when a hardware backend
  is available, an `ov::Backend` buffer or texture handle. Handles are destroyed
  on final release. Tests verify the backend texture/buffer upload and destroy
  contract with a directly constructed backend.
- Command recording: topology (point/line/triangle list and strip/fan), viewport,
  scissor, vertex/index buffers, render targets, blend/depth/cull state from
  pipeline state, blend factor, stencil reference, graphics/compute root
  signature binding, graphics/compute root tables through CPU descriptor tokens,
  descriptor heaps, resource barriers (no-op), bundles, clear RTV,
  draw/draw-indexed, buffer/texture copies, resource copy and resolve.
- Command replay: `ExecuteCommandLists` runs recorded commands synchronously.
  The CPU mirror is authoritative for `Map` reads. With a hardware backend,
  state is restored with `Backend::restoreState`, resource mirrors are uploaded
  and `Backend::draw` is issued using an uploaded `BackendVertex` buffer.
  After execution the backend state is captured with `Backend::saveState`.
  Tests verify CPU-mirror output for clears, draws, indexed draws, whole-resource
  copies and byte-range copies.
- Synchronization: fence value get/signal and queue signal/wait use a mutex and
  condition variable. This is CPU-side synchronization only; it does not model a
  GPU timeline.
- Device private data: `ID3D12Device` slots 3-5 are a CPU-side GUID-keyed shim
  store on the device object. Slot 3 `GetPrivateData` reads copied bytes, queries
  the required size with null data, and reports absent tags and interface-as-bytes
  reads as `E_FAIL`; slot 4 `SetPrivateData` copies bytes or clears the tag for
  null data with size 0; slot 5 `SetPrivateDataInterface` stores an AddRef'd
  `IUnknown`-shaped interface, released on replacement, clear or device
  destruction. This is shim storage only: no backend, driver, debug-layer or WSI
  private data is claimed. Slot 6 `SetName` is not implemented here.
- Debug: `ID3D12Debug::EnableDebugLayer` is accepted (no layer is loaded).
- Present: the internal `ov::d3d12::presentSurface` helper takes an injected
  `ov::Backend *` and reports that object's actual `kind()` through `selected`.
  It rejects software, unavailable and absent backends with `E_FAIL`, and an
  invalid surface with `E_INVALIDARG`. `Backend::present` is called only after
  initializing and uploading a texture to that backend. No swapchain, DXGI
  surface or WSI target is created, and no GPU-timeline result is claimed. The
  production factory cannot supply a Vulkan backend; tests that exercise this
  helper's Vulkan-kind routing inject a fake backend and do not render or present
  through Vulkan.

## Explicitly unsupported

Slots are zero-based. All of these keep their exact vtable arity and return
`E_NOTIMPL`. Nothing returns fabricated GPU results.

| Interface | Slots | Notes |
| --- | --- | --- |
| `ID3D12Device` | 6, 11, 13, 25-26, 29-35, 37-38, 40-43 | `SetName` only (slots 3-5 private data are implemented), compute PSO, feature support, custom heaps, placed/reserved/shared resources, residency, event markers, tiling, adapter LUID, stable power, command signatures. |
| `ID3D12Resource` | 3-6, 12-14 | Private data/name, subresource read/write, heap properties. |
| `ID3D12DescriptorHeap` | 3-6 | Private data/name. |
| `ID3D12CommandAllocator` | 3-7 | Private data/name, `GetDevice`. |
| `ID3D12CommandList` | 3-6, 14, 18, 33-42, 45, 47, 49-50, 52-59 | Private data/name, dispatch, compute root constants, other root constants/views, stream output, depth-stencil clear, UAV clears, queries, predication, markers, indirect execution. |
| `ID3D12CommandQueue` | 3-7, 8-9, 11-13, 16-17 | Private data/name, tile mappings, markers, timestamp/clock queries. |
| `ID3D12PipelineState` | 3-8 | Private data/name, cached blob. |
| `ID3D12RootSignature` | 3-7 | Private data/name. |
| `ID3D12Fence` | 3-7, 9 | Private data/name, event signaling (`SetEventOnCompletion`). |
| `ID3D12QueryHeap` | 3-7 | Private data/name. |
| `ID3D12Heap` | 3-8 | Private data/name, `GetDesc`. |

Slot 6 (`SetName`) stays an arity-correct stub returning `E_NOTIMPL`; no name
string is stored or forwarded.

Explicit no-ops (documented, not silent): resource barriers and discard; debug
layer enable; blend factor and stencil reference are recorded but the backend
blend/stencil equation is fixed. Wireframe pipeline state is rendered as lines
on the CPU mirror and mapped to line-list drawing on the backend.
`ID3D12CommandAllocator::Reset` only validates the allocator face and returns
`S_OK`/`E_INVALIDARG`; no recorded command state is reset (Approximated in the
matrix).

## Remaining limitations

- No swap-chain, DXGI or window-system integration exists in this repository;
  the present helper is the only output entry point this shim owns.
- GPU descriptor handles are CPU-address tokens used to route root tables; real
  GPU-visible descriptors are not produced. `FLAG_SHADER_VISIBLE` heaps are
  still CPU-token heaps, and shim increment values are not driver increments.
- Root signature blobs and shader bytecode are stored but not compiled; shaders,
  UAV/SRV sampling and compute dispatch have no backend equivalent yet.
- MSAA resolve is a whole-resource copy; sampled resources and depth buffers are
  not represented in `ov::Backend`.
- `ov::createBestBackend` is linked from `src/backend.cpp`. In headless builds
  it reports that Vulkan is unavailable and falls back to Software.
  `selectBackend` reads the backend object's actual kind, rejects software or
  unavailable backends with a reason, leaves `selected` at Software and returns
  no backend, so no hardware is fabricated.
- Tests exercise the real factory directly. Backend state round-trip, resource
  upload/destroy and present routing use a `FakeBackend` constructed by the
  test: `presentSurface` accepts `Backend *`, so no factory override or source
  injection hook is needed. The optional Vulkan runtime performs device
  discovery only; even when a Vulkan ICD is installed, it does not create the
  logical device or rendering backend required for a real Vulkan present. The
  Vulkan-kind present test is fake-backend routing coverage, not GPU execution.

## Tests

`tests/test_d3d12.cpp` checks vtable slot presence/arity, GUIDs, struct sizes and
field offsets, resource lifecycle, command replay pixels (clear, draw, indexed
draw, whole-resource copy and byte-range copy), backend state round-trip and
texture/buffer upload/destroy through a directly constructed `FakeBackend`, real
factory fallback, present path selection (software, unavailable and absent
backends rejected with the reported kind corrected, invalid surface rejected,
Vulkan-kind routing accepted only through direct fake-backend injection; the
production factory returns no Vulkan backend), device private-data slots 3-5 (byte copy, size query, short buffer,
clear, absent tag, invalid combinations, interface refcounts and release on
device destruction) with slot 6 asserted to remain a stub, unmangled export
lookup, SDK-derived root/wiring checks for
device slots 25/26 and command-list slots 29-33 (including live calls to slots
31 and 33), and descriptor heap type coverage (all four types, uniform nonzero
increments, shader-visible acceptance, invalid type/flag rejection, incremented
handle writes verified by CPU-mirror `Map` readback, and slot-24 copies with
`CBV_SRV_UAV`).
