#!/usr/bin/env bash
# PARTIKL - macOS installer (.pkg). Run from the repo root after a Release build:
#   packaging/macos/build_pkg.sh 1.4.0
# Installs:
#   /Library/Audio/Plug-Ins/VST3/PARTIKL.vst3                               (all users, every host scans here)
#   /Library/Application Support/Soundkiller/PARTIKL/Factory Presets/*.partikl  (shared copy)
#   ~/Documents/Soundkiller/PARTIKL/Presets/{Factory,User}                    (postinstall, for the logged-in user)
set -euo pipefail
VERSION="${1:-dev}"
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="build/PARTIKL_artefacts/Release/VST3/PARTIKL.vst3"
WORK="$(mktemp -d)"
ROOT="$WORK/root"
mkdir -p "$ROOT/Library/Audio/Plug-Ins/VST3" \
         "$ROOT/Library/Application Support/Soundkiller/PARTIKL/Factory Presets" \
         "$WORK/scripts" dist

cp -R "$SRC" "$ROOT/Library/Audio/Plug-Ins/VST3/"
# ad-hoc sign the whole bundle so Apple Silicon loads it (no Developer ID yet)
codesign --force --deep --sign - "$ROOT/Library/Audio/Plug-Ins/VST3/PARTIKL.vst3"

shopt -s nullglob
for f in "$HERE/../presets/factory/"*.partikl; do
  cp "$f" "$ROOT/Library/Application Support/Soundkiller/PARTIKL/Factory Presets/"
done

cp "$HERE/postinstall" "$WORK/scripts/postinstall"
chmod +x "$WORK/scripts/postinstall"

# Without this, macOS Installer may "relocate" the install onto any other PARTIKL.vst3 it finds
# (for example a build folder) instead of the plugin folder.
pkgbuild --analyze --root "$ROOT" "$WORK/component.plist"
n=$(/usr/libexec/PlistBuddy -c "Print" "$WORK/component.plist" | grep -c "RootRelativeBundlePath" || true)
for ((i = 0; i < n; i++)); do
  /usr/libexec/PlistBuddy -c "Set :$i:BundleIsRelocatable false" "$WORK/component.plist"
done

pkgbuild --root "$ROOT" \
         --component-plist "$WORK/component.plist" \
         --scripts "$WORK/scripts" \
         --identifier com.soundkiller.partikl.vst3 \
         --version "$VERSION" \
         --install-location / \
         "$WORK/PARTIKL-vst3.pkg"

productbuild --package "$WORK/PARTIKL-vst3.pkg" \
             --identifier com.soundkiller.partikl \
             --version "$VERSION" \
             "dist/PARTIKL-$VERSION-macOS.pkg"

rm -rf "$WORK"
echo "Built dist/PARTIKL-$VERSION-macOS.pkg"
