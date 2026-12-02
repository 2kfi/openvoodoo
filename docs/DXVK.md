# DXVK game-local setup

## What OpenVoodoo does—and does not do

OpenVoodoo includes an optional in-tree Vulkan **device-discovery runtime**, but it does not yet provide a Vulkan renderer. `createBestBackend` continues to select the Software reference backend. DXVK is a separate Direct3D translation system: OpenVoodoo does not route its own backend calls through DXVK. The C++ DXVK API described below inspects user-supplied DLL files; it does not load, inject, hook, launch, or execute DXVK.

The separate Windows helper `scripts/install_dxvk.ps1` downloads an official
DXVK release and installs the API-specific DLLs beside a selected game
executable. Windows then loads those game-local DLLs through its normal DLL
search order. This is a deployment helper, not a new OpenVoodoo rendering
backend, and it does not make OpenVoodoo's D3D shims use DXVK internally.

DXVK translates Direct3D 8, 9, 10, and 11 to Vulkan. It does **not** implement
Direct3D 12. See the [official DXVK project](https://github.com/doitsujin/dxvk).

## Install DXVK for a Windows game

Run PowerShell from the OpenVoodoo repository. Pass the actual game executable,
not a launcher executable:

```powershell
# Download the latest official release, identify game bitness, install D3D9 DLL,
# and add the optional FPS/GPU HUD configuration.
.\scripts\install_dxvk.ps1 -GameExe "C:\Games\Legacy\game.exe" -Api D3D9 -Hud
```

To pin a release, pass a version or tag:

```powershell
.\scripts\install_dxvk.ps1 -GameExe "C:\Games\Legacy\game.exe" -Api D3D11 -Version "3.2"
```

Without `-Version`, the helper queries the official
`doitsujin/dxvk` GitHub Releases API for the latest release. It downloads the
release's binary `.tar.gz` asset, not GitHub's source-code archive. When the
release API publishes a SHA-256 asset digest, the installer verifies it; if
there is no upstream digest, it prints the locally computed SHA-256 and does
not claim upstream verification.

The helper reads the game's PE machine field and automatically chooses the
`x32` or `x64` folder. The DLL architecture must match the **game executable**,
not the Windows OS. A 32-bit game on 64-bit Windows still needs x32 DLLs.

### DLLs installed for each API

The file mapping follows the
[official DXVK project's dependency list](https://github.com/doitsujin/dxvk#dll-dependencies):

| Game API | DLLs copied beside the executable |
| --- | --- |
| Direct3D 8 | `d3d8.dll`, `d3d9.dll` |
| Direct3D 9 | `d3d9.dll` |
| Direct3D 10 | `d3d10core.dll`, `d3d11.dll`, `dxgi.dll` |
| Direct3D 11 | `d3d11.dll`, `dxgi.dll` |
| Direct3D 12 | Not supported by DXVK |

Only the selected API's files are copied. Existing files with the same names
are backed up before replacement. This matters if another wrapper, mod, or
OpenVoodoo game-local proxy is already present.

### Configuration

DXVK uses `dxvk.conf` for per-game configuration. The installer does not
change configuration by default. Passing `-Hud` adds
`dxvk.hud = fps,devinfo` only when the file does not already define
`dxvk.hud`; an existing setting is left untouched. You can edit
`dxvk.conf` manually afterward.

DXVK normally reads `dxvk.conf` from the application's current working
directory, which is usually the game folder. Some launchers change the working
directory; in that case verify where the game writes its DXVK log files.
See the [official configuration guide](https://github.com/doitsujin/dxvk/wiki/Configuration).
Avoid changing obscure options unless a game requires a specific workaround.

### Rollback and updating

The helper stores original files and a manifest under
`.openvoodoo-dxvk-backup` in the game folder. To undo the latest managed
installation:

```powershell
.\scripts\install_dxvk.ps1 -GameExe "C:\Games\Legacy\game.exe" -Uninstall
```

Rollback checks that installed files have not changed since installation.
If you intentionally modified them and still want to restore the saved
originals, pass `-Force`:

```powershell
.\scripts\install_dxvk.ps1 -GameExe "C:\Games\Legacy\game.exe" -Uninstall -Force
```

Backups are retained after rollback. To update DXVK, roll back the managed
installation first, then run the installer again. Use `-WhatIf` to preview
the operation; it checks release metadata but does not download the binary
archive or change game files.

**Never copy DXVK DLLs into `C:\Windows\System32` or `SysWOW64`.** Keep
the setup local to the game directory. Replacing Direct3D DLLs in online
multiplayer games may violate game rules or trigger anti-cheat enforcement;
check the publisher's policy and do not use it where prohibited. The upstream
DXVK project explicitly warns about this risk in its
[README](https://github.com/doitsujin/dxvk#online-multi-player-games).

## Existing C++ directory validator

The OpenVoodoo C++ API remains an inspection-only helper:

```cpp
#include "ov/dxvk.h"

ov::DxvkLayout layout = ov::resolveDxvkDirectory("openvoodoo.ini");
if (layout.status != ov::DxvkStatus::Ok) {
  // layout.error names the directory, missing file or non-PE file.
}
```

It resolves a directory from `OV_DXVK_DIR` or `[dxvk] directory` in the
INI file. The environment variable wins over the INI value. The current
validator specifically requires `d3d11.dll` and `dxgi.dll`; `d3d9.dll`
is optional. It validates file presence, MZ/PE headers, and the PE DLL flag.
It does not validate DXVK authenticity, version, architecture, dependencies,
runtime compatibility, or GPU behavior. It is therefore not a complete
validator for every D3D8/9-only install layout.

| Status | Meaning |
| --- | --- |
| `Ok` | Required D3D11/DXGI files found and PE-checked |
| `NotConfigured` | Neither environment variable nor INI key provided |
| `MissingDirectory` | Configured path does not exist or is not a directory |
| `MissingFile` | Required `d3d11.dll` or `dxgi.dll` absent |
| `InvalidFile` | A present file lacks MZ/PE/DLL markers |

The directory validator does not download, copy, load, or execute any DLL.
The game-local PowerShell installer is the only part of this repository that
downloads the upstream release and stages files into a game folder.

## Verification boundary

The C++ `backend` CTest target uses synthetic PE-header files to cover valid,
missing, incomplete, non-PE, optional-file, INI-resolution, and no-implicit-
launch behavior. No real DXVK DLL is used by that test.

The Windows CI parses the installer script for PowerShell syntax. It does not
download the release, modify a real game folder, run a game, or establish
GPU/driver compatibility. Test the installer on a backed-up, non-critical
game before relying on it. The installer leaves a rollback manifest and
preserves original files, but it cannot guarantee a game will work with DXVK.
