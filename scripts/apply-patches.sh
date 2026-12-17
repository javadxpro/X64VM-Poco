#!/usr/bin/env bash
# Apply the Android portability patch series. Idempotent: re-running is a
# no-op for already-patched trees. Uses patch -N so already-applied hunks
# fail cleanly instead of triggering reversed-patch auto-handling.
. "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
PATCHES="$X64VM_ROOT/native/third_party/patches"

apply_series() { # <target-dir> <patch-dir>
  local dir=$1 pdir=$2 p base
  # require a real source tree (guards against empty leftover dirs)
  if [ ! -d "$dir" ] || [ -z "$(ls -A "$dir" 2>/dev/null)" ]; then
    ok "skip $(basename "$dir") (not fetched)"
    return 0
  fi
  for p in "$pdir"/*.patch; do
    [ -e "$p" ] || continue
    base=$(basename "$p")
    # NOTE: use -i FILE (never stdin, never positional file args): stdin is
    # reserved so patch can never consume prompt answers from the patch
    # stream, and positional patchfile args are broken in some patch builds.
    if patch -d "$dir" -p1 -N -s -i "$p" --dry-run >/dev/null 2>&1; then
      patch -d "$dir" -p1 -N -s -i "$p"
      ok "$(basename "$dir"): applied $base"
    elif patch -d "$dir" -p1 -R -s -i "$p" --dry-run >/dev/null 2>&1; then
      ok "$(basename "$dir"): $base already applied"
    else
      die "$(basename "$dir"): $base does not apply cleanly"
    fi
  done
}

apply_series "$SRC/qemu"  "$PATCHES/qemu"
apply_series "$SRC/glib"  "$PATCHES/glib"
