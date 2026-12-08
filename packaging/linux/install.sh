#!/bin/sh
# Physical Drummer - user install script (from the .tar.gz package).
# Usage: ./install.sh [--system|--user] [--uninstall]
#   --system   install to /usr/lib (needs root; default when run via sudo)
#   --user     install to ~/.vst3 + ~/.clap (default)
#   --uninstall  remove the installed files
set -eu

MODE="user"
ACTION="install"
for arg in "$@"; do
  case "$arg" in
    --system) MODE="system" ;;
    --user) MODE="user" ;;
    --uninstall) ACTION="uninstall" ;;
    *) echo "unknown option: $arg" >&2; exit 1 ;;
  esac
done

HERE="$(cd "$(dirname "$0")" && pwd)"

find_bundle() {
  # $1 = directory to search, $2 = glob for the bundle dir/file
  for f in "$1"/$2; do
    [ -e "$f" ] && { printf '%s' "$f"; return 0; }
  done
  return 1
}

if [ "$MODE" = "system" ]; then
  VST3_DIR="/usr/lib/vst3"
  CLAP_DIR="/usr/lib/clap"
  DOC_DIR="/usr/share/doc/physical-drummer"
  SUDO=""
  [ "$(id -u)" != "0" ] && SUDO="sudo"
else
  VST3_DIR="$HOME/.vst3"
  CLAP_DIR="$HOME/.clap"
  DOC_DIR="$HOME/.local/share/doc/physical-drummer"
  SUDO=""
fi

VST3_SRC="$(find_bundle "$HERE" 'PhysicalDrummer.vst3' || find_bundle "$HERE" '*.vst3' || true)"
CLAP_SRC="$(find_bundle "$HERE" 'PhysicalDrummer.clap' || find_bundle "$HERE" '*.clap' || true)"

if [ "$ACTION" = "uninstall" ]; then
  $SUDO rm -rf "$VST3_DIR/PhysicalDrummer.vst3" "$CLAP_DIR/PhysicalDrummer.clap" "$DOC_DIR"
  echo "Removed Physical Drummer from $VST3_DIR and $CLAP_DIR."
  exit 0
fi

[ -n "$VST3_SRC" ] || { echo "PhysicalDrummer.vst3 not found next to install.sh" >&2; exit 1; }
[ -n "$CLAP_SRC" ] || { echo "PhysicalDrummer.clap not found next to install.sh" >&2; exit 1; }

$SUDO mkdir -p "$VST3_DIR" "$CLAP_DIR" "$DOC_DIR/presets"
$SUDO rm -rf "$VST3_DIR/PhysicalDrummer.vst3"
$SUDO cp -R "$VST3_SRC" "$VST3_DIR/"
$SUDO cp "$CLAP_SRC" "$CLAP_DIR/"
for doc in README.md LICENSE NOTICE; do
  [ -f "$HERE/$doc" ] && $SUDO cp "$HERE/$doc" "$DOC_DIR/" || true
done
for p in "$HERE"/presets/*.pd; do
  [ -f "$p" ] && $SUDO cp "$p" "$DOC_DIR/presets/" || true
done

echo "Installed:"
echo "  VST3: $VST3_DIR/PhysicalDrummer.vst3"
echo "  CLAP: $CLAP_DIR/PhysicalDrummer.clap"
echo "Restart your DAW to pick up the new plugin."
