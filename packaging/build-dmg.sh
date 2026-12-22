#!/bin/bash
# Pear Photos for macOS: builds "Pear Photos.app" and build/PearPhotos.dmg.
#
# Needs: Xcode command line tools (xcode-select --install), Qt 6 for macOS
# (Qt Online Installer) and Homebrew with: brew install libheif openssl@3 ffmpeg
#
#   ./packaging/build-dmg.sh                  # finds qmake of Qt in ~/Qt
#   QMAKE=~/Qt/6.10.2/macos/bin/qmake ./packaging/build-dmg.sh
#
# The unit tests run as part of the build (as on Linux). The .dmg is not signed:
# on the first start open it with right click -> "Open" (or allow it under
# System Settings -> Privacy & Security). ffmpeg is used from Homebrew.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$ROOT/build"
# own folder for the Mac build: build/ may hold Makefiles of a Linux build (e.g. synced by
# Nextcloud), which would call the Linux qmake (/usr/bin/qmake6)
WORK="$BUILD/macos"

if [ -z "${QMAKE:-}" ]; then
    QMAKE="$(command -v qmake6 || command -v qmake || true)"
fi
if [ -z "$QMAKE" ]; then
    QMAKE="$(ls -d "$HOME"/Qt/6.*/macos/bin/qmake 2>/dev/null | sort -V | tail -n 1 || true)"
fi
if [ -z "$QMAKE" ] || [ ! -x "$QMAKE" ]; then
    echo "qmake of Qt 6 not found. Set QMAKE=/path/to/Qt/6.x/macos/bin/qmake" >&2
    exit 1
fi
QTBIN="$(dirname "$QMAKE")"
QTVERSION="$("$QMAKE" -query QT_VERSION)"
case "$QTVERSION" in
    6.[0-4].*)
        echo "Note: Qt $QTVERSION crashes when playing videos on current macOS; Pear Photos built with it" >&2
        echo "      shows a note instead of playing them. Qt 6.5 or newer (e.g. 6.8 LTS) plays them." >&2
        ;;
esac

mkdir -p "$WORK"
cd "$WORK"
"$QMAKE" "$ROOT/PearPhotos.pro"
make -j"$(sysctl -n hw.ncpu)"

APP="$BUILD/pearphotos.app"
# The multimedia backends (AVFoundation; FFmpeg from Qt 6.5 on) are plugins that macdeployqt of some
# Qt versions (e.g. 6.4.0) leaves out; without one Qt stops the app when a video is played
# ("QDummyIntegration"). So they are put into the bundle here, and macdeployqt fixes their library
# paths and adds the libraries they need, e.g. those of FFmpeg (-executable).
PLUGINS="$("$QMAKE" -query QT_INSTALL_PLUGINS)"
MEDIA="$APP/Contents/PlugIns/multimedia"
mkdir -p "$MEDIA"
EXTRA=()
for plugin in "$PLUGINS"/multimedia/*.dylib; do # AVFoundation and, from Qt 6.5 on, FFmpeg
    case "$plugin" in *_debug.dylib) continue ;; esac
    [ -f "$plugin" ] || continue
    cp -f "$plugin" "$MEDIA/"
    EXTRA+=("-executable=$MEDIA/$(basename "$plugin")")
done
if [ ${#EXTRA[@]} -eq 0 ]; then
    echo "The multimedia plugins of Qt are missing in $PLUGINS/multimedia." >&2
    echo "Install Qt Multimedia with the Qt Maintenance Tool." >&2
    exit 1
fi
# the Qt libraries and plugins and the Homebrew libraries (libheif, OpenSSL) go into the bundle
"$QTBIN/macdeployqt" "$APP" -always-overwrite "${EXTRA[@]}"
ls "$MEDIA"/*.dylib > /dev/null # stops here if the plugin did not end up in the bundle
rm -rf "$BUILD/Pear Photos.app"
cp -R "$APP" "$BUILD/Pear Photos.app"

DMG="$BUILD/PearPhotos.dmg"
rm -f "$DMG"
STAGE="$(mktemp -d)"
cp -R "$BUILD/Pear Photos.app" "$STAGE/"
ln -s /Applications "$STAGE/Applications"
hdiutil create -volname "Pear Photos" -srcfolder "$STAGE" -ov -format UDZO "$DMG"
rm -rf "$STAGE"
echo "Done: $DMG"
