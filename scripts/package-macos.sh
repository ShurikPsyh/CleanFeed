#!/usr/bin/env bash
# ============================================================================
# CleanFeed — macOS universal package: .pkg installer + VST3/AU zip in dist/.
#
#   JUCE_PATH=/path/to/JUCE ./scripts/package-macos.sh
#   CLEANFEED_ART=/path/to/CleanFeed_artefacts/Release ./scripts/package-macos.sh
#
# CLEANFEED_ART reuses an existing (universal) build; otherwise a universal
# arm64+x86_64 build is made in Build-Universal. No signing/notarisation is
# attempted: the output is an unsigned test build (not a release).
# ============================================================================
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(dirname "$SCRIPT_DIR")"
CMAKE_BIN="${CMAKE_BIN:-cmake}"
JUCE_PATH="${JUCE_PATH:-${CLEANFEED_JUCE:-}}"

VER="$(sed -nE 's/^project\(CleanFeed VERSION ([0-9][0-9.]*).*/\1/p' "$PROJECT_DIR/CMakeLists.txt" | head -1)"
[ -n "$VER" ] || { echo "cannot read version from CMakeLists.txt" >&2; exit 1; }

ART="${CLEANFEED_ART:-}"
if [ -z "$ART" ]; then
    [ -n "$JUCE_PATH" ] || { echo "Set JUCE_PATH (or CLEANFEED_ART)" >&2; exit 1; }
    BUILD_DIR="${CLEANFEED_UNIVERSAL_BUILD:-$PROJECT_DIR/Build-Universal}"
    "$CMAKE_BIN" -S "$PROJECT_DIR" -B "$BUILD_DIR" \
        -DJUCE_PATH="$JUCE_PATH" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
    "$CMAKE_BIN" --build "$BUILD_DIR" --config Release -j 8
    ART="$BUILD_DIR/CleanFeed_artefacts/Release"
fi

VST3="$ART/VST3/CleanFeed.vst3"
AU="$ART/AU/CleanFeed.component"
[ -d "$VST3" ] && [ -d "$AU" ] || { echo "missing bundles in $ART" >&2; exit 1; }

echo "VST3 archs: $(lipo -archs "$VST3/Contents/MacOS/CleanFeed")"
echo "AU   archs: $(lipo -archs "$AU/Contents/MacOS/CleanFeed")"

DIST="$PROJECT_DIR/dist"
mkdir -p "$DIST"
STAGE="$(mktemp -d "${TMPDIR:-/tmp}/cleanfeed-pkg.XXXXXX")"
ZIPSTAGE="$(mktemp -d "${TMPDIR:-/tmp}/cleanfeed-zip.XXXXXX")"
trap 'rm -rf "$STAGE" "$ZIPSTAGE"' EXIT

# ---- .pkg: installs VST3 + AU into /Library/Audio/Plug-Ins -----------------
mkdir -p "$STAGE/Library/Audio/Plug-Ins/VST3" "$STAGE/Library/Audio/Plug-Ins/Components"
ditto --norsrc --noextattr "$VST3" "$STAGE/Library/Audio/Plug-Ins/VST3/CleanFeed.vst3"
ditto --norsrc --noextattr "$AU"   "$STAGE/Library/Audio/Plug-Ins/Components/CleanFeed.component"
# strip extended attributes / AppleDouble droppings so the payload is clean
xattr -cr "$STAGE" 2>/dev/null || true
find "$STAGE" -name '._*' -delete 2>/dev/null || true
PKG="$DIST/CleanFeed-$VER-macOS.pkg"
rm -f "$PKG"
pkgbuild --root "$STAGE" --identifier com.shorokhov.cleanfeed --version "$VER" \
         --install-location / --ownership recommended "$PKG" >/dev/null

# ---- zip: manual install fallback (+ README) --------------------------------
NAME="CleanFeed-$VER-macOS"
mkdir -p "$ZIPSTAGE/$NAME"
ditto --norsrc --noextattr "$VST3" "$ZIPSTAGE/$NAME/CleanFeed.vst3"
ditto --norsrc --noextattr "$AU"   "$ZIPSTAGE/$NAME/CleanFeed.component"
cat > "$ZIPSTAGE/$NAME/README.txt" <<TXT
CleanFeed $VER — Feedback Suppressor
macOS VST3 + AU, universal (arm64 + x86_64)

INSTALL
  1) Easiest: run CleanFeed-$VER-macOS.pkg (installs both bundles into
     /Library/Audio/Plug-Ins/VST3 and /Library/Audio/Plug-Ins/Components), or
  2) copy CleanFeed.vst3  -> /Library/Audio/Plug-Ins/VST3/
     copy CleanFeed.component -> /Library/Audio/Plug-Ins/Components/
  Restart the DAW. The AU can be verified with:  auval -v aufx ClnF Shrk

NOTE
  Unsigned test build, not a public release. If macOS blocks it, right-click
  the package and choose Open (or allow it in System Settings -> Privacy &
  Security). The Windows installer is built separately.
TXT
xattr -cr "$ZIPSTAGE" 2>/dev/null || true
find "$ZIPSTAGE" -name '._*' -delete 2>/dev/null || true
ZIP="$DIST/CleanFeed-$VER-macOS-VST3-AU.zip"
rm -f "$ZIP"
ditto -c -k --norsrc --noextattr --keepParent "$ZIPSTAGE/$NAME" "$ZIP"

echo "pkg: $PKG"
echo "zip: $ZIP"
pkgutil --payload-files "$PKG" | sed -n '1,12p'
