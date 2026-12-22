#!/bin/sh
# Builds the Pear Photos .deb package into build/.
#
# Prerequisites: the build packages of README.md and dpkg-deb. The program is
# built (or brought up to date) in build/ first; the .deb lands in build/ too.
#
#   ./packaging/build-deb.sh

set -e

PROJECT_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PACKAGING_DIR="$PROJECT_ROOT/packaging"
BUILD_DIR="$PROJECT_ROOT/build"
PKG_ROOT="$BUILD_DIR/pkgroot"

VERSION="$(sed -n 's/^Version: //p' "$PACKAGING_DIR/debian/control")"
ARCH="$(dpkg --print-architecture 2>/dev/null || echo amd64)"
PKG_NAME="pearphotos_${VERSION}_${ARCH}.deb"

# Always (re)build, so the package matches the sources; make only redoes what
# changed. The unit tests run as part of the build: a failing test stops here.
echo "==> Building the program (with unit tests)"
mkdir -p "$BUILD_DIR"
QMAKE="$(command -v qmake6 || command -v qmake)"
(cd "$BUILD_DIR" && "$QMAKE" ../PearPhotos.pro && make -j"$(nproc)")
if [ ! -x "$BUILD_DIR/pearphotos" ]; then
    echo "Error: build/pearphotos was not built." >&2
    exit 1
fi

echo "==> Preparing package tree"
rm -rf "$PKG_ROOT"
mkdir -p "$PKG_ROOT/DEBIAN" "$PKG_ROOT/usr/bin" "$PKG_ROOT/usr/share/applications" \
         "$PKG_ROOT/usr/share/metainfo" "$PKG_ROOT/usr/share/doc/pearphotos" \
         "$PKG_ROOT/usr/share/icons/hicolor/scalable/apps"

echo "==> Program"
install -m 755 "$BUILD_DIR/pearphotos" "$PKG_ROOT/usr/bin/pearphotos"
# without debug information, but with the function names (readable crash reports via coredumpctl)
strip --strip-debug "$PKG_ROOT/usr/bin/pearphotos"

echo "==> Desktop entry (absolute icon path)"
install -m 644 "$PACKAGING_DIR/de.hda.pearphotos.desktop" "$PKG_ROOT/usr/share/applications/de.hda.pearphotos.desktop"

echo "==> AppStream MetaInfo (Discover / PackageKit)"
install -m 644 "$PACKAGING_DIR/de.hda.pearphotos.metainfo.xml" "$PKG_ROOT/usr/share/metainfo/de.hda.pearphotos.metainfo.xml"

echo "==> Icons"
for size in 16 22 24 32 48 64 128 256 512; do
    mkdir -p "$PKG_ROOT/usr/share/icons/hicolor/${size}x${size}/apps"
    install -m 644 "$PROJECT_ROOT/resources/icons/pearphotos-${size}.png" \
        "$PKG_ROOT/usr/share/icons/hicolor/${size}x${size}/apps/pearphotos.png"
done
install -m 644 "$PROJECT_ROOT/resources/icons/pearphotos.svg" "$PKG_ROOT/usr/share/icons/hicolor/scalable/apps/pearphotos.svg"

echo "==> Documentation"
install -m 644 "$PACKAGING_DIR/debian/copyright" "$PKG_ROOT/usr/share/doc/pearphotos/copyright"
gzip -n -9 -c "$PACKAGING_DIR/debian/changelog" > "$PKG_ROOT/usr/share/doc/pearphotos/changelog.gz"
chmod 644 "$PKG_ROOT/usr/share/doc/pearphotos/changelog.gz"

echo "==> Library dependencies"
SHLIBS=""
if command -v dpkg-shlibdeps >/dev/null 2>&1; then
    TMP="$(mktemp -d)"
    mkdir -p "$TMP/debian"
    printf 'Source: pearphotos\n\nPackage: pearphotos\nArchitecture: any\n' > "$TMP/debian/control"
    SHLIBS="$(cd "$TMP" && dpkg-shlibdeps -O "$PKG_ROOT/usr/bin/pearphotos" 2>/dev/null \
              | sed -n 's/^shlibs:Depends=//p')" || true
    rm -rf "$TMP"
fi
if [ -z "$SHLIBS" ]; then
    SHLIBS="libc6, libstdc++6, libqt6core6 | libqt6core6t64, libqt6gui6 | libqt6gui6t64, libqt6widgets6 | libqt6widgets6t64, libqt6network6 | libqt6network6t64, libqt6dbus6 | libqt6dbus6t64, libqt6sql6 | libqt6sql6t64, libqt6multimedia6 | libqt6multimedia6t64, libqt6multimediawidgets6 | libqt6multimediawidgets6t64, libssl3 | libssl3t64, libheif1"
fi

echo "==> Control file"
INSTALLED_SIZE=$(du -sk "$PKG_ROOT" | cut -f1)
{
    sed "s/@SHLIBS@/$SHLIBS/" "$PACKAGING_DIR/debian/control"
    echo "Installed-Size: $INSTALLED_SIZE"
} > "$PKG_ROOT/DEBIAN/control"

cat > "$PKG_ROOT/DEBIAN/postinst" <<'SCRIPT'
#!/bin/sh
set -e
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database -q /usr/share/applications || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -f /usr/share/icons/hicolor || true
fi
exit 0
SCRIPT
cat > "$PKG_ROOT/DEBIAN/postrm" <<'SCRIPT'
#!/bin/sh
set -e
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database -q /usr/share/applications || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -f /usr/share/icons/hicolor || true
fi
exit 0
SCRIPT
chmod 755 "$PKG_ROOT/DEBIAN/postinst" "$PKG_ROOT/DEBIAN/postrm"

echo "==> Building $PKG_NAME"
dpkg-deb --root-owner-group --build "$PKG_ROOT" "$BUILD_DIR/$PKG_NAME"
rm -rf "$PKG_ROOT"
echo "==> Done: build/$PKG_NAME"
