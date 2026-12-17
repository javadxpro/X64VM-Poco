#!/usr/bin/env bash
# Copy the OVMF firmware blobs (from the native QEMU build) into the app's
# assets so the APK ships a working x86-64 UEFI firmware.
. "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
# OVMF blobs are unpacked into whichever build tree exists (CI android job
# only builds build-arm64/; dev machines may have only build/).
BIOS=""
for d in "$SRC/qemu/build/pc-bios" "$SRC/qemu/build-arm64/pc-bios"; do
  if [ -f "$d/edk2-x86_64-code.fd" ]; then BIOS="$d"; break; fi
done
DEST="$X64VM_ROOT/app/src/main/assets/firmware"
[ -n "$BIOS" ] || die "OVMF blobs missing — run build-native.sh or build-android.sh first"
mkdir -p "$DEST"
cp -f "$BIOS/edk2-x86_64-code.fd" "$DEST/edk2-x86_64-code.fd"
cp -f "$BIOS/edk2-i386-vars.fd"   "$DEST/edk2-i386-vars.fd"
# QEMU option ROMs required at machine init by -vga std + pc/q35. The Android
# build has no compiled-in datadir, so these must ship in assets/firmware and
# be passed via -L (see vm_config.cpp); without them qemu exits code 1 with
# "failed to find romfile".
for rom in vgabios-stdvga.bin kvmvapic.bin; do
  # Static ROMs live in the source pc-bios/; the build dir only stages
  # generated files (edk2), so fall back to the source tree.
  src=""
  for c in "$BIOS/$rom" "$SRC/qemu/pc-bios/$rom"; do
    if [ -f "$c" ]; then src="$c"; break; fi
  done
  [ -n "$src" ] || die "missing rom $rom (looked in $BIOS and $SRC/qemu/pc-bios)"
  cp -f "$src" "$DEST/$rom"
done
ok "firmware assets: $(du -h "$DEST"/* | awk '{print $2}' | tr '\n' ' ')"
