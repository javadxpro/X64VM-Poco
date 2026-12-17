# X64VM-Poco — First Report
### Repository audit, feasibility verification, and initial milestone plan

**Date:** 2026-12-17 · **Branch:** `arena/f5702709-x64vm-poco` (from `fc6d727` of `main`)
**Status of this document:** Verified first report. Every claim marked ✅ was executed and
observed in this environment; everything else is explicitly marked as *pending*.

---

## 0. TL;DR — What was actually verified

| # | Claim | Result |
|---|-------|--------|
| 1 | QEMU v11.1.4 (TCG, `x86_64-softmmu`) builds from source in this environment | ✅ Built (native x86-64), `qemu-system-x86_64 --version` → `QEMU emulator version 11.1.4 (v11.1.4)` |
| 2 | Real x86 firmware executes under QEMU TCG | ✅ SeaBIOS `rel-1.17.0` boots; CPUID reports `TCGTCGTCGTCG`; full PCI/e820 init captured |
| 3 | **UEFI boot works** (the first milestone's core test) | ✅ OVMF (EDK II, UEFI v2.70) reached **`UEFI Interactive Shell v2.2` → `Shell>` prompt** under TCG; full PEI/DXE trace captured |
| 4 | Full dependency stack (glib/pixman/zlib/pcre2/libffi/pkgconf) builds in this network-restricted sandbox | ✅ All built from source into a local prefix (mirror table in Appendix B) |
| 5 | Android NDK toolchain obtainable and functional here | ✅ NDK **r23b (23.0.7599858)**, 2.7 GB complete tree (llvm clang 12.0.5 + `android-arm64` sysroot), via GitHub mirror (official `dl.google.com` is blocked in this sandbox) |
| 6 | **QEMU cross-compiles for Android ARM64 with the NDK** | ✅ `qemu-system-x86_64` = **64-bit AArch64 ELF, interpreter `/system/bin/linker64`**, NEEDED: bionic `libc.so` + cross-built glib/pixman; `x86_64` target string present |
| 7 | Android-specific portability issues identified and fixed | ✅ 3 documented patches (Appendix C): bionic `statx` macro collision, missing `shm_open` (→ `memfd_create` shim), ivshmem disabled on Android |

**Nothing in this report is simulated.** Boot logs are in `.deps/evidence/`; both builds
were run to completion in this session.

---

## 1. Repository audit

```
/home/user/X64VM-Poco
├── .git/            (branch arena/f5702709-x64vm-poco, base fc6d727 "Initial commit")
└── README.md        (2 lines: "# X64VM-Poco")
```

* **Working tree:** clean; exactly **one commit**; no source, no build files, no CI, no license.
* **Reusable in-repo components:** none. Everything must be sourced upstream (done — see §4/§5).
* **Artifacts created by this investigation** (scratch, should be git-ignored when scaffolding):
  `.venv/` (pip tooling), `.deps/` (source checkouts, prefixes, NDK, evidence logs).

**Conclusion:** greenfield project. The plan below creates the structure from scratch without
touching existing files (only additive changes; nothing deleted).

---

## 2. Development environment audit (this sandbox)

| Item | Value |
|------|-------|
| OS | Debian 12 (bookworm), x86_64, 2 cores, 3.8 GB RAM, ~20 GB free disk |
| Present initially | gcc 12.2, GNU make 4.3, git 2.39, python3.11 + pip, patch, curl |
| Missing initially | cmake, ninja, meson, pkg-config, autotools, JDK, Gradle, Android SDK/NDK |
| Network policy | **Allowed:** github.com, codeload, api.github.com, registry.npmjs.org, pypi.org, files.pythonhosted.org. **Blocked:** dl.google.com, deb.debian.org, gitlab.*, ftp.gnu.org, wrapdb, GitHub *release assets* CDN |
| Bootstrapped via PyPI | cmake 4.5.1, ninja 1.13.2, meson 1.12.1 (venv), ziglang (fallback, unused) |
| Bootstrapped via GitHub | pkgconf, zlib, pcre2, GLib, pixman, libffi, gvdb, dtc, keycodemapdb, softfloat/testfloat, QEMU, Android NDK mirror |
| sudo | available, but apt is useless (repos blocked) |

**Implication:** the project's build scripts must be able to fetch sources from the mirror
table (Appendix B) — this is already the normal pattern for network-restricted CI.

---

## 3. Proposed project directory structure

```
X64VM-Poco/
├── README.md                     # project overview, build & run instructions
├── LICENSE                       # chosen after license decision (§9, Q3)
├── .gitignore                    # .venv/, .deps/, build/, .gradle/, local.properties
├── docs/
│   ├── architecture.md           # module boundaries, data flow, threading model
│   ├── porting-qemu-android.md   # the patch series + rationale (Appendix C, expanded)
│   ├── performance.md            # TCG tuning, thermal/memory budgets on SD860
│   └── adr/                      # architecture decision records
│       ├── 0001-qemu-tcg-as-core.md
│       ├── 0002-licensing-gplv2.md
│       └── 0003-firmware-ovmf.md
├── native/                       # ===== NDK native core =====
│   ├── CMakeLists.txt            # top level; builds x64vm glue + third_party/qemu
│   ├── x64vm/                    # OUR code (thin, per module)
│   │   ├── jni/x64vm_jni.cpp     # JNI surface: create/start/pause/stop, input, frame feed
│   │   ├── vm/vm_config.{h,cpp}  # validated config → QEMU -options (safe limits)
│   │   ├── vm/vm_runtime.{h,cpp} # QEMU main loop integration, QMP control channel
│   │   ├── render/frame_sink.*   # guest framebuffer → ANativeWindow/SurfaceView (GL/Vulkan)
│   │   ├── input/input_bridge.*  # Android touch/key/mouse → QEMU input events
│   │   └── platform/             # thermal HAL reads, sched affinity, memory pressure
│   └── third_party/
│       └── qemu/                 # pinned QEMU tree (submodule or subtree @ v11.1.4+)
│           └── android-patches/  # our patch series (numbered, documented)
├── firmware/
│   ├── edk2-x86_64-code.fd       # UEFI code (from QEMU blobs or self-built OVMF)
│   ├── edk2-i386-vars.fd         # NVRAM template (per QEMU descriptor 60-edk2-x86_64.json)
│   └── LICENSE.*                 # BSD-2-Clause notices
├── app/                          # ===== Kotlin Android application =====
│   ├── build.gradle.kts
│   └── src/main/
│       ├── AndroidManifest.xml   # foreground service (VM session), minSdk 28
│       ├── java/…/               # ui/ (Compose), vm/ (config + lifecycle holder),
│       │                         #   jni/ (thin Kotlin wrappers), monitor/ (status/stats)
│       └── res/
├── cmake/
│   └── toolchains/android-arm64.cmake   # NDK toolchain file (production path)
├── scripts/
│   ├── fetch-sources.sh          # clones exact pins from Appendix B mirror table
│   ├── build-deps-android.sh     # cross-builds glib/pixman/zlib/pcre2/libffi
│   ├── build-native.sh           # host verification build (CI smoke)
│   ├── build-android.sh          # full NDK build → libx64vm.so + qemu binary
│   └── run-uefi-test.sh          # automated boot tests (§8)
└── tests/
    ├── host/                     # TCG boot tests runnable in CI (no device needed)
    └── android/                  # instrumented tests + adb smoke scripts
```

**Module mapping to the 7 required modules:**

| Required module | Location | Strategy |
|---|---|---|
| 1. CPU Engine | `third_party/qemu/accel/tcg` (upstream) | QEMU TCG = x86-64→ARM64 DBT; kept **separate** from hw/ per requirement |
| 2. Memory Engine | `qemu/softmmu` + `vm/vm_config` (guest RAM size, capping) | upstream, configurable |
| 3. Virtual Hardware | `qemu/hw/*`, `firmware/` (OVMF), our `vm_runtime` | upstream device models + OVMF UEFI |
| 4. Graphics Engine | `native/x64vm/render/` + `input/` | **our code**: display backend → SurfaceView; Adreno investigation (§6) |
| 5. Storage Engine | `qemu/block` (qcow2/raw) + our storage paths | upstream formats; snapshots = qcow2 internal snapshots |
| 6. Poco integration | `native/x64vm/platform/` | thermal, affinity, memory pressure — **our code** |
| 7. Android app | `app/` + `native/x64vm/jni/` | Kotlin + JNI |

Everything replaceable later: QEMU sits behind `vm_runtime`/QMP so device models or even the
core could be swapped (requirement: "keep architecture modular").

---

## 4. QEMU integration feasibility — ✅ VERIFIED

### 4.1 What was evaluated

| Option | Verdict | Notes |
|---|---|---|
| **QEMU TCG** (chosen) | ✅ verified | Only mature x86→ARM64 full-system DBT that boots real UEFI + Windows; active upstream (v11.1.4, 2026) |
| QEMU KVM | ❌ on device | Requires `/dev/kvm` + privileged SELinux domain; stock MIUI kernel/app sandbox does not grant it. TCG only. (KVM *is* usable for host-side CI dev builds.) |
| qemu-android / redroid-style ports | 📖 reference | Confirms Android buildability; we keep our patch series independent and minimal |
| Hand-written DBT | ❌ rejected | Years of work for x86-64 (SSE/AVX, atomics, page tables); violates "don't rewrite mature components" |
| Box86/Box64-style translation | ❌ rejected | User-mode only — cannot boot Windows or UEFI (not a system emulator) |

### 4.2 What was executed (evidence)

1. **Native build (host x86-64):**
   ```
   deps: glib-2.74.6, pixman-0.46.5, zlib-1.3.1, pcre2-10.51~DEV,
         libffi (gstreamer meson-ports), pkgconf-3.0.11, dtc, keycodemapdb,
         berkeley-softfloat/testfloat (pinned revs)
   configure --target-list=x86_64-softmmu [--disable-* for missing optional libs]
   ninja → qemu-system-x86_64 (79 MB), qemu-img, qemu-io
   $ ./qemu-system-x86_64 --version
   QEMU emulator version 11.1.4 (v11.1.4)          ✅
   ```

2. **SeaBIOS TCG boot test** (`-debugcon 0x402`, evidence `seabios_boot_tcg.log`):
   ```
   SeaBIOS (version rel-1.17.0-0-gb52ca86e094d-prebuilt.qemu.org)
   Running on QEMU (i440fx)
   cpuid 0x40000000: eax 40000001, signature 'TCGTCGTCGTCG'   ← TCG executing real x86
   Found QEMU fw_cfg … PCI device probing … 6 PCI devices …    ✅
   ```

3. **UEFI boot test** (OVMF = QEMU's bundled `edk2-x86_64-code.fd` + `edk2-i386-vars.fd`
   pflash pair per `pc-bios/descriptors/60-edk2-x86_64.json`, `-machine q35`, evidence
   `ovmf_uefi_shell_serial.log` / `ovmf_uefi_debugcon.log`):
   ```
   SecCoreStartupWithStack(0xFFFCC000, 0x820000) … PEIMs loaded … BdsDxe:
   loading Boot0001 "EFI Internal Shell" …
   UEFI Interactive Shell v2.2
   EDK II
   UEFI v2.70 (EDK II, 0x00010000)
   Mapping table  BLK0: PciRoot(0x0)/Pci(0x1F,0x2)/Sata(0x2,0xFFFF,0x0)
   Shell>                                              ✅ MILESTONE REACHED
   ```
   This is a **complete SEC→PEI→DXE→BDS→UEFI-SHILL boot of genuine x64 firmware under TCG.**

### 4.3 Licensing requirements (must be decided before any distribution)

| Component | License | Obligation |
|---|---|---|
| QEMU (TCG, devices, our patches on top) | **GPLv2.0-or-later** | Distributing the APK → must ship complete corresponding source of the QEMU-derived parts + license texts; interactive-use notice |
| OVMF / EDK II | BSD-2-Clause | attribution only |
| SeaBIOS | LGPL-2.1 | source offer if modified/distributed |
| GLib / pixman / zlib / pcre2 | LGPL-2.1+/MIT/Zlib/BSD | dynamic-link or comply accordingly (we build them into the .so — LGPL source offer applies) |
| Our glue code (JNI, UI, platform) | *your choice* | can be proprietary **only if** the combined work is distributed in compliance with GPLv2 for the QEMU-derived portion (practical approaches: open-source the whole app, or keep it private/personal-use where no "distribution" occurs) |

This does not block development. It must be decided before Play Store release (§9 Q3).

---

## 5. ARM64 / Android compilation feasibility — ✅ VERIFIED

### 5.1 Toolchain

* **Official NDK download (`dl.google.com`) is blocked in this sandbox.** Substituted with
  GitHub mirror `chromium-full-mirror/android_ndk` (2.7 GB, complete):
  `source.properties → Pkg.Revision = 23.0.7599858` (**NDK r23b**), LLVM **clang 12.0.5**,
  `toolchains/llvm/prebuilt/linux-x86_64`, sysroots `android-arm64` … `android-30`.
* ✅ Hello-world proof: `aarch64-linux-android21-clang` → ELF64 **machine 183 (AArch64)**,
  dynamic interpreter **`/system/bin/linker64`**.
* **For the real project:** use the official NDK (r27+ recommended; r23b proved the concept
  and produced a working build, but clang 12 is old). minSdk must be **≥ 28** because GLib
  needs `iconv` and bionic only ships it from API 28 (verified: symbols appear in
  `libc.so` at API 28, absent at 21/24/26). Poco X3 Pro runs Android 13 → fine.

### 5.2 Full dependency cross-build (all ✅)

| Dep | Method | Result |
|---|---|---|
| zlib 1.3.1 | `./configure --static` + NDK clang, `-fPIC` | `libz.a` (aarch64) |
| pcre2 | CMake cross (`CMAKE_SYSTEM_NAME=Linux`, NDK cc) | `libpcre2-8` (aarch64) |
| pixman 0.46.5 | meson `--cross-file` (aarch64 machine) | `libpixman-1` |
| GLib 2.74.6 | meson cross + staged subprojects (gvdb, libffi) | `libglib/gobject/gio/gmodule-2.0` |
| libffi | gstreamer meson-ports fork (GLib's own wrap source, GitHub copy) | built inside GLib |
| proxy-libintl | GLib wrap fallback resolved | `libintl.so` (bionic lacks `ngettext` integration) |

### 5.3 QEMU for Android ARM64 (✅ the decisive test)

```
configure --cross-prefix= \
  --cc=aarch64-linux-android30-clang --cxx=…clang++ --host-cc=gcc \
  AR/RANLIB/OBJCOPY/STRIP/NM/READELF/LD=llvm-* …
  --target-list=x86_64-softmmu [feature disables: vnc/gtk/slirp/capstone/…]
  -Dvhost_user=disabled -Dvhost_kernel=disabled -Dvhost_net=disabled -Dvhost_vdpa=disabled

ninja → ✅ BUILD COMPLETE
  qemu-system-x86_64   69,136,000 bytes
  ELF64 / Machine: AArch64 / interpreter: /system/bin/linker64
  NEEDED: libpixman-1.so.0 libgio-2.0.so.0 libgobject-2.0.so.0
          libglib-2.0.so.0 libgmodule-2.0.so.0 libm.so libc.so
  string table contains target "x86_64"          ✅
  qemu-img, qemu-io also built                   ✅
```

**Three Android portability patches were required** (full text in Appendix C):
1. **GLib:** bionic defines `st_mtimensec` as a *macro*, false-positing `has_member()` and
   breaking `struct statx` usage → skip `*timensec` member checks on `__ANDROID__`
   (fallback `stx_mtime.tv_nsec` path is correct).
2. **QEMU:** bionic has **no `shm_open`/`shm_unlink`** → real `memfd_create(2)`-based shim
   in `util/oslib-posix.c` (raw syscall → works on all API levels; identical semantics for
   `qemu_shm_alloc`).
3. **QEMU:** `ivshmem` (device + contrib tools) fundamentally needs POSIX shm → disabled on
   Android (`have_ivshmem` guard). Also: empty `librt.a` stub in the NDK sysroot (bionic keeps
   those symbols in libc; `-lrt` is expected by QEMU's probe), and vendored-header conflicts
   avoided by disabling vhost-user/kernel/net (host-offload features, unusable in an app).

All patches are small, documented, and live in `android-patches/` once scaffolding is approved.

---

## 6. Hardware-specific limitations (Poco X3 Pro / Snapdragon 860)

| Area | Reality | Consequence for design |
|---|---|---|
| **CPU** | Kryo 485: 1×3.2 GHz (Gold) + 3×2.42 GHz + 4×1.8 GHz; **no x86 virtualization** (ARM host) | Full TCG emulation; guest ≈ very-low-end PC. Expect **~0.2–0.8 GIPS** single-thread TCG (order-of-magnitude), i.e. Windows setup measured in **hours**, desktop usable but slow. Single-thread matters most → pin TCG vCPU threads to Gold cores |
| **RAM** | 8 GB LPDDR4x, shared with Android 13 + app | Practical guest cap **4–6 GB** (configurable, hard-warn >6). No overcommit; pre-fault cautiously to survive LMK |
| **GPU** | Adreno 640 (Vulkan 1.1 / GLES 3.2) | **No passthrough.** Path: QEMU display → shared buffer → GLES/Vulkan textured blit onto `SurfaceView` (own renderer). `virtio-gpu` + virgl/virglrenderer possible later via host EGL — investigation milestone. QEMU's GTK/SDL/VNC backends are unusable on Android as-is |
| **Storage** | UFS 2.1 (~900 MB/s seq, good random) | QCOW2/raw images in **app-private dir** (`/data/data/…`); avoid SAF/FUSE paths (latency); fsync policy configurable; I/O via QEMU AIO/io_uring (bionic has io_uring syscalls ✓) |
| **Thermals** | Passive cooling, no vapor chamber; SD860 throttles hard under sustained all-core load | Required: **thermal-aware scheduling** — read Android Thermal API, cap `smp` (1–6 configurable), duty-cycle or auto-pause at critical temp, prefer charging-during-VM warning |
| **Kernel / privs** | No `/dev/kvm` for apps (SELinux; stock kernel likely KVM-less anyway) | TCG only — already the plan; no root required anywhere |
| **Battery** | 5160 mAh | Sustained VM = heavy drain; foreground service + charging check |
| **Android 13** | Scoped storage, fg-service types, no raw block devices | Images in app storage; `foregroundServiceType="specialUse"` for VM session; all file access via app-private paths (no permissions needed) |
| **Bionic API quirks** | iconv only ≥ API 28; no POSIX shm; `statx` macro quirks; no `librt` | minSdk 28; patches in Appendix C; must be revalidated on each NDK bump |
| **NDK choice** | Sandbox used r23b (clang 12) successfully | Production: official **r27+**; keep a pin + CI to catch regressions |

---

## 7. First implementation milestone (M1)

> **M1 — "UEFI boots on the Poco":** project scaffold + build system + JNI lifecycle +
> minimal VM (1–4 vCPUs, configurable RAM, OVMF pflash, no disks) running on a real Poco X3
> Pro, firmware reaching the UEFI shell, status visible in the Kotlin UI, lifecycle
> start/stop/pause stable, thermal/memory guards active.

**M1 work items (after your approval):**

1. Scaffold directories per §3, `.gitignore`, `docs/adr/`, license files. *(no commits without permission)*
2. `scripts/fetch-sources.sh` — pins from Appendix B (reproducible offline-capable fetch).
3. `native/` CMake top-level:
   * option `X64VM_BUILD_QEMU=ON` → configures pinned QEMU with the verified flag set,
     applies `android-patches/*.patch` in order;
   * `x64vm` glue lib (JNI + `vm_runtime` + config validation with safe limits).
4. `app/` Gradle/Kotlin skeleton: VM config screen, start/stop/pause, status monitor
   (QMP query loop → fps-ish guest progress, RSS, thermal), minimal display SurfaceView
   (even if M1 renders via simple framebuffer→bitmap; GL path is M4).
5. Firmware assets + licenses into `firmware/`.
6. `scripts/run-uefi-test.sh` implementing §8 tests (host part runs in CI now; device part via adb).
7. Documentation: `architecture.md`, `porting-qemu-android.md` (the patch series), ADRs 0001–0003.

**Explicitly out of M1:** Windows install, disks/ISO, input beyond basics, audio, network,
GPU acceleration, snapshots — these are M2+.

**Exit criteria for M1:** all §8 device tests green on hardware, plus a screen recording of
the UEFI shell in the app UI.

---

## 8. Exact tests to verify the initial boot

### 8.1 Host-proxy tests (executable now, no device) — **ALL EXECUTED ✅ THIS SESSION**

| ID | Test | Command / method | Pass criterion | Status |
|---|---|---|---|---|
| T-H1 | Native build | `scripts/build-native.sh` (configure+ninja) | exit 0; `qemu-system-x86_64 --version` prints `11.1.4` | ✅ PASS |
| T-H2 | TCG executes x86 | run with SeaBIOS, `-debugcon file:log` | log contains `SeaBIOS (version` **and** `signature 'TCGTCGTCGTCG'` | ✅ PASS |
| T-H3 | **UEFI boot** | `-machine q35 -pflash code+vars -serial file:` | serial log contains `UEFI Interactive Shell v2.2` **and** `EDK II` **and** `Shell>` | ✅ PASS |
| T-H4 | Android cross build | `scripts/build-android.sh` | ELF64 AArch64, interpreter `/system/bin/linker64`, `llvm-readelf -d` NEEDED all resolvable, string `x86_64` present | ✅ PASS |
| T-H5 | Regression: rerun T-H1 after every patch bump | CI | as T-H1 | ⏳ (add to CI in M1) |

### 8.2 On-device tests (M1, run via `adb` + in-app)

| ID | Test | Method | Pass criterion |
|---|---|---|---|
| T-D1 | Binary loads on device | `adb push` binaries+`.so`s; `adb shell /data/local/tmp/qemu-system-x86_64 --version` | exit 0; version string printed; **no** `CANNOT LINK` / linker errors |
| T-D2 | Full dep graph resolves | same push, run `qemu-img --help` | exit 0 (exercises glib/pixman/zlib/pcre2/intl on bionic) |
| T-D3 | UEFI boot on device (CLI) | `qemu-system-x86_64 -machine q35 -m 512 -display none -pflash …/edk2-x86_64-code.fd,vars -debugcon file:uefi.log -global isa-debugcon.iobase=0x402` for ≥30 s | `uefi.log` contains `UEFI Interactive Shell v2.2` and `Shell>`; process alive (no SIGSEGV in `logcat`) |
| T-D4 | Same via the app (JNI) | start VM from UI with default config | UI shows status `RUNNING`; frame from firmware appears on SurfaceView within 10 s; `Shell>` reached (log surfaced in UI "firmware log" view) |
| T-D5 | Lifecycle | start → pause → resume → stop ×10 cycles | zero crashes/ANRs; native threads fully joined on stop (no leaked `qemu` threads in `/proc`); memory returns to baseline (PSS delta < 150 MB) |
| T-D6 | Config safety | RAM=6 GB, smp=6 config | enforced caps from `vm_config` (rejects >6 GB / >6 smp with UI error, never passes unsafe values to QEMU) |
| T-D7 | Thermal guard | 30 min idle-VM soak, charger connected | thermal throttling/pause triggers as configured; app logs Thermal API readings; device skin temp policy respected (no critical shutdown) |
| T-D8 | Memory pressure | run VM + 3 background apps | no OOM kill of the app within 10 min; if LMK pressure → app receives trim callback and pauses VM gracefully |
| T-D9 | Clean shutdown | stop during boot | QEMU exits ≤2 s, pflash vars file consistent (reboot still reaches shell), no orphan processes |
| T-D10 | Idempotent install | cold start after force-stop | no stale lock files; firmware vars copy-on-first-run works from clean data |

**Golden log for T-D3/T-D4 (captured this session, `.deps/evidence/ovmf_uefi_shell_serial.log`):**
must contain the exact sequence `BdsDxe: starting Boot0001 "EFI Internal Shell"` →
`UEFI Interactive Shell v2.2` → `UEFI v2.70 (EDK II` → `Shell>`.

---

## 9. Risks & open decisions (need your input)

| # | Question | Options |
|---|---|---|
| Q1 | **Proceed with M1 scaffolding?** (creates dirs/files per §3; no git commits) | **Yes, go / adjust structure first / hold** |
| Q2 | **Git commits:** may I commit scaffolded work to `arena/f5702709-x64vm-poco` as I go? (rules require your explicit permission) | allow commits / no commits, files only |
| Q3 | **Licensing stance** (affects §4.3 before any distribution) | fully open (GPLv2-compatible app) / private use only for now / decide later |
| Q4 | **Firmware source of truth** | ship QEMU's bundled OVMF blobs (fast, verified ✅) / build EDK II from source in CI (reproducible, needs extra deps: BaseTools+openssl+iasl) — can do both |
| Q5 | **QEMU pin strategy** | git submodule @ v11.1.4 / vendored subtree / shallow copy in `third_party/` |

**Top technical risks (honest):**
1. **Performance:** TCG x86-64 on SD860 will be slow for Windows; mitigation is scheduling
   (big cores, thread-per-vCPU), not magic. Windows-install viability should be tested early
   in M2 with a real ISO before investing in UI polish.
2. **Display path:** no drop-in QEMU backend for Android — the `frame_sink` renderer is the
   main *our-code* engineering item (M1 minimal, M4 accelerated).
3. **NDK upgrades:** each NDK/clang bump needs the Appendix C patches revalidated.
4. **QEMU↔Android lifecycle:** QEMU's main loop must be integrated with JNI lifecycle
   (pause = SIGSTOP-style or QMP `stop`; kill/restart semantics) — contained in `vm_runtime`.

---

## Appendix A — Build evidence index

| Artifact | Path |
|---|---|
| SeaBIOS TCG boot log | `.deps/evidence/seabios_boot_tcg.log` |
| OVMF UEFI shell serial log (golden) | `.deps/evidence/ovmf_uefi_shell_serial.log` |
| OVMF full PEI/DXE debugcon trace (108 KB) | `.deps/evidence/ovmf_uefi_debugcon.log` |
| Native configure log | `/tmp/qemu_configure.log` (session) |
| Android build logs | `/tmp/qemu_android_build*.log` (session) |
| Android binary | `.deps/src/qemu/build/qemu-system-x86_64` (AArch64, 69,136,000 B) |
| Cross prefix | `.deps/prefix-arm64/` (zlib, pcre2, pixman, glib, libintl, librt stub) |
| Host prefix | `.deps/prefix/` (pkgconf, zlib, pcre2, glib, pixman, libffi) |
| NDK | `.deps/android-ndk/` (r23b, 2.7 GB) |

## Appendix B — Source mirror table (network-restricted fetches)

| Component | Version / pin | Fetch URL (allowed host) |
|---|---|---|
| QEMU | v11.1.4 | `github.com/qemu/qemu` (tag) |
| GLib | 2.74.6 | `github.com/GNOME/glib` |
| gvdb | rev `0854af0` (GLib's wrap pin) | `github.com/GNOME/gvdb` |
| libffi (meson-ports) | gstreamer fork (GLib's wrap source) | `github.com/PierceLBrooks/libffi_gstreamer_meson` |
| pixman | master | `github.com/sailfishos-mirror/pixman` |
| zlib | v1.3.1 | `github.com/madler/zlib` |
| pcre2 | master | `github.com/PCRE2Project/pcre2` |
| pkgconf | 3.0.11 | `github.com/pkgconf/pkgconf` (meson build) |
| dtc | QEMU wrap pin `b6910be` | `github.com/dgibson/dtc` |
| keycodemapdb | QEMU wrap pin `f5772a6` | `github.com/qemu/keycodemapdb` |
| berkeley-softfloat-3 | QEMU wrap pin `b64af41` | `github.com/ucb-bar/berkeley-softfloat-3` + QEMU `subprojects/packagefiles/` overlay |
| berkeley-testfloat-3 | QEMU wrap pin `e7af975` | `github.com/nashuiliang/qemu-berkeley-testfloat-3` (gitlab qemu-project mirror) |
| Android NDK | r23b (23.0.7599858) | `github.com/chromium-full-mirror/android_ndk` *(production: official dl.google.com)* |
| Python wheels | cmake/ninja/meson | `pypi.org` |

> Upstream wraps normally fetch from gitlab.freedesktop.org / gitlab.com / wrapdb / dl.google.com
> — all blocked here; each substitution above is the *same upstream project or an exact mirror*,
> at the *exact pinned revision* where one exists (testfloat: verified `e7af975` = "Fix
> -Wreturn-type errors in fNNRandom").

## Appendix C — Android portability patches (applied & verified this session)

**C1 — GLib 2.74.6 `meson.build`** (bionic `st_mtimensec` macro false-positive):
```meson
foreach m : struct_members
  # Android/bionic: st_mtimensec/st_atimensec/st_ctimensec are preprocessor
  # macros (st_*im.tv_nsec), so has_member() false-positives and glib then
  # uses them against struct statx, which lacks those members. Skip the
  # macro-only names on Android; the st_*im.tv_nsec checks below cover it.
  if m[1].endswith('timensec') and cc.get_define('__ANDROID__') != ''
    continue
  endif
  …
```

**C2 — QEMU `util/oslib-posix.c`** (no `shm_open` on bionic → `memfd_create`):
```c
#ifdef __ANDROID__
#include <sys/syscall.h>
#include <linux/memfd.h>
static int android_shm_open(const char *name, int oflag, mode_t mode) {
    int fd = (int)syscall(__NR_memfd_create, name,
                          (oflag & O_CLOEXEC) ? MFD_CLOEXEC : 0);
    …
}
static int android_shm_unlink(const char *name) { … return 0; }
#define shm_open(name, oflag, mode) android_shm_open((name), (oflag), (mode))
#define shm_unlink(name) android_shm_unlink((name))
#endif
```

**C3 — QEMU `meson.build`** (ivshmem needs POSIX shm):
```meson
# ivshmem (device + contrib helpers) depends on POSIX shared memory
# (shm_open), which Android/bionic does not provide. Disable it there.
have_ivshmem = config_host_data.get('CONFIG_EVENTFD') and \
    cc.get_define('__ANDROID__') == ''
```

**Toolchain note:** empty `librt.a` stub installed into the NDK sysroot (all API levels) —
bionic has no separate librt; QEMU's `find_library('rt')` probe requires the file to exist.
Zero QEMU source changes needed for this one.
