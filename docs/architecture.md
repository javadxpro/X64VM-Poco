# X64VM-Poco — Architecture

Dedicated x86-64 PC emulator for the **Xiaomi Poco X3 Pro** (Snapdragon 860,
Adreno 640, 8 GB RAM, Android 13). Not a compatibility layer: a real machine
emulator (CPU + memory + firmware + devices) whose guest can boot and run
genuine x86-64 operating systems, including Windows x64 (later milestones).

## Module map

```
                    ┌─────────────────────────────────────────────┐
                    │  app/  (Kotlin)                             │
                    │  MainActivity · X64Vm (JNI facade)          │
                    │  config UI · input · thermal listener       │
                    └───────────────┬─────────────────────────────┘
                                    │ JNI (native/x64vm/jni)
                    ┌───────────────▼─────────────────────────────┐
                    │  x64vm glue (C++17, native/x64vm)           │
                    │  vm_config  · validated VM definition       │
                    │  vm_runtime · process lifecycle, thermal    │
                    │  qmp_client · QMP/JSON control channel      │
                    │  frame_sink · PPM→RGBA frame delivery       │
                    │  platform   · affinity, SD860 topology      │
                    └───────────────┬─────────────────────────────┘
                                    │ exec + AF_UNIX QMP
                    ┌───────────────▼─────────────────────────────┐
                    │  QEMU (aarch64-android build, v11.1.4)      │
                    │  CPU Engine: TCG (x86-64 → ARM64 JIT)       │
                    │  Memory Engine: softmmu, KVM-less            │
                    │  Devices: q35, OVMF pflash, virtio, USB…     │
                    └─────────────────────────────────────────────┘
```

## Module responsibilities

| Module | Owns | Replaceable? |
|---|---|---|
| **CPU Engine** | QEMU TCG: x86-64 decode → IR → ARM64 JIT; vCPU threads | yes — custom DBT can replace TCG (interface = QEMU target plugins / module swap), see porting doc |
| **Memory Engine** | softmmu, guest RAM, address spaces, dirty tracking | yes (QEMU-internal; M4 evaluates custom memory map for Android) |
| **Virtual Hardware** | q35 machine, PCI, OVMF/UEFI, storage, USB/HID, net, audio models | yes — device models are QEMU's; alternatives (e.g. kvm-unit) can be added |
| **Graphics Engine** | M1: stdvga + QMP screendump → RGBA; M4: virtio-gpu + Adreno GL/Vulkan zero-copy | yes — frame_sink is the stable seam |
| **Storage Engine** | raw/qcow2 images, ISO attach, snapshots (qcow2 internal) | yes — QEMU block layer now; libvirt-like layer later |
| **Poco Integration** | thermal listener (auto-pause at SEVERE+), CPU affinity, RAM ceiling | native/x64vm/platform + app — device-specific by design |
| **x64vm glue** | config validation, QMP session, process supervision, frames | our code — this is the control plane we own |
| **Android App** | lifecycle UI, input capture, monitoring, SAF ISO picking (M2) | our code |

## Control & data planes

- **Control**: Kotlin → JNI → `VmRuntime` → QMP over `AF_UNIX`
  (`qmp.sock` in app-private dir). Commands: `stop`/`cont` (pause/resume),
  `quit`, `query-status` (heartbeat), `screendump` (frames).
- **Data (display, M1)**: `screendump` → binary PPM → `frame_sink` → RGBA
  `byte[]` → Kotlin `FrameCallback` → `Bitmap` → `SurfaceView`.
  This is deliberately simple and correct; M4 swaps the producer for
  virtio-gpu without touching consumers.
- **Data (future input)**: QMP `input-send-event` (M2) → later virtio-tablet.

## Process model

One QEMU process per VM, `fork`+`execv`, `PR_SET_PDEATHSIG=SIGKILL`,
stdio → /dev/null, `-display none`, QMP socket per-VM. The glue library is
`libx64vm.so`; qemu is packaged as `libqemu-system-x86_64.so` (jniLibs trick,
`chmod +x` before exec) so it ships inside the APK with correct install
paths.

## Safety limits (Poco X3 Pro)

| Resource | Limit | Enforced by |
|---|---|---|
| Guest RAM | 512 MB – 6144 MB (default 1024) | `VmConfig::validate()` |
| vCPUs | 1 – 6 (default 2) | `VmConfig::validate()` |
| Frame capture | 0–30 fps (default 4) | `VmConfig::validate()` |
| Thermal | auto-pause guest at `THERMAL_STATUS_SEVERE` (3)+ | `VmRuntime` thermal guard |
| CPU affinity | TCG workers pinned Gold→Silver order | `platform::preferred_tcg_cores` |
| Storage | app-private only (M1); SAF for ISO (M2) | app layer |

## Milestone mapping

- **M1 (this scaffold)**: native build of QEMU for aarch64-android, UEFI
  boot proof (host T-H3), glue library, minimal app, thermal/status plumbing.
- **M2**: bootable disk + Windows ISO install path, input, display polish.
- **M3**: config surfaces (RAM/CPU/thermal presets), snapshot UX, perf.
- **M4**: Adreno-accelerated display path, DBT investigation, Windows
  driver-level bring-up, Poco-specific perf/thermal tuning.
