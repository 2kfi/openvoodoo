# AGENTS.md

Instructions for agents working in this repository. Read before editing. This is a short index; the files under "Current truth" win if they disagree with a summary here.

## Purpose

OpenVoodoo is an independent, clean-room compatibility layer for legacy graphics interfaces: DirectDraw, Direct3D 7/8/9/10/11/12 shims, a Glide 2.x-shaped interface, INI configuration, a C ABI, a Rust wrapper, and a Windows Control Panel. It builds as C++17 static and shared libraries. It is not dgVoodoo2 and makes no equivalence claim.

## Current truth

- `README.md` — build, scope, exports, MSVC and library facts.
- `docs/COVERAGE.md` — implemented areas and explicit limits.
- `docs/FEATURE_MATRIX.md` and `docs/FEATURE_MATRIX_*.md` — per-slot/per-export status and gap notes. Evidence line numbers are historical approximations: find rows by function name and verify against current source.
- `docs/VERIFICATION.md` — what gates actually check and what remains unverified.
- `src/`, `include/`, `tests/`, `scripts/` — executable truth; docs can lag source.

Backend selection and Vulkan-related decisions are changing: read current `src/backend*.cpp`, `README.md` and `docs/COVERAGE.md` before claiming a backend, fallback or present behavior. Do not repeat older backend conclusions.

## No-equivalence and clean-room rules

- Never call OpenVoodoo dgVoodoo2, an official project, a fork, an endorsed product, or an equivalent replacement. Never claim universal compatibility, complete API coverage, perfect emulation, game support or performance unless current docs and tests verify that exact claim.
- Wine headers and upstream dgVoodoo2 were ABI/signature references only; no upstream source, assets or docs are copied in. Public Khronos Vulkan ABI declarations are ABI facts only. Cite local headers/sources for new ABI facts; add no third-party dependencies.

## Status vocabulary

Use only these four labels, with these meanings (from `docs/FEATURE_MATRIX.md`):

| Label | Meaning |
| --- | --- |
| `Implemented` | Source assigns a function that performs real shim work (create, store, validate, draw, blit, map, COM identity). |
| `Approximated` | Assigned, but behavior is software-only, fixed, zeroed, pass-through or a no-op success. |
| `Unsupported` | Arity-correct stub or explicit `E_NOTIMPL`; no useful behavior. |
| `Hardware-only` | Correct semantics need GPU/driver/WSI; source still uses a stub or zero placeholder. This is a gap, not an implementation. |

CPU-only mimics stay `Approximated` or `Implemented` with an explicit CPU-only note. Do not relabel `Unsupported` or `Hardware-only` as `Implemented`/`Approximated` without source code that does the work and tests that exercise it.

## Rules for changes and claims

- Keep API shims separated by file/region (`src/ddraw.cpp`, `src/d3d*.cpp`, `src/glide.cpp`, `src/backend*.cpp`, `include/ov/compat/`). Preserve vtable slot order and arity; use the existing arity-correct stubs.
- Runtime/GPU claims need real evidence. Unit tests with fake backends prove routing and state translation only; a software ICD is not a hardware GPU; offscreen readback is not WSI/window presentation. Say which checks ran and which did not; never report an unrun check as passed.
- Report residual gaps plainly rather than upgrading a status or rewriting a feature matrix to look complete.

## Build and test

Requirements: C++17 compiler, CMake 3.16+, Rust 2021 toolchain; Ninja, `g++`/`clang++`, `cc`, `nm`, `ldd` and Git for `scripts/verify.sh`.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
cd rust && cargo test
```

MSVC builds both architectures: x64 with `-A x64` and Win32 with `-A Win32` (or from an x86 `cl.exe` environment). Both architectures build DirectDraw, D3D7/8/9/10/11/12, Glide, both input paths, and the software rasterizer. The Win32 D3D12 shim compiles and exports like the x64 one; no Win32 D3D12 runtime behavior has been exercised on Windows in this tree. Win32 `__stdcall` exports are mapped to undecorated names by `cmake/openvoodoo-x86.def` (MSVC) and `-Wl,--kill-at` (MinGW). CI runs separate `msvc-x64` and `msvc-x86` jobs plus MinGW x64/x86 PE export gates; it uses Ninja with `cl.exe`/`link.exe`, runs all 15 CTest targets on x64 and 14 on Win32 (the `d3d12` runtime test is excluded on Win32), plus a Rust release build on x64, and claims no Windows runtime or GPU validation. Local evidence in this environment is the MinGW i686 and x86_64 cross builds plus PE export inspection only; MSVC Win32 and Wine execution were not run. Local VS 2022 equivalent:

```sh
cmake -S . -B build-msvc -G "Visual Studio 17 2022" -A x64
cmake --build build-msvc --config Release
ctest --test-dir build-msvc -C Release --output-on-failure

cmake -S . -B build-msvc-x86 -G "Visual Studio 17 2022" -A Win32
cmake --build build-msvc-x86 --config Release
ctest --test-dir build-msvc-x86 -C Release --exclude-regex "^d3d12$" --output-on-failure
```

## Verification

```sh
scripts/verify.sh                 # full: GCC, Clang, ASan/UBSan, Rust, ABI/export checks
scripts/verify.sh --quick         # same, skips ASan/UBSan build and test
OV_VERIFY_TMP=/tmp/opencode/ov-verify-agent scripts/verify.sh  # isolated trees
scripts/check_windows_exports.sh  # MinGW cross-build, PE export table only
git diff --check
```

`verify.sh` resolves the repo from its own location, keeps build trees/logs under `OV_VERIFY_TMP` (default `/tmp/opencode/ov-verify`), and ends with `VERIFICATION PASSED` only if no check failed. Point `CARGO_TARGET_DIR` inside that directory too if you need Cargo outputs isolated. The Windows export script is not a Windows runtime check.

## Worktree and commits

- Work only in your assigned worktree/branch. Edit only files you own; do not touch a shared checkout or another worker's branch, and do not edit files outside your ownership even when a fix looks trivial.
- Keep changes scoped: no unrelated refactors and no edits to build files, source, tests, workflows, feature matrices or brand instructions unless they are explicitly yours.
- Verify before committing. Commit only owned files with identity `2kfi <2kfi@users.noreply.github.com>`.
- Never push, merge, or open a PR from a worker branch. Hand off with the commit SHA and an honest list of checks run and gaps left.
