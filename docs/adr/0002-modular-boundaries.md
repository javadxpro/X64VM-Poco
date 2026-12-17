# ADR-0002: Module boundaries keep CPU translation replaceable

**Status:** accepted
**Date:** 2026-12-17

## Context

Requirement: keep CPU translation separate from hardware emulation, and keep
modules replaceable — a future custom DBT (x86-64→ARM64) or accelerated
display path must be swappable without rewriting the app.

## Decision

1. **Glue vs engine split**: everything we own lives in `native/x64vm`
   (config, lifecycle, QMP, frames). QEMU is treated as a *black-box engine*
   driven only through (a) its CLI and (b) the QMP protocol — no QEMU
   internals are linked into our library.
2. **Seams**:
   - control plane = QMP (JSON over AF_UNIX) — engine-replaceable;
   - display plane = `frame_sink` RGBA interface — producer swappable
     (screendump → virtio-gpu → custom);
   - config plane = `VmConfig` — engine-agnostic fields only.
3. Any QEMU source patches live exclusively under
   `native/third_party/patches/`, never in glue code.

## Consequences

- Replacing TCG with a custom DBT means replacing the engine binary + its
  arg/QMP surface, not the app or glue.
- Slight overhead: QMP round-trips instead of in-process calls (acceptable:
  control-frequency traffic only; frames have a dedicated path).
- Enforced by review rule: `native/x64vm` must not `#include` anything under
  `.deps/src/qemu`.
