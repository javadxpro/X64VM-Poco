# ADR-0001: QEMU + TCG as the emulation foundation

**Status:** accepted (evaluation completed, First Report §6)
**Date:** 2026-12-17

## Context

X64VM-Poco must execute genuine x86-64 code (Windows x64 eventually) on an
AArch64-only host. Options: (a) build a custom DBT from scratch, (b) integrate
QEMU TCG, (c) use an interpreter (too slow), (d) static translation layers
(incompatible with full OS boot).

## Decision

Build on **QEMU v11.1.4, TCG backend**, with the Android portability patches
in `native/third_party/patches/`. Device models (q35, virtio, USB, AHCI) and
OVMF firmware come from the same ecosystem.

## Consequences

- GPLv2+ compatible with our GPL-2.0-or-later LICENSE (QEMU is GPLv2+).
- Immediate access to mature x86-64 TCG + device models; boots SeaBIOS/OVMF
  today (verified T-H2/T-H3).
- Custom-DBT path stays open: modules remain replaceable (see ADR-0002);
  TCG's performance ceiling is known and will be measured (M4).
- Maintenance cost: rebasing our small patch set across QEMU releases
  (patches are narrow and stable by design).
