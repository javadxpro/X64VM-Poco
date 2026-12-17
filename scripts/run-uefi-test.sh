#!/usr/bin/env bash
# Host verification tests (FIRST_REPORT.md §8.1):
#   T-H2: SeaBIOS boots under TCG (debugcon shows SeaBIOS + TCG CPUID)
#   T-H3: OVMF reaches the UEFI Interactive Shell (golden-log match)
# Requires a native build: scripts/build-native.sh
. "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
ensure_venv
use_host_prefix

QEMU="$SRC/qemu/build/qemu-system-x86_64"
BIOS="$SRC/qemu/build/pc-bios"
[ -x "$QEMU" ] || die "native qemu missing — run scripts/build-native.sh first"
mkdir -p "$EVIDENCE"
FAIL=0

log "T-H2: SeaBIOS under TCG"
rm -f "$EVIDENCE/t-h2_seabios.log"
timeout 25 "$QEMU" -m 128 -display none -monitor none -boot order=c \
  -debugcon "file:$EVIDENCE/t-h2_seabios.log" -global isa-debugcon.iobase=0x402 \
  >/dev/null 2>&1 || true   # killed by timeout: expected
if grep -q "SeaBIOS (version" "$EVIDENCE/t-h2_seabios.log" && \
   grep -q "TCGTCGTCGTCG"    "$EVIDENCE/t-h2_seabios.log"; then
  ok "T-H2 PASS (SeaBIOS + TCG CPUID signature)"
else
  echo "T-H2 FAIL — log:"; head -20 "$EVIDENCE/t-h2_seabios.log" 2>/dev/null; FAIL=1
fi

log "T-H3: OVMF UEFI boot to Shell"
VARS="$EVIDENCE/t-h3_vars.fd"
cp -f "$BIOS/edk2-i386-vars.fd" "$VARS"
rm -f "$EVIDENCE/t-h3_ovmf_serial.log" "$EVIDENCE/t-h3_ovmf_debug.log"
timeout 45 "$QEMU" -machine q35 -m 512 -display none -monitor none -boot order=c \
  -drive if=pflash,format=raw,readonly=on,file="$BIOS/edk2-x86_64-code.fd" \
  -drive if=pflash,format=raw,file="$VARS" -net none \
  -serial "file:$EVIDENCE/t-h3_ovmf_serial.log" \
  -debugcon "file:$EVIDENCE/t-h3_ovmf_debug.log" \
  -global isa-debugcon.iobase=0x402 >/dev/null 2>&1 || true
if grep -q "UEFI Interactive Shell" "$EVIDENCE/t-h3_ovmf_serial.log" && \
   grep -q "EDK II"                 "$EVIDENCE/t-h3_ovmf_serial.log"; then
  ok "T-H3 PASS (UEFI Interactive Shell reached)"
else
  echo "T-H3 FAIL — serial log:"; head -30 "$EVIDENCE/t-h3_ovmf_serial.log" 2>/dev/null; FAIL=1
fi

[ "$FAIL" -eq 0 ] && log "ALL HOST BOOT TESTS PASSED" || die "host boot tests failed"
