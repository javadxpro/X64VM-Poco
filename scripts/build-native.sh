#!/usr/bin/env bash
# Verification build: QEMU x86_64-softmmu for the HOST (T-H1).
# Produces .deps/src/qemu/build/qemu-system-x86_64.
. "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
ensure_venv
use_host_prefix

log "[1/3] sources"
"$X64VM_ROOT/scripts/fetch-sources.sh"

log "[2/3] host dependencies"
"$X64VM_ROOT/scripts/build-deps-native.sh"

log "[3/3] QEMU configure + build"
cd "$SRC/qemu"
if [ ! -f build/build.ninja ]; then
  ./configure --prefix="$PREFIX_HOST" \
    --target-list=x86_64-softmmu \
    --disable-docs --disable-werror --disable-gtk --disable-sdl --disable-vnc \
    --disable-opengl --disable-gnutls --disable-nettle --disable-gcrypt \
    --disable-libssh --disable-curl --disable-capstone --disable-slirp \
    --disable-kvm --disable-xen --disable-guest-agent --disable-user \
    --disable-spice --disable-virglrenderer --disable-usb-redir --disable-vte \
    --disable-curses --disable-pipewire --disable-numa --disable-tpm \
    --disable-seccomp --disable-libudev --disable-replication --disable-attr \
    -Dvhost_user=disabled -Dvhost_kernel=disabled \
    -Dvhost_net=disabled -Dvhost_vdpa=disabled
fi
ninja -C build
ok "$(build/qemu-system-x86_64 --version | head -1)"
log "native build ready: $SRC/qemu/build/qemu-system-x86_64"
