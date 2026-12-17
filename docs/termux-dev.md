# Termux on-device development (Poco X3 Pro)

Debug loop: build & test **on the phone itself** inside Termux — no GitHub
Actions minutes consumed. Stable/release builds go through
`.github/workflows/ci.yml` later.

Why this works: our scripts are portable (system-tools-first), and the
Android portability patches (memfd shm, ivshmem off, GLib statx) apply
cleanly to a Termux/bionic native build too — the same code paths the APK
uses.

## 1. One-time setup (inside Termux)

```bash
pkg update -y
pkg install -y git python clang cmake ninja make pkg-config patch coreutils
```

Get the repo onto the phone (once pushed to GitHub):

```bash
git clone <repo-url> ~/X64VM-Poco && cd ~/X64VM-Poco
git checkout arena/f5702709-x64vm-poco
```

## 2. Run the whole pipeline on-device

```bash
./scripts/termux-bootstrap.sh
```

This runs, in order:

| Stage | Expect |
|---|---|
| fetch + patches | ✓ lines for each clone/patch (idempotent) |
| native QEMU build | `QEMU emulator version 11.1.4 (…-dirty)` |
| T-H2 | `T-H2 PASS (SeaBIOS + TCG CPUID signature)` |
| T-H3 | `T-H3 PASS (UEFI Interactive Shell reached)` |
| T-M2 | `M2 INTEGRATION TEST: ALL PASS` (17 checks) |

**Paste the final summary back** — that IS the on-device verification
(same tests as CI, running on the Snapdragon 860).

> Note: the NDK is skipped on-device (`FETCH_SKIP_NDK` semantics): NDK
> host tools are x86_64 and cannot run on the phone. Cross-builds for the
> APK happen in CI; Termux builds the *native* flavor for testing.

## 3. Root extras (optional)

With root you can inspect/verify the real hardware behavior:

```bash
# CPU topology + current governor (SD860: cpu0 Gold 3.2GHz, 1-3 Silver, 4-7 Little)
su -c 'cat /sys/devices/system/cpu/cpu*/cpufreq/scaling_cur_freq'
# Thermal zones while a VM runs (feeds our THERMAL_STATUS guard)
su -c 'for z in /sys/class/thermal/thermal_zone*; do echo -n "$z: "; cat $z/type $z/temp; done'
# Run the test pipeline with full priority (careful: heat!)
nice -n -10 ./scripts/run-uefi-test.sh
```

Later (T-D): run the **exact APK binaries** on-device without installing
the APK — push `build-arm64/` + `prefix-arm64/` via `adb` or cloud storage,
then:

```bash
export LD_LIBRARY_PATH=$PWD/prefix-arm64/lib:$PWD/prefix-arm64/lib/aarch64-linux-android
./qemu-system-x86_64 -machine q35 -m 512 -display none -serial file:uefi.log \
  -drive if=pflash,format=raw,readonly=on,file=edk2-x86_64-code.fd \
  -drive if=pflash,format=raw,file=vars.fd -boot order=c
# → check uefi.log for "UEFI Interactive Shell" (T-D1)
```

## 4. What runs where

| Task | Termux (this guide) | GitHub Actions (`ci.yml`) | PC/Android Studio |
|---|---|---|---|
| fetch + patches | ✅ | ✅ | ✅ |
| native build + T-H/T-M2 tests | ✅ on-device | ✅ x86_64 | ✅ |
| NDK cross-build (APK qemu) | ❌ (x86_64 host tools) | ✅ | ✅ |
| APK assemble | ❌ (no Android SDK) | ✅ (stable path) | ✅ |
| Windows ISO download/install (T-D-W) | ✅ (phone has full internet) | — | — |

## 5. Troubleshooting

- **glib/iconv warning**: Termux targets API < 28; if glib's iconv probe
  fails the build continues (GLib falls back to its internal conversion).
- **`pkgconf` paths**: scripts only inject Debian `/usr` paths when
  `/usr/include` exists — on Termux pkgconf's `$PREFIX` defaults are used.
- **No `g++`**: `run-m2-test.sh` auto-falls back to `clang++`.
- **Heat during builds**: full `make -j` on the Gold cores warms the phone;
  the thermal guard in the app auto-pauses the *guest* at
  `THERMAL_STATUS_SEVERE`, but consider `-j4` for comfort:
  `MAKEFLAGS=-j4 ./scripts/build-native.sh`.
