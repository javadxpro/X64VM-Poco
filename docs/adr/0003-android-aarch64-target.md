# ADR-0003: First target = aarch64-android (device build), host build for tests

**Status:** accepted
**Date:** 2026-12-17

## Context

Development happens on two targets: the real device (Poco X3 Pro, ARM64
Android) and a Linux x86-64 host used for automated verification.

## Decision

- The **shipped** build is `qemu-system-x86_64` for `aarch64-android`
  (`scripts/build-android.sh`), plus `libx64vm.so` (CMake/NDK) and the
  Kotlin app (arm64-v8a only — this project targets one device).
- The **host** build (`scripts/build-native.sh`) exists solely for CI-style
  verification (boot tests T-H2/T-H3, patch-series sanity) and is never
  packaged.

## Consequences

- All tests runnable without a device stay green via the host build; the
  device build is verified structurally (ELF/interp/NEEDED) until on-device
  tests (T-D*) run.
- Two build trees (`build/`, `build-arm64/`) coexist in the QEMU checkout;
  scripts keep them isolated.
- No macOS/Windows hosts are supported (not needed for this device).
