# X64VM-Poco

A dedicated, real **x86-64 PC emulator** for the **Xiaomi Poco X3 Pro**
(Snapdragon 860 · Adreno 640 · 8 GB RAM · Android 13). Boots genuine x86-64
firmware and operating systems — including Windows x64 (later milestones) —
via QEMU TCG on the ARM64 host. Not a compatibility layer, not a mockup.

**Status: M1 done · M2 machinery done (Windows install path ready; T-D-W pending)** — see [`FIRST_REPORT.md`](FIRST_REPORT.md)
for the full repository audit, feasibility results, and test plan.

```
┌ Android app (Kotlin) ── JNI ──► x64vm glue (C++17) ──► QEMU aarch64-android
│  VM lifecycle · UI · input        config · QMP · frames   TCG + q35 + OVMF
└ thermal guard · monitoring └ safe limits (RAM/CPU/fps)
```

## Layout

| Path | Contents |
|---|---|
| `FIRST_REPORT.md` | Audit, feasibility, milestones, test plan (deliverable #1) |
| `scripts/` | Reproducible fetch/build/test pipeline (host + Android) |
| `native/tests/` | M2 host integration test (storage→QMP→input→frames) |
| `native/x64vm/` | Glue library: config, VM runtime, QMP, frames, JNI |
| `native/third_party/patches/` | All QEMU/GLib Android portability patches |
| `app/` | Kotlin app (VM control UI, SurfaceView display, thermal) |
| `docs/` | Architecture, QEMU-Android porting playbook, ADRs |
| `firmware/` | OVMF blobs land here after `scripts/build-native.sh` |

## Quick start

**On the phone (Termux):** see [`docs/termux-dev.md`](docs/termux-dev.md) —
`./scripts/termux-bootstrap.sh` runs the full pipeline on-device.

**CI (stable builds):** `.github/workflows/ci.yml` — host tests + debug APK.

**Linux x86-64 dev machine:**

```bash
# 1. everything: sources, patches, host QEMU, UEFI boot tests
./scripts/fetch-sources.sh        # pinned sources + Android patches
./scripts/build-native.sh         # host verification build (QEMU v11.1.4)
./scripts/run-uefi-test.sh        # T-H2 SeaBIOS + T-H3 OVMF→UEFI Shell
./scripts/run-m2-test.sh          # M2: qcow2 + ISO + QMP input + frames

# 2. Android ARM64 build (NDK required; set ANDROID_NDK_HOME or let fetch clone)
./scripts/build-android.sh        # aarch64-linux-android qemu-system-x86_64

# 3. app (Android Studio / AGP 8.5+, JDK 17)
./scripts/package-app-assets.sh   # OVMF into app/src/main/assets/firmware
./scripts/package-app-libs.sh     # qemu + qemu-img → app jniLibs (git-ignored)
gradle :app:assembleDebug        # or Android Studio
```

Requirements: Python 3.11+ (`venv`), gcc, git, make, cmake≥3.22, ninja,
meson, pkg-config — `scripts/lib.sh` bootstraps the Python tools into
`.venv/` automatically. Network: GitHub only (mirrors documented in
`FIRST_REPORT.md` appendix B).

## Safety limits (device-specific)

Guest RAM 512–6144 MB (default 1024) · vCPUs 1–6 (default 2) · frame capture
≤30 fps · thermal auto-pause at `THERMAL_STATUS_SEVERE`+ · TCG workers pinned
Gold→Silver. All enforced in `native/x64vm` — see `docs/architecture.md`.

## Tests

| Test | What it proves | Command |
|---|---|---|
| T-H2 | SeaBIOS boots under TCG (debugcon) | `./scripts/run-uefi-test.sh` |
| T-H3 | OVMF reaches **UEFI Interactive Shell** | same |
| T-A1 | aarch64-android ELF correct (interp `/system/bin/linker64`) | `./scripts/build-android.sh` |
| T-M2 | storage→config→QMP→input→frame integration (17 checks) | `./scripts/run-m2-test.sh` |
| T-D1… | on-device boot tests | `FIRST_REPORT.md` §8.1 (device) |
| T-D-W1… | Windows install on device | `docs/m2-windows-runbook.md` |

## License

**GPL-2.0-or-later** (see [`LICENSE`](LICENSE)) — compatible with QEMU
(GPLv2+). Third-party components and their licenses: [`THIRD_PARTY.md`](THIRD_PARTY.md).
