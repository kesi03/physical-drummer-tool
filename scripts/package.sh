#!/bin/sh
# package.sh - build installable packages for Linux (.deb + .tar.gz)
# and macOS (.pkg + .zip) from the staged plugin bundles in --dist.
#
# Usage: scripts/package.sh --os linux|macos [--dist build/dist] [--out out] [--version X]
# Version defaults to the CMake project version (single source of truth);
# --version overrides it (e.g. from a release tag).
set -eu

OS=""
DIST="build/dist"
OUT="out"
VERSION=""

while [ $# -gt 0 ]; do
  case "$1" in
    --os) OS="$2"; shift 2 ;;
    --dist) DIST="$2"; shift 2 ;;
    --out) OUT="$2"; shift 2 ;;
    --version) VERSION="$2"; shift 2 ;;
    *) echo "unknown argument: $1" >&2; exit 1 ;;
  esac
done

# Resolve the version: --version > CMake project() version > 1.0.0.
# (Strip a leading "v" if a tag like v1.2.3 was passed.)
if [ -z "$VERSION" ]; then
  VERSION="$(sed -n 's/.*project(PhysicalDrummer VERSION \([0-9][0-9.]*\).*/\1/p' CMakeLists.txt | head -1)"
fi
VERSION="${VERSION#v}"
[ -n "$VERSION" ] || VERSION="1.0.0"
echo "packaging version $VERSION"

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
Maintainer: Kester Simm <kesi03@icloud.com>
Depends: libx11-6
Description: Physical Drummer (CLAP + VST3)
 Physical-modelling drum and percussion workstation for CLAP and VST3
 hosts. Patches (.pd, JSON or firmware binary) are compatible with the
 VIBE FM Physical Drummer firmware.
Homepage: https://github.com/kesi03/physical-drummer-tool
EOF

  if command -v dpkg-deb >/dev/null 2>&1; then
    dpkg-deb --build --root-owner-group "$STAGE" "$OUT/physical-drummer_${VERSION}_amd64.deb" 2>/dev/null \
      || dpkg-deb --build "$STAGE" "$OUT/physical-drummer_${VERSION}_amd64.deb"
    echo "wrote $OUT/physical-drummer_${VERSION}_amd64.deb"
  else
    echo "dpkg-deb not found - skipping .deb" >&2
  fi

  # RPM via rpmbuild when available (same payload, /usr/lib layout)
  if command -v rpmbuild >/dev/null 2>&1; then
    RPMROOT="$OUT/rpmbuild"
    rm -rf "$RPMROOT"
    mkdir -p "$RPMROOT/BUILD" "$RPMROOT/RPMS" "$RPMROOT/SOURCES" "$RPMROOT/SPECS" "$RPMROOT/SRPMS"
    cat > "$RPMROOT/SPECS/physical-drummer.spec" <<EOF
Name:           physical-drummer
Version:        $VERSION
Release:        1%{?dist}
Summary:        Physical Drummer (CLAP + VST3)
License:        Apache-2.0
URL:            https://github.com/kesi03/physical-drummer-tool
Requires:       libX11.so.6()(64bit)
%description
Physical-modelling drum and percussion workstation for CLAP and VST3
hosts. Patches (.pd, JSON or firmware binary) are compatible with the
VIBE FM Physical Drummer firmware.
%files
/usr/lib/vst3/PhysicalDrummer.vst3
/usr/lib/clap/PhysicalDrummer.clap
/usr/share/doc/physical-drummer/
EOF
    rpmbuild --define "_topdir $RPMROOT" --define "_sourcedir $STAGE" \
             --buildroot "$STAGE" -bb "$RPMROOT/SPECS/physical-drummer.spec" >/dev/null 2>&1 || true
    found_rpm="$(find "$RPMROOT/RPMS" -name '*.rpm' 2>/dev/null | head -1 || true)"
    if [ -n "$found_rpm" ]; then
      cp "$found_rpm" "$OUT/physical-drummer-$VERSION-1.x86_64.rpm"
      echo "wrote $OUT/physical-drummer-$VERSION-1.x86_64.rpm"
    else
      echo "rpmbuild produced no .rpm - skipping" >&2
    fi
  else
    echo "rpmbuild not found - skipping .rpm (install rpm-build to enable)" >&2
  fi

  # Plain tarball with install.sh for manual/user installs
  TARBALL="$OUT/tarball"
  rm -rf "$TARBALL"
  mkdir -p "$TARBALL"
  cp -R "$DIST/PhysicalDrummer.vst3" "$TARBALL/"
  cp "$DIST/PhysicalDrummer.clap" "$TARBALL/"
  cp README.md LICENSE NOTICE "$TARBALL/" 2>/dev/null || true
  mkdir -p "$TARBALL/presets"
  cp presets/*.pd "$TARBALL/presets/" 2>/dev/null || true
  cp packaging/linux/install.sh "$TARBALL/install.sh"
  chmod +x "$TARBALL/install.sh"
  tar -czf "$OUT/physical-drummer-$VERSION-linux-x86_64.tar.gz" -C "$TARBALL" .
  echo "wrote $OUT/physical-drummer-$VERSION-linux-x86_64.tar.gz"

elif [ "$OS" = "macos" ]; then
  STAGE="$OUT/pkg-root"
  rm -rf "$STAGE"
  mkdir -p "$STAGE/Library/Audio/Plug-Ins/VST3" "$STAGE/Library/Audio/Plug-Ins/CLAP"
  cp -R "$DIST/Physical Drummer.vst3" "$STAGE/Library/Audio/Plug-Ins/VST3/"
  cp -R "$DIST/Physical Drummer.clap" "$STAGE/Library/Audio/Plug-Ins/CLAP/"

  if command -v pkgbuild >/dev/null 2>&1 && command -v productbuild >/dev/null 2>&1; then
    # component package (the payload), then a distribution package with
    # welcome/readme/license panels for a professional install experience
    COMP="$OUT/Physical-Drummer-component.pkg"
    pkgbuild --root "$STAGE" --identifier org.fmvibe.physical-drummer \
             --version "$VERSION" --install-location / "$COMP"
    DIST_XML="$(mktemp -d)/distribution.xml"
    sed "s/@VERSION@/$VERSION/g" packaging/macos/distribution.xml.in > "$DIST_XML"
    EFEKT=""
    # background is optional; productbuild tolerates its absence only with --no-background handling,
    # so strip the element when no image is present.
    if [ ! -f packaging/macos/background.png ]; then
      EFEKT="$(dirname "$DIST_XML")/distribution.xml"
      grep -v 'background file=' "$DIST_XML" > "$EFEKT" && mv "$EFEKT" "$DIST_XML"
    fi
    ( cd "$OUT" && productbuild --distribution "$DIST_XML" \
        --package-path "$OUT" \
        --resources "$ROOT/packaging/macos" \
        "$OUT/Physical-Drummer-$VERSION.pkg" ) 2>/dev/null \
      || pkgbuild --root "$STAGE" --identifier org.fmvibe.physical-drummer \
           --version "$VERSION" --install-location / \
           "$OUT/Physical-Drummer-$VERSION.pkg"
    rm -f "$COMP"
    echo "wrote $OUT/Physical-Drummer-$VERSION.pkg"
  elif command -v pkgbuild >/dev/null 2>&1; then
    pkgbuild --root "$STAGE" --identifier org.fmvibe.physical-drummer \
             --version "$VERSION" --install-location / \
             "$OUT/Physical-Drummer-$VERSION.pkg"
    echo "wrote $OUT/Physical-Drummer-$VERSION.pkg (component only; productbuild unavailable)"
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
