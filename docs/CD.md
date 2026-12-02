# Release pipeline

OpenVoodoo releases are built and published by [`.github/workflows/cd.yml`](../.github/workflows/cd.yml) when a version tag matching `v*` is pushed.

## Release packages

| Asset | Contents |
| --- | --- |
| `openvoodoo-linux-x64.tar.gz` | Linux x64 `libopenvoodoo.so` and `libov_core.a` |
| `openvoodoo-windows-x64.zip` | MSVC x64 `openvoodoo.dll`, Control Panel, and game-local API DLL aliases |
| `openvoodoo-windows-x86.zip` | MSVC Win32 `openvoodoo.dll`, Control Panel, and game-local API DLL aliases (the generated Win32 package omits the `d3d12.dll` alias) |
| `PROVENANCE.txt` | Source commit, tag, workflow run, and build metadata |
| `CHECKSUMS.sha256` | SHA-256 checksums for release packages and provenance |

The release workflow builds the default configuration. Vulkan discovery is an optional build feature and is not enabled in these default release packages.

## Build and verification boundaries

- The tag-triggered workflow builds Linux x64, Windows x64, and Windows Win32 packages.
- The Win32 package excludes the D3D12 proxy alias and its release CTest run excludes the D3D12 runtime test.
- The separate CI workflow covers compiler, sanitizer, Rust, export, and Vulkan-enabled build/test checks.
- These checks establish build, ABI, export, and mocked discovery behaviour. They do not establish game compatibility, physical-GPU rendering, driver compatibility, WSI, or presentation.

Match Windows DLL architecture to the **game executable**, not the host operating system. Deploy DLLs beside the game executable, back up existing files, and never replace Windows system DLLs.

## Publishing

1. Update all version identifiers together: the CMake project, `ov_version()`, Rust package and lockfile, and version assertions/documentation.
2. Confirm the target commit contains the release workflow and release notes.
3. Push the version tag, for example `v0.2.0`, to trigger the pipeline.
4. Wait for all package-build jobs to succeed; the release job then uploads assets, provenance, and checksums and publishes the GitHub Release.

Never overwrite an existing published tag. Correct a bad release with a new version or a clearly documented replacement process.
