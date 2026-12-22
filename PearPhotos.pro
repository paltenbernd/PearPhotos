# Pear Photos - top-level qmake project.
#
#   Build (shadow build in build/):
#       cd build && qmake6 ../PearPhotos.pro && make -j$(nproc)
#   Package (the .deb lands in build/):
#       ./packaging/build-deb.sh
#
#   src/core   static library: index, Nextcloud (WebDAV), iCloud Photos,
#              HEIC/video conversion, transfers, passwords
#   src/app    the Qt Widgets application                  -> build/pearphotos
#   src/tests  unit tests (Qt Test). They are RUN as part of the build; a
#              failing test makes `make` fail. Skip with: qmake6 CONFIG+=skip_tests
TEMPLATE = subdirs

SUBDIRS += core app
core.subdir = src/core
app.subdir = src/app
app.depends = core

# The web version (WebAssembly) is tested as CONFIG+=web_ui on the desktop: no tests in the browser.
!skip_tests:!wasm {
    SUBDIRS += tests
    tests.subdir = src/tests
    tests.depends = core
}

OTHER_FILES += README.md packaging/build-deb.sh packaging/build-dmg.sh packaging/macos/Info.plist \
               packaging/build-wasm.sh packaging/nginx-pearphotos.conf packaging/wasm/pearphotos-pre.js
