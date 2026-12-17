#!/data/data/com.termux/files/usr/bin/bash
# X64VM-Poco — Termux one-shot bootstrap (run INSIDE the Termux app).
# Installs build dependencies, then runs the verification pipeline on-device:
#   fetch → native build → T-H2/T-H3 boot tests → M2 integration test
# Everything runs on the phone's ARM64 CPU (Snapdragon 860).
set -euo pipefail

say() { printf '\n\033[1;34m==>\033[0m %s\n' "$*"; }
ok()  { printf '\033[1;32m  ✓\033[0m %s\n' "$*"; }
die() { printf '\033[1;31mERROR:\033[0m %s\n' "$*" >&2; exit 1; }

# repo location: use $X64VM_ROOT if set, else look for the clone
ROOT="${X64VM_ROOT:-$HOME/X64VM-Poco}"
[ -f "$ROOT/scripts/lib.sh" ] || die "repo not found at $ROOT (set X64VM_ROOT)"
cd "$ROOT"

say "[1/6] Termux packages"
pkg update -y
pkg install -y git python clang cmake ninja make pkg-config patch coreutils
for t in git python clang cmake ninja make pkg-config patch timeout; do
  command -v "$t" >/dev/null || die "missing tool after pkg install: $t"
done
ok "toolchain ready ($(clang --version | head -1))"

say "[2/6] sources + Android patches"
./scripts/fetch-sources.sh          # NDK not needed on-device (FETCH_SKIP_NDK not set
                                    # here only because NDK host tools are x86_64; the
                                    # fetch is harmless but we skip it to save 2.7 GB)
ok "sources ready"

say "[3/6] native QEMU build (aarch64-Termux flavor)"
./scripts/build-native.sh

say "[4/6] boot tests T-H2 (SeaBIOS) + T-H3 (OVMF → UEFI Shell)"
./scripts/run-uefi-test.sh

say "[5/6] M2 integration test (qcow2 + ISO + QMP input + frames)"
./scripts/run-m2-test.sh

say "[6/6] summary"
echo "All on-device tests passed."
echo "  • QEMU:   .deps/src/qemu/build/qemu-system-x86_64"
echo "  • Evidence logs: .deps/evidence/"
echo ""
echo "Next (optional, root): see docs/termux-dev.md — run the NDK-built"
echo "app binary directly, thermal/affinity controls, then APK via CI."
