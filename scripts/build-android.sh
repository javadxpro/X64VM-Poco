#!/usr/bin/env bash
# Full Android ARM64 build (FIRST_REPORT §5.3): aarch64-linux-android
# qemu-system-x86_64 + qemu-img. Output: .deps/src/qemu/build-arm64/
. "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
ensure_venv
PB="$(ndk_clang_dir)"
[ -x "$PB/bin/aarch64-linux-android30-clang" ] || die "NDK missing — run scripts/fetch-sources.sh first"
CCW="$PB/bin/aarch64-linux-android30-clang"

log "[1/3] sources + patches"
"$X64VM_ROOT/scripts/fetch-sources.sh"

log "[2/3] aarch64-android dependencies"
"$X64VM_ROOT/scripts/build-deps-android.sh"

log "[3/3] QEMU configure + build (cross)"
use_arm64_prefix
export AR="$PB/bin/llvm-ar" RANLIB="$PB/bin/llvm-ranlib" OBJCOPY="$PB/bin/llvm-objcopy"
export STRIP="$PB/bin/llvm-strip" NM="$PB/bin/llvm-nm" READELF="$PB/bin/llvm-readelf"
export LD="$PB/bin/ld.lld" AS="$PB/bin/clang"
cd "$SRC/qemu"
if [ ! -f build-arm64/build.ninja ]; then
  mkdir -p build-arm64
  cd build-arm64
  ../configure --cross-prefix= --prefix="$PREFIX_ARM64" \
    --target-list=x86_64-softmmu \
    --cc="$CCW" --cxx="$PB/bin/aarch64-linux-android30-clang++" --host-cc=gcc \
    --disable-docs --disable-werror --disable-gtk --disable-sdl --disable-vnc \
    --disable-opengl --disable-gnutls --disable-nettle --disable-gcrypt \
    --disable-libssh --disable-curl --disable-capstone --disable-slirp \
    --disable-kvm --disable-xen --disable-guest-agent --disable-user \
    --disable-spice --disable-virglrenderer --disable-usb-redir --disable-vte \
    --disable-curses --disable-pipewire --disable-numa --disable-tpm \
    --disable-seccomp --disable-libudev --disable-replication --disable-attr \
    -Dvhost_user=disabled -Dvhost_kernel=disabled \
    -Dvhost_net=disabled -Dvhost_vdpa=disabled
  cd "$SRC/qemu"
fi
ninja -C build-arm64
B=build-arm64/qemu-system-x86_64
# (no pipes: pipefail + grep -q can trip on SIGPIPE from readelf)
HDR=$("$PB/bin/llvm-readelf" -h "$B")
case "$HDR" in *AArch64*) ;; *) die "not an AArch64 ELF!";; esac
PHDR=$("$PB/bin/llvm-readelf" -l "$B")
case "$PHDR" in *linker64*) ;; *) die "wrong interpreter!";; esac
ok "qemu-system-x86_64: $(stat -c%s "$B") bytes, AArch64, /system/bin/linker64"
log "android build ready: $SRC/qemu/$B"
