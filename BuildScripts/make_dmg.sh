#!/usr/bin/env bash
# Builds Drum-Replacer-<ver>-mac.dmg containing
#   * "Install Drum Replacer.pkg"  - installs the VST3 to /Library/Audio/Plug-Ins/VST3
#                                    and the app to /Applications
#   * Manual Install/               - the VST3 bundle and the app to copy by hand
#   * README.md
# usage: make_dmg.sh <artefacts/Release dir> <version>
set -euo pipefail

ART="$1"
VER="$2"
VST3="$ART/VST3/Drum Replacer.vst3"
APP="$ART/Standalone/Drum Replacer.app"
WORK="$(mktemp -d)"

# ad-hoc signatures (required on Apple Silicon; the build is not notarised)
codesign --force --deep --sign - "$VST3"
codesign --force --deep --sign - "$APP"

# ---- installer package ----------------------------------------------------------------
ROOT="$WORK/root"
mkdir -p "$ROOT/Library/Audio/Plug-Ins/VST3" "$ROOT/Applications"
cp -R "$VST3" "$ROOT/Library/Audio/Plug-Ins/VST3/"
cp -R "$APP" "$ROOT/Applications/"

pkgbuild --analyze --root "$ROOT" "$WORK/components.plist"
# never relocate bundles to an older copy somewhere else on disk
i=0
while /usr/libexec/PlistBuddy -c "Print :$i" "$WORK/components.plist" >/dev/null 2>&1; do
  /usr/libexec/PlistBuddy -c "Delete :$i:BundleIsRelocatable" "$WORK/components.plist" >/dev/null 2>&1 || true
  /usr/libexec/PlistBuddy -c "Add :$i:BundleIsRelocatable bool false" "$WORK/components.plist"
  i=$((i + 1))
done
echo "component plist: $i bundles marked non-relocatable"

pkgbuild --root "$ROOT" --component-plist "$WORK/components.plist" --install-location / \
  --identifier com.vfxchris581.drumreplacer.pkg --version "${VER#dev-}" "$WORK/DrumReplacer-component.pkg"

cat > "$WORK/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
  <title>Drum Replacer ${VER}</title>
  <options customize="never" require-scripts="false" hostArchitectures="arm64,x86_64"/>
  <domains enable_localSystem="true"/>
  <choices-outline><line choice="default"><line choice="main"/></line></choices-outline>
  <choice id="default"/>
  <choice id="main" visible="false"><pkg-ref id="com.vfxchris581.drumreplacer.pkg"/></choice>
  <pkg-ref id="com.vfxchris581.drumreplacer.pkg">DrumReplacer-component.pkg</pkg-ref>
</installer-gui-script>
EOF
productbuild --distribution "$WORK/distribution.xml" --package-path "$WORK" "$WORK/Install Drum Replacer.pkg"

# ---- disk image -----------------------------------------------------------------------------
DMG="$WORK/dmg"
mkdir -p "$DMG/Manual Install"
cp "$WORK/Install Drum Replacer.pkg" "$DMG/"
cp -R "$VST3" "$DMG/Manual Install/"
cp -R "$APP" "$DMG/Manual Install/"
cp README.md "$DMG/README.md"
cat > "$DMG/Manual Install/HOW TO INSTALL.txt" <<'EOF'
Copy "Drum Replacer.vst3" to  /Library/Audio/Plug-Ins/VST3   (or ~/Library/Audio/Plug-Ins/VST3)
Copy "Drum Replacer.app"  to  /Applications

The build is not notarised. If macOS blocks it, run in Terminal:
  xattr -dr com.apple.quarantine "/Library/Audio/Plug-Ins/VST3/Drum Replacer.vst3"
  xattr -dr com.apple.quarantine "/Applications/Drum Replacer.app"
EOF

hdiutil create -volname "Drum Replacer ${VER}" -srcfolder "$DMG" -ov -format UDZO "Drum-Replacer-${VER}-mac.dmg"
echo "created Drum-Replacer-${VER}-mac.dmg"
