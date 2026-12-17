#!/usr/bin/env bash
# Cross-build the full dependency stack for aarch64-android (FIRST_REPORT §5.2).
# Skips components already present in .deps/prefix-arm64.
. "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
ensure_venv
PB="$(ndk_clang_dir)"
[ -x "$PB/bin/aarch64-linux-android30-clang" ] || die "NDK missing — run scripts/fetch-sources.sh"
CCW="$PB/bin/aarch64-linux-android30-clang"
mkdir -p "$PREFIX_ARM64"
ensure_host_pkgconfig   # meson cross file references $PREFIX_HOST/bin/pkg-config
use_arm64_prefix
export AR="$PB/bin/llvm-ar" RANLIB="$PB/bin/llvm-ranlib" NM="$PB/bin/llvm-nm"

# bionic has no librt: QEMU's find_library('rt') probe needs the file to
# exist in the NDK sysroot (symbols live in libc; the stub is empty).
mkdir -p "$PREFIX_ARM64/lib"
[ -f "$PREFIX_ARM64/lib/librt.a" ] || "$PB/bin/llvm-ar" rcs "$PREFIX_ARM64/lib/librt.a"
for d in "$PB"/sysroot/usr/lib/aarch64-linux-android/*/; do
  cp -f "$PREFIX_ARM64/lib/librt.a" "$d/librt.a" 2>/dev/null || true
done
ok "librt stub in NDK sysroot (bionic keeps those symbols in libc)"

if [ -f "$PREFIX_ARM64/lib/pkgconfig/glib-2.0.pc" ] && \
   [ -f "$PREFIX_ARM64/lib/pkgconfig/pixman-1.pc" ]; then
  ok "android deps already built"
  exit 0
fi

log "zlib (-fPIC: linked into shared GLib)"
( cd "$SRC/zlib" && make -s distclean >/dev/null 2>&1 || true
  CC="$CCW" CHOST=aarch64-linux-android CFLAGS="-fPIC -O2" ./configure --static \
      --prefix="$PREFIX_ARM64" >/dev/null
  make -j"$(nproc)" >/dev/null && make install >/dev/null ); ok "zlib (aarch64-android)"

log "pcre2"
cmake -S "$SRC/pcre2" -B "$SRC/pcre2/build-arm64" -G Ninja \
  -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
  -DCMAKE_C_COMPILER="$CCW" -DCMAKE_INSTALL_PREFIX="$PREFIX_ARM64" \
  -DCMAKE_BUILD_TYPE=Release -DPCRE2_BUILD_TESTS=OFF -DPCRE2_BUILD_PCRE2GREP=OFF >/dev/null
ninja -C "$SRC/pcre2/build-arm64" >/dev/null && ninja -C "$SRC/pcre2/build-arm64" install >/dev/null
ok "pcre2 (aarch64-android)"

CROSS_FILE="$DEPS/cross-android.ini"
cat > "$CROSS_FILE" <<CEOF
[binaries]
c = '$CCW'
ar = '$PB/bin/llvm-ar'
strip = '$PB/bin/llvm-strip'
pkg-config = '$PREFIX_HOST/bin/pkg-config'

[host_machine]
system = 'linux'
cpu_family = 'aarch64'
cpu = 'aarch64'
endian = 'little'
CEOF

log "pixman"
meson setup "$SRC/pixman-build-arm64" "$SRC/pixman" --prefix="$PREFIX_ARM64" \
  --buildtype=release --cross-file "$CROSS_FILE" \
  -Dtests=disabled -Ddemos=disabled -Dgtk=disabled -Dlibpng=disabled \
  -Ddefault_library=static >/dev/null
ninja -C "$SRC/pixman-build-arm64" >/dev/null && ninja -C "$SRC/pixman-build-arm64" install >/dev/null
ok "pixman (aarch64-android)"

log "glib (cross; needs iconv → min API 28; bionic ships iconv from API 28)"
# stage subprojects into the android glib tree too
[ -d "$SRC/glib" ] || die "glib source missing — run fetch-sources.sh"
rm -rf "$SRC/glib-build-arm64"
meson setup "$SRC/glib-build-arm64" "$SRC/glib" --prefix="$PREFIX_ARM64" \
  --buildtype=release --cross-file "$CROSS_FILE" \
  -Dtests=false -Dnls=disabled -Dselinux=disabled -Dxattr=false -Dlibmount=disabled \
  -Dman=false -Dgtk_doc=false -Dsysprof=disabled -Dmultiarch=false \
  -Ddefault_library=static >/dev/null
ninja -C "$SRC/glib-build-arm64" >/dev/null && ninja -C "$SRC/glib-build-arm64" install >/dev/null
ok "glib (aarch64-android)"

log "android dependency stack ready"
