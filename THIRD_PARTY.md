# Third-party components

X64VM-Poco is **GPL-2.0-or-later**. This file records every third-party
component, version, origin, and license as established by the First Report
(appendix B/C).

| Component | Version / pin | Source | License |
|---|---|---|---|
| QEMU | v11.1.4 | github.com/qemu/qemu | GPL-2.0-or-later |
| OVMF / EDK II (firmware blobs) | as shipped in QEMU pc-bios | QEMU edk2 submodule | BSD-2-Clause |
| GLib (+gobject/gio) | 2.74.6 | github.com/GNOME/glib | LGPL-2.1-or-later |
| gvdb (glib subproject) | 0854af0 | github.com/GNOME/gvdb | LGPL-2.1-or-later |
| libffi (glib meson-ports) | 3.2.9999 | github.com/PierceLBrooks/libffi_gstreamer_meson | MIT |
| pixman | 0.46.5 | github.com/sailfishos-mirror/pixman | MIT |
| zlib | v1.3.1 | github.com/madler/zlib | Zlib |
| pcre2 | 10.x | github.com/PCRE2Project/pcre2 | BSD-3-Clause |
| pkgconf | 2.x | github.com/pkgconf/pkgconf | MIT |
| dtc (QEMU subproject) | b6910be | github.com/dgibson/dtc | GPL-2.0-or-later / BSD-2-Clause |
| keycodemapdb (QEMU subproject) | f5772a6 | github.com/qemu/keycodemapdb | BSD-3-Clause |
| berkeley-softfloat-3 | b64af41 | github.com/ucb-bar/berkeley-softfloat-3 | BSD-style |
| berkeley-testfloat-3 | e7af975 | github.com/nashuiliang/qemu-berkeley-testfloat-3 | BSD-style |
| Android NDK (clang/LLVM, libc++) | r23b | chromium-full-mirror/android_ndk (mirror of dl.google.com) | Apache-2.0 WITH LLVM-exception; NDK itself Apache-2.0 |

Our own patches to QEMU/GLib are in `native/third_party/patches/` and
distributed under this project's license; they do not change the upstream
licenses of those projects.

Runtime note: the shipped APK dynamically links the shared libraries listed
above (pixman/glib/pcre2/zlib are built into the QEMU binary's dependency
set); LGPL components' source remains obtainable from the pinned upstreams.
