#!/usr/bin/env bash
# Host (x86_64) dependency stack for the verification build of QEMU.
# Skips any component already installed into .deps/prefix.
. "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
ensure_venv
mkdir -p "$PREFIX_HOST"
export PATH="$PREFIX_HOST/bin:$PATH"
export PKG_CONFIG_PATH="$PREFIX_HOST/lib/pkgconfig:$PREFIX_HOST/lib/x86_64-linux-gnu/pkgconfig"
export LD_LIBRARY_PATH="$PREFIX_HOST/lib/x86_64-linux-gnu:$PREFIX_HOST/lib:${LD_LIBRARY_PATH:-}"

have_pc() { PKG_CONFIG_PATH="$PREFIX_HOST/lib/pkgconfig:$PREFIX_HOST/lib/x86_64-linux-gnu/pkgconfig" \
            pkg-config --exists "$1" 2>/dev/null; }

if have_pc glib-2.0 && have_pc pixman-1 && have_pc zlib && have_pc libpcre2-8; then
  ok "host deps already built (glib $(pkg-config --modversion glib-2.0), pixman $(pkg-config --modversion pixman-1))"
  exit 0
fi

if ! command -v pkg-config >/dev/null 2>&1; then
  log "pkgconf"
  # Debian: keep /usr paths in .pc (stripped -I/-L was a real bug there);
  # Termux/other: use pkgconf's $PREFIX-aware defaults instead.
  PKGCONF_SYS=()
  if [ -d /usr/include ]; then
    _libdir="/usr/lib/$(uname -m)-linux-gnu"
    [ -d "$_libdir" ] || _libdir=/usr/lib
    PKGCONF_SYS=(-Dwith-system-includedir=/usr/include -Dwith-system-libdir="$_libdir")
  fi
  meson setup "$SRC/pkgconf-build" "$SRC/pkgconf" --prefix="$PREFIX_HOST" --buildtype=release \
      "${PKGCONF_SYS[@]}" >/dev/null
  ninja -C "$SRC/pkgconf-build" >/dev/null && ninja -C "$SRC/pkgconf-build" install >/dev/null
  ln -sf pkgconf "$PREFIX_HOST/bin/pkg-config"
  ok "pkgconf installed"
fi

log "zlib"
( cd "$SRC/zlib" && make -s distclean >/dev/null 2>&1 || true
  ./configure --prefix="$PREFIX_HOST" >/dev/null
  make -j"$(nproc)" >/dev/null && make install >/dev/null ); ok "zlib"

log "pcre2"
cmake -S "$SRC/pcre2" -B "$SRC/pcre2/build" -G Ninja \
  -DCMAKE_INSTALL_PREFIX="$PREFIX_HOST" -DCMAKE_BUILD_TYPE=Release \
  -DPCRE2_BUILD_TESTS=OFF -DPCRE2_BUILD_PCRE2GREP=OFF >/dev/null
ninja -C "$SRC/pcre2/build" >/dev/null && ninja -C "$SRC/pcre2/build" install >/dev/null
ok "pcre2"

log "glib (with staged gvdb + libffi subprojects)"
rm -rf "$SRC/glib-build"
meson setup "$SRC/glib-build" "$SRC/glib" --prefix="$PREFIX_HOST" --buildtype=release \
  -Dtests=false -Dnls=disabled -Dselinux=disabled -Dxattr=false -Dlibmount=disabled \
  -Dman=false -Dgtk_doc=false -Dsysprof=disabled -Dmultiarch=false >/dev/null
ninja -C "$SRC/glib-build" >/dev/null && ninja -C "$SRC/glib-build" install >/dev/null
ok "glib $(pkg-config --modversion glib-2.0)"

log "pixman"
meson setup "$SRC/pixman-build" "$SRC/pixman" --prefix="$PREFIX_HOST" --buildtype=release \
  -Dtests=disabled -Ddemos=disabled -Dgtk=disabled -Dlibpng=disabled >/dev/null
ninja -C "$SRC/pixman-build" >/dev/null && ninja -C "$SRC/pixman-build" install >/dev/null
ok "pixman $(pkg-config --modversion pixman-1)"
log "host dependency stack ready"
