#!/usr/bin/env bash
# Fetch every third-party source at its pinned revision (see FIRST_REPORT.md
# Appendix B for the mirror rationale). Idempotent.
. "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
mkdir -p "$SRC"

log "QEMU + build dependencies"
clone_tag https://github.com/qemu/qemu.git            "$SRC/qemu"    v11.1.4
clone_tag https://github.com/GNOME/glib.git           "$SRC/glib"    2.74.6
clone_tag https://github.com/madler/zlib.git          "$SRC/zlib"    v1.3.1
clone_tag https://github.com/PCRE2Project/pcre2.git   "$SRC/pcre2"
clone_tag https://github.com/sailfishos-mirror/pixman.git "$SRC/pixman"
clone_tag https://github.com/pkgconf/pkgconf.git      "$SRC/pkgconf"

log "pinned subprojects (QEMU/GLib wraps that point at blocked hosts)"
clone_rev https://github.com/dgibson/dtc.git \
          "$SRC/qemu/subprojects/dtc" b6910bec11614980a21e46fbccc35934b671bd81
clone_rev https://github.com/qemu/keycodemapdb.git \
          "$SRC/qemu/subprojects/keycodemapdb" f5772a62ec52591ff6870b7e8ef32482371f22c6
clone_rev https://github.com/ucb-bar/berkeley-softfloat-3.git \
          "$SRC/qemu/subprojects/berkeley-softfloat-3" b64af41c3276f97f0e181920400ee056b9c88037
clone_rev https://github.com/nashuiliang/qemu-berkeley-testfloat-3.git \
          "$SRC/qemu/subprojects/berkeley-testfloat-3" e7af9751d9f9fd3b47911f51a5cfd08af256a9ab
# QEMU adds meson files to the FP libs via subprojects/packagefiles/ overlays
cp -r "$SRC/qemu/subprojects/packagefiles/berkeley-softfloat-3/." \
      "$SRC/qemu/subprojects/berkeley-softfloat-3/" 2>/dev/null || true
cp -r "$SRC/qemu/subprojects/packagefiles/berkeley-testfloat-3/." \
      "$SRC/qemu/subprojects/berkeley-testfloat-3/" 2>/dev/null || true
rm -rf "$SRC/qemu/subprojects/dtc/.git" \
       "$SRC/qemu/subprojects/keycodemapdb/.git" \
       "$SRC/qemu/subprojects/berkeley-softfloat-3/.git" \
       "$SRC/qemu/subprojects/berkeley-testfloat-3/.git"

# GLib subprojects: wraps point at gitlab/wrapdb (blocked); stage GitHub copies
stage_glib_subprojects() { # <glib-dir>
  local g=$1
  mkdir -p "$g/subprojects"
  if [ ! -f "$g/subprojects/gvdb/meson.build" ]; then
    rm -rf "$g/subprojects/gvdb"
    git clone --quiet https://github.com/GNOME/gvdb.git "$g/subprojects/gvdb"
    git -C "$g/subprojects/gvdb" checkout -q 0854af0fdb6d527a8d1999835ac2c5059976c210
    rm -rf "$g/subprojects/gvdb/.git"
    ok "glib subproject gvdb @ 0854af0"
  fi
  if [ ! -f "$g/subprojects/libffi/meson.build" ]; then
    rm -rf "$g/subprojects/libffi"
    # same source as GLib's libffi.wrap (gstreamer meson-ports), via GitHub
    git clone --quiet https://github.com/PierceLBrooks/libffi_gstreamer_meson.git \
      "$g/subprojects/libffi"
    rm -rf "$g/subprojects/libffi/.git"
    ok "glib subproject libffi (meson-ports)"
  fi
}
stage_glib_subprojects "$SRC/glib"

if [ "${FETCH_SKIP_NDK:-0}" = "1" ]; then
  ok "NDK fetch skipped (FETCH_SKIP_NDK=1)"
else
log "Android NDK"
if [ -d "$NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64" ]; then
  ok "NDK present: $NDK_DIR"
elif [ -n "${ANDROID_NDK_HOME:-}" ]; then
  ok "using ANDROID_NDK_HOME=$ANDROID_NDK_HOME"
else
  # Official: https://dl.google.com/android/repository/android-ndk-r27c-linux.zip
  # (blocked in the audit sandbox; override with NDK_URL=... for production)
  NDK_URL="${NDK_URL:-https://github.com/chromium-full-mirror/android_ndk.git}"
  log "fetching NDK from $NDK_URL"
  rm -rf "$NDK_DIR"
  if [[ "$NDK_URL" == *.git ]]; then
    git clone --quiet --depth 1 "$NDK_URL" "$NDK_DIR"
  else
    mkdir -p "$NDK_DIR" && curl -L "$NDK_URL" -o /tmp/ndk.zip
    unzip -q /tmp/ndk.zip -d "$DEPS" && rm -f /tmp/ndk.zip
  fi
  ok "NDK ready ($(du -sh "$NDK_DIR" | cut -f1))"
fi
fi  # FETCH_SKIP_NDK

log "applying Android portability patches"
"$X64VM_ROOT/scripts/apply-patches.sh"
log "fetch complete"
