#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Builds the web version (WebAssembly) of Pear Photos.
#
#   source /path/to/emsdk/emsdk_env.sh
#   QT_WASM=~/Qt/6.12.1/wasm_multithread ./packaging/build-wasm.sh
#
# Result:
#   build/wasm/                  files for the web server (index.html, *.js, *.wasm, ...)
#   build/pearphotos-web.tar.gz  the same as an archive
#
# Needs: Qt for WebAssembly WITH THREADS ("WebAssembly (multi-threaded)" in the Qt installer,
# wasm_multithread in aqtinstall) including Qt Multimedia, the matching desktop Qt, and exactly the
# Emscripten version this Qt was built with (Qt 6.12.x: Emscripten 5.0.5). The web server must
# send the headers for cross-origin isolation and forward /pearphotos/nextcloud/ to the Nextcloud
# (packaging/nginx-pearphotos.conf). The unit tests run in the desktop builds
# (./packaging/build-deb.sh, and qmake6 CONFIG+=web_ui for the user interface of the web version).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="$ROOT/build"
OBJ="$BUILD/wasm-obj"
OUT="$BUILD/wasm"

: "${QT_WASM:?Set QT_WASM to the Qt for WebAssembly folder, e.g. ~/Qt/6.12.1/wasm_multithread}"
QMAKE="$QT_WASM/bin/qmake"
[ -x "$QMAKE" ] || { echo "qmake not found: $QMAKE" >&2; exit 1; }
command -v em++ >/dev/null || { echo "em++ not found - run 'source emsdk_env.sh' first" >&2; exit 1; }
case "$("$QMAKE" -query QT_INSTALL_PREFIX)" in
    *multithread*) ;;
    *) echo "Warning: this does not look like Qt for WebAssembly with threads (wasm_multithread)." >&2 ;;
esac
echo "==> $(em++ --version | head -1)"
echo "==> Qt: $("$QMAKE" -query QT_VERSION) ($QT_WASM)"

echo "==> Building Pear Photos for WebAssembly"
rm -rf "$OBJ" "$OUT"
mkdir -p "$OBJ" "$OUT"
( cd "$OBJ" && "$QMAKE" "$ROOT/PearPhotos.pro" CONFIG+=release && make -j"$(nproc)" )

APP="$OBJ/src/app"
for f in pearphotos.js pearphotos.wasm qtloader.js; do
    install -m 644 "$APP/$f" "$OUT/$f"
done
# older Emscripten versions put the code of the worker threads into a file of its own
for f in "$APP"/*.worker.js; do
    [ -f "$f" ] && install -m 644 "$f" "$OUT/$(basename "$f")"
done
[ -f "$APP/qtlogo.svg" ] && install -m 644 "$APP/qtlogo.svg" "$OUT/qtlogo.svg"

# start page: the HTML file made by Qt as index.html, with a readable title and the icon
sed -e 's|<title>pearphotos</title>|<title>Pear Photos</title>|' "$APP/pearphotos.html" > "$OUT/index.html"
install -m 644 "$ROOT/resources/icons/pearphotos.svg" "$OUT/favicon.svg"
sed -i 's|</head>|  <link rel="icon" type="image/svg+xml" href="favicon.svg">\n</head>|' "$OUT/index.html"
# touch screens (iPad): pressing and holding opens the context menu of Pear Photos, not the
# callout, magnifier or text selection of the browser
sed -i 's|</head>|  <style>#screen, #screen * { -webkit-touch-callout: none; -webkit-user-select: none; user-select: none; }</style>\n</head>|' "$OUT/index.html"
chmod 644 "$OUT/index.html"

# pre-compressed files for nginx "gzip_static on"
for f in "$OUT"/*.js "$OUT"/*.wasm "$OUT/index.html"; do
    gzip -9 -k -n "$f"
done

tar -C "$OUT" -czf "$BUILD/pearphotos-web.tar.gz" .

echo "==> Done: $OUT"
ls -la "$OUT"
echo "==> Archive: $BUILD/pearphotos-web.tar.gz"
