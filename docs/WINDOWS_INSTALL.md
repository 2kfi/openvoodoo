# Windows game-local installation

OpenVoodoo's Windows build produces one shared implementation module and
copies it under the DLL names commonly used by legacy graphics APIs. The
copies are identical; they are deployment aliases, not independent API
backends.

## Build and install

Build either architecture with MSVC. The architecture must match the game executable, not the Windows installation:

~~~powershell
# 64-bit games
cmake -S . -B build-msvc-x64 -G Ninja -DCMAKE_CXX_COMPILER=cl.exe -DCMAKE_BUILD_TYPE=Release
cmake --build build-msvc-x64 --parallel
./scripts/check_windows_proxy_dlls.ps1 -BuildDirectory build-msvc-x64
cmake --install build-msvc-x64 --prefix C:/OpenVoodoo/x64

# 32-bit games (run from an x86 MSVC developer environment)
cmake -S . -B build-msvc-x86 -G Ninja -DCMAKE_CXX_COMPILER=cl.exe -DCMAKE_BUILD_TYPE=Release
cmake --build build-msvc-x86 --parallel
./scripts/check_windows_proxy_dlls.ps1 -BuildDirectory build-msvc-x86
cmake --install build-msvc-x86 --prefix C:/OpenVoodoo/x86
~~~

The build directory and install prefix contain:

| DLL | Export surface intended to be resolved through this name |
| --- | --- |
| ddraw.dll | DirectDraw 1–7, including the Direct3D 7 factory |
| d3d8.dll | Direct3D 8 factory |
| d3d9.dll | Direct3D 9 factory |
| d3d10.dll | D3D10 device creation exports |
| d3d11.dll | D3D11 device creation exports |
| d3d12.dll | D3D12 device/debug creation exports (built for both architectures) |
| glide2x.dll | Glide 2.x exports |
| glide3x.dll | Compatibility alias; same Glide 2.x-shaped export set |

The aliases contain the same exported symbol set as openvoodoo.dll for the
selected architecture. Win32 `d3d12.dll` compiles, links and exports like the
x64 one, but its CPU-side commands have not been exercised on Windows in this
tree, so no Win32 D3D12 runtime claim is made. These are not per-API builds. No dxgi.dll alias is produced: this project
does not currently provide a DXGI factory/object implementation.

## Deploy beside a game

1. Identify which graphics DLL name the game imports.
2. Back up any existing game-local DLL with that name.
3. Copy only the matching alias (or aliases, when the game imports multiple
   supported APIs) from the build directory or install prefix into the folder
   containing the game's executable.
4. Launch the game normally. Remove the copied alias to roll back.

Do not replace DLLs in Windows system directories. Keep deployment local to
the game directory.

## Important compatibility limits

- Build outputs are architecture-specific. Use the x64 package for 64-bit games
  and the Win32 package for 32-bit games. A 64-bit Windows installation can run
  32-bit games, but those games still require 32-bit DLLs.
- DLL naming solves loader discovery only. It does not make every exported
  method implemented or guarantee that a particular game will run. Check
  FEATURE_MATRIX.md for the status of individual APIs.
- D3D10/11/12 exports are currently limited shims with no GPU execution or
  window output. In particular, the bundle does not supply a DXGI proxy.
- Glide and DirectDraw coverage is partial. Real-game, window-presentation,
  GPU/driver, and dgVoodoo2-equivalence claims require separate validation.
- The Windows CI checks x64 and Win32 compilation, CTest, and that the aliases
  are exact copies. It does not launch games or establish game compatibility.

Use this bundle as an explicit, reversible testing deployment—not as a
replacement for Windows system graphics components.
