#!/usr/bin/env bash
# Collect DgmlService together with ALL its (transitive) shared-library dependencies
# into a single self-contained, relocatable directory. Every binary gets rpath=$ORIGIN,
# so the bundle runs from any location without MeshLib/MeshInspector installed.
#
# Only the base libraries present on every Linux target (glibc + dynamic loader) are left
# out, so the bundle stays portable across x86-64 Linux with glibc >= the build host's
# (built on ubuntu-24.04 => runs on Ubuntu 24.04+ and equivalents).
#
# Usage: scripts/bundle_linux.sh <build-bin-dir> <out-dir>
# Requires: patchelf.

set -euo pipefail

BIN_DIR="${1:?usage: bundle_linux.sh <build-bin-dir> <out-dir>}"
OUT_DIR="${2:?usage: bundle_linux.sh <build-bin-dir> <out-dir>}"

command -v patchelf >/dev/null || { echo "patchelf is required" >&2; exit 1; }

# libraries guaranteed by the target system — never bundle these
is_core() {
  case "$1" in
    ld-linux*|libc.so.*|libm.so.*|libdl.so.*|libpthread.so.*|librt.so.*|\
libresolv.so.*|linux-vdso.so.*)
      return 0 ;;
    *) return 1 ;;
  esac
}

rm -rf "$OUT_DIR"
mkdir -p "$OUT_DIR"

# seed with the executable and our own libraries
cp "$BIN_DIR/DgmlService" "$OUT_DIR/"
for so in "$BIN_DIR"/*.so; do
  [ -e "$so" ] && cp -a "$so" "$OUT_DIR/"
done

# resolve the full dependency closure via ldd (run on this host, where all libs exist)
changed=1
while [ "$changed" = 1 ]; do
  changed=0
  for f in "$OUT_DIR"/*; do
    while read -r name arrow path _; do
      [ "$arrow" = "=>" ] || continue
      [ -e "$path" ] || continue
      is_core "$name" && continue
      if [ ! -e "$OUT_DIR/$name" ]; then
        cp -L "$path" "$OUT_DIR/$name"
        changed=1
      fi
    done < <(ldd "$f" 2>/dev/null || true)
  done
done

# make the whole bundle relocatable: each binary finds its siblings next to itself
for f in "$OUT_DIR"/*; do
  patchelf --set-rpath '$ORIGIN' "$f" 2>/dev/null || true
done

echo "Bundle ready: $OUT_DIR"
echo "  $(ls "$OUT_DIR" | wc -l) files, $(du -sh "$OUT_DIR" | cut -f1) total"
