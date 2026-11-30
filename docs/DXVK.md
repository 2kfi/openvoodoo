# DXVK prebuilt binaries

This file is the current truth for DXVK in OpenVoodoo. It replaces the earlier
plan that selected an in-tree Vulkan backend.

OpenVoodoo has **no** in-tree Vulkan runtime and **no** DXVK implementation.
`createBestBackend` always returns the Software reference backend. `createBackend`
returns `nullptr` for the legacy `BackendKind::Vulkan` value; that value is kept
only so parallel branches and existing source keep compiling. There is no silent
Vulkan path.

This tree does not bundle, download, copy, load, execute or certify DXVK DLLs.
A directory of prebuilt DXVK DLLs is supplied by you, and this library only
inspects it. Other parts of the tree may load system libraries, and the OpenGL
input backend has its own loader; these statements and the APIs below concern
DXVK DLLs only. Nothing here claims DXVK equivalence, correctness against a
particular DXVK release, GPU behavior, or WSI/window presentation.

## What is implemented

| Capability | Status | Notes |
| --- | --- | --- |
| Resolve a directory from `OV_DXVK_DIR` or `[dxvk] directory` | Implemented | Env var wins over the INI value |
| Check required/optional files and PE DLL headers | Implemented | Presence plus MZ/PE signatures and `IMAGE_FILE_DLL`; non-regular files are never opened, required ones are missing and optional ones are skipped; not a signature or version check |
| Explicit errors for missing, incomplete or wrong files | Implemented | See the status table below |
| Load DXVK, translate D3D calls, present through DXVK | Unsupported | No loader, injection, hooking or rendering code exists here |
| GPU/driver/WSI behavior of a user's DXVK setup | Hardware-only | Gap requiring real hardware/driver/WSI evidence; not implemented |
| dgVoodoo2 equivalence | Unsupported | No equivalence claim is made |

## Configure a directory

Set the environment variable:

```sh
OV_DXVK_DIR=/path/to/your/dxvk/prebuilt/bin
```

or add the key to the INI file (the panel writes this same key):

```ini
[dxvk]
directory=C:\Tools\dxvk\prebuilt\bin
```

`OV_DXVK_DIR` overrides the INI value. If neither is set, the API returns
`NotConfigured` with an explicit message. A null or empty `configPath` skips the
INI lookup, so env-only configuration needs no file.

The directory must contain `d3d11.dll` and `dxgi.dll`. `d3d9.dll` is optional;
if it is present it is checked too. Each inspected file must have an MZ DOS
header, a PE signature and the DLL flag in its COFF characteristics. This is
file-format inspection only: it does not prove the DLL is genuine, complete,
compatible or safe.

## C++ API

```cpp
#include "ov/dxvk.h"

ov::DxvkLayout layout = ov::resolveDxvkDirectory("openvoodoo.ini");
if (layout.status != ov::DxvkStatus::Ok) {
  // layout.error names the directory, missing file or non-PE file.
}
```

`validateDxvkDirectory(path)` inspects an explicit path without consulting env
or INI. `dxvkStatusName`, `dxvkDirectoryEnvVar` and `dxvkDirectoryConfigKey`
expose stable names for diagnostics. No API in `ov/dxvk.h` creates a process,
modifies files, or performs network I/O.

| Status | Meaning | Error text starts with |
| --- | --- | --- |
| `Ok` | Required DLLs found and PE-checked | No error |
| `NotConfigured` | Neither env var nor INI key provided | `DXVK prebuilt binaries are not configured` |
| `MissingDirectory` | Path absent or not a directory | `DXVK directory '...' does not exist or is not a directory` |
| `MissingFile` | Required `d3d11.dll` or `dxgi.dll` absent | `DXVK directory '...' is missing required prebuilt DLL(s)` |
| `InvalidFile` | A present file lacks MZ/PE/DLL markers | `DXVK file '...' is not a PE DLL` |

## Running a legacy app with your own DLLs

DXVK's usual Windows layout expects `d3d11.dll` and `dxgi.dll` beside the target
executable. Copying and launching are **your** actions, performed outside this
library; OpenVoodoo does neither for DXVK DLLs. For example, in a Windows command
prompt:

```cmd
copy "%OV_DXVK_DIR%\d3d11.dll" "C:\Games\Legacy\"
copy "%OV_DXVK_DIR%\dxgi.dll"  "C:\Games\Legacy\"
"C:\Games\Legacy\legacy.exe"
```

With Wine on another host:

```sh
cp "$OV_DXVK_DIR"/d3d11.dll "$OV_DXVK_DIR"/dxgi.dll /path/to/game/
wine /path/to/game/legacy.exe
```

Add `d3d9.dll` the same way only if the application needs D3D9 and you have a
matching prebuilt copy. Which DXVK release, Vulkan loader, driver and DLL bitness
to use is your decision. This project supplies no binaries and has not run this
combination on a Windows host, so the outcome is unverified here.

## Verification boundary

The `backend` CTest target covers a valid directory, a missing directory, missing
files, a non-PE file, optional `d3d9.dll`, a non-regular optional `d3d9.dll` that
must not be opened, INI resolution and the absence of an implicit launch. It uses
synthetic files with hand-written PE headers; no real DXVK DLL is used. See
[VERIFICATION.md](VERIFICATION.md) for the full gate list.
