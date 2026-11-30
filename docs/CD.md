# CD dry-run plan

Status: planning only. No push, tag, GitHub Release, package upload, deploy, token use, merge, or PR was performed. This file adds no workflow and grants no publishing permission. Every external release action stays blocked until a human explicitly authorizes it.

Baseline for this plan: commit `0d0a3edcfb4391f4f53a720bbc1191d218deb7d6`, branch `plan13/j13-cd`. Names below are a scheme, not a claim that artifacts exist.

## Artifacts

| Artifact | Proposed name | Source |
| --- | --- | --- |
| Linux x64 shared library | `openvoodoo-linux-x64-<short-sha>.tar.gz` containing `libopenvoodoo.so` | `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release` then `cmake --build build -j`; README names `build/libopenvoodoo.so` |
| Linux static library, supporting | same tarball, `libov_core.a` | CMake target `ov_core` |
| Windows x64 binaries from CI | payload `openvoodoo-windows-x64-<short-sha>-<run-id>.zip` containing `openvoodoo.dll` and `ov_control_panel.exe`; source is CI artifact `openvoodoo-msvc-x64` | `.github/workflows/msvc-x64.yml` uploads those two files from `build-msvc` on `windows-latest` |
| Rust crate source | `ov-0.1.0-<short-sha>-src.tar.gz` from `rust/` | `rust/Cargo.toml` declares `ov` 0.1.0, edition 2021; `rust/Cargo.lock` has no dependencies |

Copying the Windows CI bundle into a release payload, and any other remote storage of these artifacts, is part of the blocked action set below.

## Provenance

Each payload carries `PROVENANCE.txt` with these fields:

```text
source_commit=<full 40-character SHA>
source_ref=<branch or tag>
workflow=<workflow path or local-dry-run>
workflow_run_id=<GitHub run id or none-local-dry-run>
workflow_run_attempt=<attempt number or none-local-dry-run>
workflow_url=<run URL or none-local-dry-run>
triggering_event=<push|pull_request|workflow_dispatch|local-dry-run>
build_commands=<commands used>
```

Windows provenance must come from the `windows-latest` run that produced the CI artifact. A local dry run records `none-local-dry-run` for the workflow fields and is not eligible for publication. No run id or URL is asserted here.

## Checksum manifest

Each payload carries `CHECKSUMS.sha256`, generated with `sha256sum` over the final artifact files and `PROVENANCE.txt`. Verification is `sha256sum -c CHECKSUMS.sha256`. Checksums detect corruption, not forgery; no signature is claimed.

## Retention

Dry-run files stay under `OV_VERIFY_TMP` and are discarded after handoff. The existing Windows CI artifact remains only in GitHub Actions artifact storage; the workflow sets no `retention-days`, so no custom retention period is asserted. This plan creates no remote retention and no release asset. Any later authorized release must record its chosen retention in `PROVENANCE.txt` before upload.

## Rollback

Current rollback is a no-op: discard local dry-run files and keep the commit, because nothing external changed. After an authorized publication, rollback means unpublishing or hiding the bad asset, keeping the prior artifact set and checksums as the last known-good reference, never overwriting an existing tag or crate version, and recording the action in an incident note.

## Authorization gate

Blocked without explicit human authorization: `git push`, `git tag`, GitHub Release create/edit/publish, any package or asset upload (`cargo publish`, release assets, artifactories), deploy, merge or PR from this branch, token use, and publishing `workflow_dispatch`. No such action was taken.

## Validation limits

CI evidence is MSVC x64 compile and link, all discovered CTest targets, a Rust release build, and MinGW PE export inspection. The Linux `portable-verify` job in the same workflow runs `scripts/verify.sh` and `scripts/check_windows_exports.sh`. It does not validate Windows runtime behavior, GPU or driver behavior, WSI, or window presentation. SwiftShader is a software ICD, and offscreen readback is not WSI. Fake-backend unit tests prove routing and state translation only. These artifacts make no dgVoodoo2 equivalence claim.
