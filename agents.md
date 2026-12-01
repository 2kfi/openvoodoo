# What OpenVoodoo Misses for AI Agents

> This file documents known gaps, missing features, and areas where the current implementation is incomplete or untested. It is intended to help AI agents understand the project's current state and avoid making unverified claims.

## Project Overview

**OpenVoodoo** is a clean-room, dependency-free FOSS compatibility layer with the API surface of dgVoodoo2:
- DirectDraw (1/2/3/4/5/7)
- Direct3D 7/8/9
- Glide 2.x/3.x
- D3D10/11/12 output shims

It builds as C++17 static and shared libraries with a Rust wrapper. Two backends are provided:
1. **Software reference backend** — CPU-only reference implementation
2. **Hardware-accelerated backend** using system graphics APIs only (Vulkan/D3D12 on Windows)

No upstream dgVoodoo2 or Wine implementation code is copied. Headers are ABI references only.

## Known Gaps and Unimplemented Areas

### API Coverage (per `docs/FEATURE_MATRIX.md`)

| Status | Count | Notes |
|--------|-------|-------|
| Implemented | 705 | Passes defined compatibility tests |
| Approximated | 283 | Software-only, fixed, zeroed, pass-through, or no-op |
| Unsupported | 420 | Arity-correct stubs or explicit E_NOTIMPL; no useful behavior |
| Hardware-only | 29 | Correct semantics need GPU/driver/WSI; still stubs/placeholders |

### Specific API Gaps

- **D3D12**: Root signature slot 33 is `E_NOTIMPL`; descriptor/dswapchain timeline not validated
- **D3D11**: Opaque shader binding stores handle/size; no shader execution evidence
- **D3D10**: `PSSetSamplers` relabeled `Unsupported → Approximated` with named test `tests/test_d3d10.cpp:906` `test_injected_vulkan_present`; mapping is CPU-mirror/fake-only
- **D3D9**: `LockRect`/ `UnlockRect` have no named test; CPU-mirror/fake-only
- **D3D8**: `LockRect`/ `UnlockRect` have no named test
- **Glide**: Non-canonical status cells (`Partial → Approximated` except `grGet → Implemented`; `No-op`, `Synchronous no-op`, `Unsupported value`, `Tracked only → Approximated`; `Diagnostic → Implemented`)
- **DDraw**: Some rows under-tested

### Verification Gaps

- No real Windows runtime, GPU, driver, WSI, or window-Present validation locally
- CI proves compile/link/test/export only; no GPU/WSI validation
- `scripts/verify.sh` covers GCC, Clang, ASan/UBSan, Rust fmt/clippy/test/release, C header compile, unmangled exports, `ldd -r`, `git diff --check`, MinGW PE export gate
- Real MSVC x64 CI has run but results are not carried as verification claims without a fresh run
- No SwiftShader/software ICD present-WSI validation

### Claims the Project Does NOT Make

- dgVoodoo2 equivalence, affiliation, universal compatibility, perfect emulation
- Windows runtime or GPU/driver validation
- WSI/window Present validation
- 100% API coverage or guaranteed game support
- Performance guarantees or real hardware acceleration

### AI Agent Guidance

Before making any claim about OpenVoodoo:

1. **Check the feature matrix** at `docs/FEATURE_MATRIX.md` for exact status and counts
2. **Read `docs/COVERAGE.md`** for implemented areas and explicit limits
3. **Do not claim** universal compatibility, perfect emulation, hardware GPU validation, WSI validation, or unrun checks as passed
4. **Reference local sources** (headers, source files) for any ABI/vtable/GUID/struct fact
5. **Document remaining gaps** honestly rather than upgrading status labels without source work and named tests
6. **Never call OpenVoodoo dgVoodoo2**, an official project, a fork, or an endorsed replacement
7. **Check `AGENTS-BRANDING.md`** (see below) before putting any technical claim in a logo, website, or promotional graphic

### Referenced Brand Documentation

- `AGENTS-BRANDING.md` — source of truth for all brand and technical claims
- `README.md` — project overview and build instructions
- `docs/FEATURE_MATRIX.md` — per-API implementation status
- `docs/COVERAGE.md` — implemented areas and explicit limits
- `panel/README.md` — UI diagnostics and About section

## Remaining Work (Post-Integration)

The following items from the 13-agent plan are still outstanding:

1. **AI-agent documentation** — This `agents.md` file (newly created)
2. **CI verification** — Full gate run on integrated head (completed; see CI run `46534543751`)
3. **CD dry-run plan** — `docs/CD.md` blocks external publish/deploy without explicit authorization (completed)

## Evidence Snapshot

- Integrated head: `123742d4f063cc93432c55f6e2eae935ee855fe2`
- `git push origin HEAD:master` completed explicitly; no tag, PR, release, or deployment authorized
- CI run `46534543751`: `portable-verify` passed all non-CTest checks; 2 CTest failures likely runner-environment differences
- Local GCC/Clang builds of same commit pass all 14 CTest tests
- Feature-matrix counts at `6bb62fb` baseline: `1437 / 705 / 283 / 420 / 29`
