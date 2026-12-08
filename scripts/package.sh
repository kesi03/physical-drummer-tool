#!/bin/sh
# package.sh - build installable packages for Linux (.deb + .tar.gz)
# and macOS (.pkg + .zip) from the staged plugin bundles in --dist.
#
# Usage: scripts/package.sh --os linux|macos [--dist build/dist] [--out out] [--version 1.0.0]
set -eu

OS=""
DIST="build/dist"
OUT="out"
VERSION="1.0.0"

while [ $# -gt 0 ]; do
  case "$1" in
    --os) OS="$2"; shift 2 ;;
    --dist) DIST="$2"; shift 2 ;;
    --out) OUT="$2"; shift 2 ;;
    --version) VERSION="$2"; shift 2 ;;
    *) echo "unknown argument: $1" >&2; exit 1 ;;
  esac
done

mkdir -p "$OUT"
ROOT="$(pwd)"

if [ "$OS" = "linux" ]; then
  STAGE="$OUT/deb-root"
  rm -rf "$STAGE"
  mkdir -p "$STAGE/usr/lib/vst3" "$STAGE/usr/lib/clap" "$STAGE/usr/share/doc/physical-drummer/presets" "$STAGE/DEBIAN"
  cp -R "$DIST/PhysicalDrummer.vst3" "$STAGE/usr/lib/vst3/"
  cp "$DIST/PhysicalDrummer.clap" "$STAGE/usr/lib/clap/"
  cp README.md LICENSE "$STAGE/usr/share/doc/physical-drummer/"
  cp presets/*.pd "$STAGE/usr/share/doc/physical-drummer/presets/" 2>/dev/null || true

  cat > "$STAGE/DEBIAN/control" <<EOF
Package: physical-drummer
Version: $VERSION-1
Section: sound
Priority: optional
Architecture: amd64
Maintainer: Kester Simm
Depends: libx11-6
Description: Physical Drummer (CLAP + VST3)
 Physical-modelling drum and percussion workstation for CLAP and VST3
 hosts. Patches (.pd, JSON or firmware binary) are compatible with the
 VIBE FM Physical Drummer firmware.
EOF

  if command -v dpkg-deb >/dev/null 2>&1; then
    dpkg-deb --build "$STAGE" "$OUT/physical-drummer_${VERSION}_amd64.deb"
    echo "wrote $OUT/physical-drummer_${VERSION}_amd64.deb"
  else
    echo "dpkg-deb not found - skipping .deb" >&2
  fi

  tar -czf "$OUT/physical-drummer-$VERSION-linux-x86_64.tar.gz" \
      -C "$STAGE" usr/lib/vst3 usr/lib/clap usr/share/doc
  echo "wrote $OUT/physical-drummer-$VERSION-linux-x86_64.tar.gz"

elif [ "$OS" = "macos" ]; then
  STAGE="$OUT/pkg-root"
  rm -rf "$STAGE"
  mkdir -p "$STAGE/Library/Audio/Plug-Ins/VST3" "$STAGE/Library/Audio/Plug-Ins/CLAP"
  cp -R "$DIST/Physical Drummer.vst3" "$STAGE/Library/Audio/Plug-Ins/VST3/"
  cp -R "$DIST/Physical Drummer.clap" "$STAGE/Library/Audio/Plug-Ins/CLAP/"

  if command -v pkgbuild >/dev/null 2>&1; then
    pkgbuild --root "$STAGE" --identifier org.fmvibe.physical-drummer \
             --version "$VERSION" --install-location / \
             "$OUT/Physical-Drummer-$VERSION.pkg"
    echo "wrote $OUT/Physical-Drummer-$VERSION.pkg"
  else
    echo "pkgbuild not found - skipping .pkg" >&2
  fi

  ( cd "$DIST" && zip -r "$ROOT/$OUT/PhysicalDrummer-$VERSION-macos.zip" \
      "Physical Drummer.vst3" "Physical Drummer.clap" >/dev/null )
  echo "wrote $OUT/PhysicalDrummer-$VERSION-macos.zip"

else
  echo "package.sh: --os must be linux or macos (use package.ps1 on Windows)" >&2
  exit 1
fi
