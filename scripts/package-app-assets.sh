#!/usr/bin/env bash
# Copy the OVMF firmware blobs (from the native QEMU build) into the app's
# assets so the APK ships a working x86-64 UEFI firmware.
. "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
BIOS="$SRC/qemu/build/pc-bios"
DEST="$X64VM_ROOT/app/src/main/assets/firmware"
[ -f "$BIOS/edk2-x86_64-code.fd" ] || die "native build missing — run scripts/build-native.sh first"
mkdir -p "$DEST"
cp -f "$BIOS/edk2-x86_64-code.fd" "$DEST/edk2-x86_64-code.fd"
cp -f "$BIOS/edk2-i386-vars.fd"   "$DEST/edk2-i386-vars.fd"
ok "firmware assets: $(du -h "$DEST"/*.fd | awk '{print $2}' | tr '\n' ' ')"
