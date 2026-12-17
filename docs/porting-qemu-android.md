# Porting QEMU to aarch64-android — playbook

The exact steps used to build `qemu-system-x86_64` for Android/ARM64, with
each blocker and its fix. Reproduce with `scripts/fetch-sources.sh` +
`scripts/build-android.sh`.

## Toolchain

- NDK r23b (r27c fine): clang 12+, `aarch64-linux-android30-clang` wrapper
  (API 28+ required: bionic ships `iconv` from API 28).
- Prefix: `$DEPS/prefix-arm64` containing cross-built zlib(-fPIC), pcre2,
  pixman, glib (glib/gobject/gio only — no module deps).

## Configure invocation (known-good)

```
./configure --cross-prefix=          # empty: forces cross mode via --cc
  --cc=$NDK/.../aarch64-linux-android30-clang
  --cxx=$NDK/.../aarch64-linux-android30-clang++
  --host-cc=gcc
  --target-list=x86_64-softmmu
  --disable-docs --disable-werror <standard feature disables>
  -Dvhost_user=disabled -Dvhost_kernel=disabled
  -Dvhost_net=disabled  -Dvhost_vdpa=disabled
```
Run it from inside the build dir (`mkdir build-arm64 && cd build-arm64 && ../configure`).

## Blockers & fixes (all encoded as patches in native/third_party/patches)

| # | Blocker | Fix | Patch |
|---|---|---|---|
| 1 | `shm_open`/`shm_unlink` undefined — bionic has no POSIX SHM in older APIs (QEMU util/oslib-posix.c) | `#ifdef __ANDROID__` shim over `memfd_create` (anonymous file == shm semantics for QEMU's use) | `qemu/0001-android-shm-open-memfd-shim.patch` |
| 2 | `ivshmem` device needs shm + eventfd, breaks Android builds | gate `have_ivshmem` on `__ANDROID__ == ''` | `qemu/0002-android-disable-ivshmem.patch` |
| 3 | GLib 2.74 `statx` member checks (`st_mtimensec`) — NDK headers lack it, statx fails → meson build aborts | skip `*timensec` member tests under `__ANDROID__` (bionic always populates `st_mtim`) | `glib/0001-android-skip-st-mtimensec-member-checks.patch` |
| 4 | `C library 'rt' not found` — QEMU probes `shm_open` in `librt`; bionic has no librt | empty `librt.a` stub installed into NDK sysroot (symbols live in libc) | done by `build-deps-android.sh` |
| 5 | `libvhost-user` `__virtio64` typedef clash with NDK headers | disable vhost_* features (not needed for TCG) | configure `-Dvhost_*=disabled` |
| 6 | `iconv not found` | use `android30` wrapper (iconv from API 28) | — |
| 7 | GLib subprojects (`gvdb`, `libffi`) fetched from gitlab/wrapdb (blocked / glib-specific) | stage GitHub mirrors into `subprojects/` (`.git` must be removed — meson refuses git subprojects) | `fetch-sources.sh` |
| 8 | QEMU FP wraps (dtc, keycodemapdb, softfloat, testfloat) point at gitlab.com | GitHub mirrors at pinned SHAs + `packagefiles/` overlays | `fetch-sources.sh` |

## QEMU feature decisions for Android

- `--target-list=x86_64-softmmu` only (M1). No user-mode emulation.
- KVM/Xen/slirp/spice/gtk/sdl/vnc disabled (no kernel virt, no display
  servers needed: frames go through QMP screendump → virtio-gpu later).
- `-display none -vga std`: keeps a console for screendump while rendering
  nothing to a (nonexistent) host display.

## Verification

- Host build (`build-native.sh`) + `run-uefi-test.sh` (T-H2 SeaBIOS, T-H3
  OVMF → UEFI Shell) proves the source tree + patches are sane.
- `build-android.sh` cross-builds and asserts: ELF64 AArch64, interpreter
  `/system/bin/linker64`, NEEDED bionic/pixman/glib only.
- On-device boot test = T-D1–T-D4 (see FIRST_REPORT §8.1), next step on a
  real Poco X3 Pro.
