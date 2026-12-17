#!/usr/bin/env bash
# M2 host integration test: storage → config → VM lifecycle → QMP → input →
# frames, using the real native code against the real host QEMU build.
. "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
ensure_venv
use_host_prefix

QEMU="$SRC/qemu/build/qemu-system-x86_64"
QIMG="$SRC/qemu/build/qemu-img"
BIOS="$SRC/qemu/build/pc-bios"
[ -x "$QEMU" ] || die "host qemu missing — run scripts/build-native.sh first"
[ -x "$QIMG" ] || die "host qemu-img missing — run scripts/build-native.sh first"
[ -f "$BIOS/edk2-x86_64-code.fd" ] || die "OVMF blobs missing in build/pc-bios"

BIN="$X64VM_ROOT/.deps/m2-test"
WORK="$X64VM_ROOT/.deps/m2-work"
mkdir -p "$BIN" "$WORK"

log "building M2 test binary"
CXX_BIN="${CXX:-}"
if [ -z "$CXX_BIN" ]; then
  CXX_BIN=$(command -v g++ || command -v clang++ || true)
fi
[ -n "$CXX_BIN" ] || die "no C++ compiler found (g++ or clang++)"
"$CXX_BIN" -std=c++17 -O1 -Wall -Wextra -Wno-unused-parameter \
  -I "$X64VM_ROOT/native/x64vm" \
  "$X64VM_ROOT/native/tests/m2_integration_test.cpp" \
  "$X64VM_ROOT/native/x64vm/vm/vm_config.cpp" \
  "$X64VM_ROOT/native/x64vm/vm/vm_runtime.cpp" \
  "$X64VM_ROOT/native/x64vm/vm/qmp_client.cpp" \
  "$X64VM_ROOT/native/x64vm/vm/storage.cpp" \
  "$X64VM_ROOT/native/x64vm/render/frame_sink.cpp" \
  "$X64VM_ROOT/native/x64vm/platform/platform.cpp" \
  -lpthread -o "$BIN/m2_test" || die "test binary failed to build"

log "running M2 integration test"
"$BIN/m2_test" "$QEMU" "$QIMG" "$BIOS" "$WORK"
rc=$?
[ $rc -eq 0 ] && log "M2 TEST PASSED" || die "M2 test failed (rc=$rc)"
