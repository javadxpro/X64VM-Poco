#!/usr/bin/env bash
# Copy the aarch64-android QEMU binaries into the APK's jniLibs as .so files
# (packaging trick: nativeLibraryDir extraction + chmod +x at runtime).
# NOTE: jniLibs binaries are git-ignored — build them fresh per release.
. "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
SRC_ARM64="$SRC/qemu/build-arm64"
DEST="$X64VM_ROOT/app/src/main/jniLibs/arm64-v8a"
[ -x "$SRC_ARM64/qemu-system-x86_64" ] || die "android build missing — run scripts/build-android.sh first"
[ -x "$SRC_ARM64/qemu-img" ] || die "qemu-img missing — run scripts/build-android.sh first"
mkdir -p "$DEST"
cp -f "$SRC_ARM64/qemu-system-x86_64" "$DEST/libqemu-system-x86_64.so"
cp -f "$SRC_ARM64/qemu-img"           "$DEST/libqemu-img.so"
ok "jniLibs: $(du -h "$DEST"/*.so | awk '{print $2" "$1}' | tr '\n' ' ')"
