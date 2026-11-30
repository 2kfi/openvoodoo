# Synthetic legacy-app corpus

`tests/test_app_corpus.cpp` is a small, dependency-free corpus of synthetic
call sequences against the shims in this repository. It is written with
standard `assert` checks and is linked against **all** `src/*.cpp` translation
units, so the real backend factory from `src/backend.cpp` and the real shim
implementations are used. The test does not define `ov::createBackend` or
`ov::createBestBackend`.

This is **not** a dgVoodoo2 equivalence suite. No dgVoodoo2 binary, game
executable, recorded API trace, licensed asset, or reference renderer output is
involved. The expected pixels below are specific to the deterministic software
behavior of these shims.

## Patterns represented

- **DirectDraw 7-style 2D frame**: object creation and teardown, cooperative
  level and display mode setup, a primary surface with an attached back
  buffer, an offscreen sprite surface, color-fill clear, locked pixel writes,
  `Blt`, `Flip`, locked readback, clipped-lock behavior, and surface
  descriptors. The corpus checks pitch, surface dimensions, a sprite pixel, a
  background pixel, and a null pointer for a fully clipped lock.
- **Glide 2.x/3.x-style frame**: `grGlideInit`/window open, viewport and clip
  setup, buffer clear, point-sampled TMU0 texture download and binding, a
  textured triangle, LFB readback, double-buffer swap, `grGet` state queries,
  renderer/vendor strings, driver diagnostics, and an unsupported-call error.
  The corpus checks exact texture-sample pixels, pending swap count, swap
  diagnostics, and the diagnostic reported for `grTexMultibase`.
- **D3D12-style frame**: device creation, command queue, allocator, command
  list, render-target and vertex-buffer resources, `Map`/`Unmap`, RTV heap and
  render-target view, topology/viewport/scissor/vertex-buffer/render-target/
  clear/draw commands, close, `ExecuteCommandLists`, map-based pixel checks, a
  `CopyResource` replay, `listState`, backend selection, and the present
  helper. A local present sink using the legacy Vulkan enum value verifies
  the successful present path without a real Vulkan device.

## Patterns not represented

- No real game, engine, loader, timing, input, audio, window message loop, or
  multithreaded application behavior.
- No dgVoodoo2 comparison, captured trace, binary compatibility test, or
  equivalence claim against any external wrapper.
- No real GPU or Vulkan device. Backend selection is always Software; the
  object used by the present test is a local recording sink carrying the
  legacy Vulkan enum value.
- No full DirectDraw coverage: earlier interface vtables, palettes, overlays,
  color-key/alpha blit variants, complex surface loss/restore flows, and
  hardware capability differences are outside this corpus.
- No full Glide coverage: multitexture combinations, bilinear filtering, fog
  variants, vertex layouts, and hardware-specific Glide extensions are not
  exercised.
- No full D3D12 coverage: shaders, root signatures, pipeline states, fences,
  synchronization, multiple queues, descriptor tables, real command recording
  validation, and swap chains are not exercised.
- No D3D7/D3D10/D3D11 application frames, config-file discovery, or runtime
  backend loading.

## Verification

The corpus is intended to be compiled with every source file present in
`src/`, for example:

```sh
g++ -std=c++17 -Wall -Wextra -Wpedantic -rdynamic -Iinclude src/*.cpp tests/test_app_corpus.cpp -o /tmp/opencode/app_corpus_gcc
clang++ -std=c++17 -Wall -Wextra -Wpedantic -rdynamic -Iinclude src/*.cpp tests/test_app_corpus.cpp -o /tmp/opencode/app_corpus_clang
```

Both binaries should print `app corpus passed` and exit successfully.
