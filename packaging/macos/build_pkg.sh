#!/usr/bin/env bash
# PARTIKL - macOS installer (.pkg). Run from the repo root after a Release build:
#   packaging/macos/build_pkg.sh 1.0.0
# Installs:
#   /Library/Audio/Plug-Ins/VST3/PARTIKL.vst3                               (all users, every host scans here)
#   /Library/Application Support/Soundkiller/PARTIKL/Factory Presets/*.partikl  (shared copy)
#   ~/Documents/Soundkiller/PARTIKL/Presets/{Factory,User}                    (postinstall, for the logged-in user)
set -euo pipefail
VERSION="${1:-dev}"
HERE="$(cd "$(dirname "$0")" && pwd)"
# CI builds into build/; a local Xcode build lives in build-xcode/ - use whichever exists (or set PARTIKL_VST3)
SRC="${PARTIKL_VST3:-build/PARTIKL_artefacts/Release/VST3/PARTIKL.vst3}"
[ -d "$SRC" ] || SRC="build-xcode/PARTIKL_artefacts/Release/VST3/PARTIKL.vst3"
[ -d "$SRC" ] || { echo "No Release PARTIKL.vst3 found - build PARTIKL_VST3 in Release first"; exit 1; }
echo "Packaging $SRC"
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

# license, credits and read-me
for f in EULA.txt THIRD_PARTY_NOTICES.txt OFL-Poppins.txt "READ ME.txt"; do
  cp "$HERE/../../docs/$f" "$ROOT/Library/Application Support/Soundkiller/PARTIKL/"
done

cp "$HERE/postinstall" "$WORK/scripts/postinstall"
chmod +x "$WORK/scripts/postinstall"

# Without this, macOS Installer may "relocate" the install onto any other PARTIKL.vst3 it finds
# (for example a build folder) instead of the plugin folder.
pkgbuild --analyze --root "$ROOT" "$WORK/component.plist"
PB=/usr/libexec/PlistBuddy
i=0
while $PB -c "Print :$i" "$WORK/component.plist" >/dev/null 2>&1; do
  # VST3 bundles often have no BundleIsRelocatable key at all - add it, or set it if present
  $PB -c "Set :$i:BundleIsRelocatable false" "$WORK/component.plist" 2>/dev/null \
    || $PB -c "Add :$i:BundleIsRelocatable bool false" "$WORK/component.plist"
  # Always replace the installed plugin, even when it reports a HIGHER version (testers who have the old 1.4.x
  # builds would otherwise keep them: the 1.0.0 release numbering restarts below them).
  $PB -c "Set :$i:BundleIsVersionChecked false" "$WORK/component.plist" 2>/dev/null \
    || $PB -c "Add :$i:BundleIsVersionChecked bool false" "$WORK/component.plist"
  i=$((i + 1))
done
echo "Marked $i bundle(s) as non-relocatable"

pkgbuild --root "$ROOT" \
         --component-plist "$WORK/component.plist" \
         --scripts "$WORK/scripts" \
         --identifier com.soundkiller.partikl.vst3 \
         --version "$VERSION" \
         --install-location / \
         "$WORK/PARTIKL-vst3.pkg"

# product archive with a read-me page and a license agreement the user must accept
RES="$WORK/resources"
mkdir -p "$RES"
cp "$HERE/../../docs/EULA.txt" "$RES/EULA.txt"
cp "$HERE/../../docs/READ ME.txt" "$RES/README.txt"
productbuild --synthesize --package "$WORK/PARTIKL-vst3.pkg" "$WORK/distribution.xml"
perl -0pi -e 's|(<installer-gui-script[^>]*>)|$1\n    <title>PARTIKL</title>\n    <readme file="README.txt"/>\n    <license file="EULA.txt"/>|' "$WORK/distribution.xml"
productbuild --distribution "$WORK/distribution.xml" \
             --resources "$RES" \
             --package-path "$WORK" \
             --identifier com.soundkiller.partikl \
             --version "$VERSION" \
             "dist/PARTIKL-$VERSION-macOS.pkg"

rm -rf "$WORK"
echo "Built dist/PARTIKL-$VERSION-macOS.pkg"
