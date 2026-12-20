# OpenVoodoo Control Panel

A compact Windows-first profile editor for this clean-room compatibility wrapper. It is a front end only: it writes an INI profile and shows source/ABI status. It does not load a DLL, start a backend, touch a GPU, or claim dgVoodoo2 parity.

## Build

From the repository root:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

The core and CTest logic build anywhere C++17 does. The GUI target `ov_control_panel` is guarded by `if(WIN32)`, so Linux and the Rust crate are unaffected. No Qt and no third-party libraries are used: the GUI links only Win32, comctl32, and this repository's `ov_core`.

MSVC builds x64 and Win32: configure with a Visual Studio generator and `-A x64` or `-A Win32` (for example `-G "Visual Studio 17 2022" -A x64`) and build with `--config Release`. Both architectures include D3D12, and the Win32 build maps `__stdcall` exports to undecorated names through `cmake/openvoodoo-x86.def`. MinGW-w64 cross builds use `cmake/mingw-w64-x86_64.cmake` and `cmake/mingw-w64-i686.cmake`; MSVC produces `openvoodoo.dll` while those cross builds produce `libopenvoodoo.dll`. Native Windows/MSVC compilation and execution were not performed in this Linux environment; the local Windows gate is MinGW x64/x86 PE export inspection only, and no runtime or GPU validation is claimed.

## Panel layout

The native Control Panel follows the supplied reference's classic Windows dialog composition: a warm, original **OpenVoodoo** banner, a shared **Config folder / Running instance** selector with compact path actions, a native three-tab strip (**General**, **Glide**, and **DirectX**), thin etched group frames, standard light Win32 controls, and an **OK / Cancel / Apply / About** footer.

The page structure follows the reference tab by tab. **General** uses full-width Rendering and Appearance groups above paired Color adjustments and Miscellaneous groups. **Glide** uses a full-width 3Dfx card row, paired Texturing / Resolution / Antialiasing groups, and a two-column Miscellaneous group. **DirectX** uses Videocard, paired Texturing / Resolution, paired Behavior / Antialiasing, and full-width Miscellaneous groups. Unsupported hardware controls are shown as status text rather than simulated settings. The banner uses original OpenVoodoo artwork and lettering; no dgVoodoo2 logo or artwork is copied. Profile actions use named buttons, the status line reports save/load/validation results, and Cancel asks before discarding unsaved changes.

## Config format

Save and Load use the existing public `ov_config_*` C ABI, so the file is the same INI format used by the wrapper and its Rust wrapper. Keys are grouped by section; integers are decimal, booleans are `true`/`false` (the C ABI also accepts `1`/`0`, `on`/`off`, `yes`/`no`).

```ini
[general]
targetexecutable=C:\Games\legacy.exe
dllpath=C:\Wrapper\bin
profilepath=C:\Wrapper\profiles\legacy.ini
configpath=C:\Wrapper\openvoodoo.ini
theme=0
loglevel=1
renderer=0
scaling=100
fullscreen=false
vsync=0

[d3d]
texturefilter=0
anisotropy=1
msaa=0

[d3d9]
backbuffermirror=1

[d3d11]
exceptionmode=0

[d3d12]
descriptorincrement=1
cpudescriptorheaps=true

[glide]
lfbmirror=true
abishape=2
```

`renderer=0` selects Software; `renderer=1` is a legacy recorded value with no runtime effect. `dxvk.directory` (or `OV_DXVK_DIR`) points to user-supplied prebuilt DXVK DLLs that are never loaded or launched by this tree; see `docs/DXVK.md`. `msaa`, `anisotropy`, and `vsync` are recorded preferences, not verified hardware features. `general.theme` is no longer a user setting. Older values (including `1` and `2`) are ignored when loading; saving normalizes the key to `0` as a compatibility marker for older builds. Windows high-contrast accessibility colors remain system-controlled. `d3d11.exceptionmode` must be `0`; `d3d12.descriptorincrement` is a shim stride; `glide.abishape` must be `2`. Invalid or out-of-range values fall back to defaults with a warning.

Save writes a sibling `.tmp` file through the public `ov_config_*` C ABI and then atomically replaces the target with `ReplaceFileW`/`MoveFileExW` on Windows or `rename` elsewhere. The original is preserved and the temp is removed if any step fails; the detailed `Save failed:` message is shown in the status area. Load never truncates the file.

## Status and limitations

Status text is a snapshot of the `Counts` table in `docs/FEATURE_MATRIX.md` and uses exactly four labels: Implemented, Approximated, Unsupported, Hardware-only. It is a source/ABI inventory, not a runtime test or a parity score.

The About dialog and contextual tooltips expose these limits; save, load, and validation feedback appears in the status line. The same canonical limitation copy is exposed as `ov::panel::limitationText()` and asserted by the panel test:

- This panel is not dgVoodoo2 and makes no equivalence claim.
- Software rasterizer is the fallback, not hardware acceleration.
- No native Windows runtime validation in this tree; this UI has not been run on Windows here.
- No GPU or WSI rendering validation; the optional Vulkan runtime provides device discovery only and does not create a renderer.
- The Control Panel and its core validator do not download, stage, load, or execute DXVK DLLs. The separate PowerShell installer downloads upstream DXVK releases and stages selected files beside the game executable; DXVK remains a user-managed, separate project and is never an OpenVoodoo renderer.
- DXVK configuration (OV_DXVK_DIR or [dxvk] directory) checks file presence and PE headers only, not real DXVK behavior.
- Backend selection stays Software; DXVK settings do not change it and imply no equivalence.
- Hardware-only rows are gaps, not implementations; unsupported/missing slots return E_NOTIMPL.
- D3D8 is UNVERIFIED: exact ABI parity is not claimed; method names and slots are MinGW-w64-derived.
- Glide 2.x-shaped ABI is not an exact Glide 3.x ABI: no grDrawVertexArrayContiguous export, partial grGet, simplified software LFB, no WSI/retrace/GPU-visible LFB.
- D3D7 state blocks do not restore transforms or lights; D3D8/9 legacy blocks record render/stage/FVF state only.
- D3D9 type 8 (EVENT) is serial-derived, not GPU timing.
- D3D11 shaders are opaque and Map(READ) returns a CPU mirror, not GPU readback.
- D3D12 has no GPU execution or timeline; fences, heaps and queries are CPU-side objects.
- D3D12 SetName is a stub; descriptor handles/increments are shim values.
- D3D11 exception mode is zero-only; GetBackBuffer returns a CPU-mirror snapshot.

The Windows export gate is PE inspection only. `Hardware-only` is a gap requiring GPU/driver/WSI, not an implementation; status-label meanings are available as tooltips on every source-status line. The panel has one light Windows appearance; there is no dark-theme setting or theme selector. High-contrast mode remains system-controlled, and the panel handles `WM_SETTINGCHANGE` and `WM_THEMECHANGED` so system accessibility colors can be applied.

## Why Win32 and not Qt

The target is a Windows control panel next to a wrapper that already exports Win32-shaped entry points. Raw Win32 with C++17 keeps the dependency list at zero beyond the platform SDK, avoids shipping a GUI framework runtime, and matches the project's existing CMake/CABI layout. Tooltips and tab buttons use comctl32; layout, drawing, themes, high-DPI scaling, and keyboard navigation are handled directly with the standard library and Win32 messages.

## Provenance

All panel code, layout, palette, and copy here are original clean-room work. No dgVoodoo2 logos, icons, screenshots, wording, or other upstream assets are included. The panel is not affiliated with dgVoodoo2 and makes no equivalence claim.
