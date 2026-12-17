#!/usr/bin/env bash
# Common environment for X64VM-Poco build scripts.
set -euo pipefail

X64VM_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEPS="$X64VM_ROOT/.deps"
SRC="$DEPS/src"
PREFIX_HOST="$DEPS/prefix"
PREFIX_ARM64="$DEPS/prefix-arm64"
NDK_DIR="${ANDROID_NDK_HOME:-$DEPS/android-ndk}"
EVIDENCE="$DEPS/evidence"
VENV="$X64VM_ROOT/.venv"

log()  { printf '\033[1;34m==>\033[0m %s\n' "$*"; }
ok()   { printf '\033[1;32m  ✓\033[0m %s\n' "$*"; }
die()  { printf '\033[1;31mERROR:\033[0m %s\n' "$*" >&2; exit 1; }

ensure_venv() {
  # System tools first (Termux `pkg install cmake ninja make` etc.); only
  # bootstrap a venv when the host has none (CI/Debian sandbox).
  if command -v cmake >/dev/null 2>&1 && command -v ninja >/dev/null 2>&1 \
     && command -v meson >/dev/null 2>&1; then
    return 0
  fi
  if [ ! -x "$VENV/bin/cmake" ] || [ ! -x "$VENV/bin/ninja" ] || [ ! -x "$VENV/bin/meson" ]; then
    log "bootstrapping Python venv (cmake/ninja/meson)"
    python3 -m venv "$VENV"
    "$VENV/bin/pip" install --quiet cmake ninja meson
  fi
  export PATH="$VENV/bin:$PATH"
}

# Host pkg-config + libs (only when the caller asked for the host env)
use_host_prefix() {
  export PATH="$PREFIX_HOST/bin:$PATH"
  export PKG_CONFIG_PATH="$PREFIX_HOST/lib/pkgconfig:$PREFIX_HOST/lib/x86_64-linux-gnu/pkgconfig:${PKG_CONFIG_PATH:-}"
  export LD_LIBRARY_PATH="$PREFIX_HOST/lib/x86_64-linux-gnu:$PREFIX_HOST/lib:${LD_LIBRARY_PATH:-}"
}

# Cross deps for aarch64-android: only these .pc files may be visible
use_arm64_prefix() {
  export PATH="$PREFIX_HOST/bin:$PATH"   # host pkg-config binary
  export PKG_CONFIG_LIBDIR="$PREFIX_ARM64/lib/pkgconfig:$PREFIX_ARM64/lib/aarch64-linux-android/pkgconfig"
  unset PKG_CONFIG_PATH || true
  export LD_LIBRARY_PATH="$PREFIX_HOST/lib/x86_64-linux-gnu:$PREFIX_HOST/lib:${LD_LIBRARY_PATH:-}"
}

ndk_clang_dir() { echo "$NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64"; }

# clone helpers ------------------------------------------------------------
clone_tag() { # <url> <dest> [tag]
  local url=$1 dest=$2 tag=${3:-}
  if [ -d "$dest/.git" ]; then ok "$(basename "$dest") (cached)"; return; fi
  rm -rf "$dest"
  if [ -n "$tag" ]; then
    git clone --quiet --depth 1 --branch "$tag" "$url" "$dest"
  else
    git clone --quiet --depth 1 "$url" "$dest"
  fi
  ok "cloned $(basename "$dest")${tag:+ @ $tag}"
}

clone_rev() { # <url> <dest> <rev>  (full history: pinned SHA must exist)
  local url=$1 dest=$2 rev=$3
  if [ -d "$dest/.git" ] && git -C "$dest" cat-file -t "$rev" >/dev/null 2>&1; then
    git -C "$dest" checkout -q "$rev"; ok "$(basename "$dest") @ $rev (cached)"; return
  fi
  rm -rf "$dest"
  git clone --quiet "$url" "$dest"
  git -C "$dest" checkout -q "$rev"
  ok "cloned $(basename "$dest") @ $rev"
}
