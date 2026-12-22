# Settings shared by all sub-projects.
CONFIG += c++17
!wasm: CONFIG += link_pkgconfig # nothing to find with pkg-config in the browser build
ROOT = $$PWD/..
INCLUDEPATH += $$PWD/core
APP_VERSION = 1.0.4
DEFINES += APP_VERSION=\\\"$$APP_VERSION\\\"
QMAKE_CXXFLAGS += -Wall -Wextra
# Web version (WebAssembly, see packaging/build-wasm.sh): only Nextcloud online (through the
# proxy of the web server), no iCloud and no moving, no libheif, OpenSSL, ffmpeg or D-Bus.
# CONFIG+=web_ui builds the same user interface on the desktop, e.g. to try it without Emscripten.
wasm|web_ui {
    CONFIG += pearphotos_web
    DEFINES += PEARPHOTOS_WEB
}
wasm {
    # Qt 6.12 headers use "= delete(message)" (C++26), which clang reports in C++17 mode
    QMAKE_CXXFLAGS += -Wno-c++26-extensions
}

# libheif decodes HEIC (the iPhone photo format), OpenSSL encrypts the stored passwords.
wasm {
    # neither in the browser: HEIC pictures come as previews from the Nextcloud, the passwords
    # are encrypted with the WebCrypto API of the browser
} else: macx {
    # Homebrew (Apple Silicon: /opt/homebrew, Intel: /usr/local). Qt Creator does not see the
    # Homebrew PATH, so the folders are named here instead of asking pkg-config.
    BREW = /opt/homebrew
    !exists($$BREW/include/libheif/heif.h): BREW = /usr/local
    !exists($$BREW/include/libheif/heif.h) | !exists($$BREW/opt/openssl@3/include/openssl/evp.h) {
        error("libheif or OpenSSL not found. Please install Homebrew (https://brew.sh) and run: brew install libheif openssl@3 ffmpeg")
    }
    INCLUDEPATH += $$BREW/include $$BREW/opt/openssl@3/include
    LIBS += -L$$BREW/lib -lheif -L$$BREW/opt/openssl@3/lib
    QMAKE_MACOSX_DEPLOYMENT_TARGET = 12.0
    CONFIG += sdk_no_version_check # older Qt versions warn about every newer SDK
    # Keychain (storage/keyring_mac.cpp); the static core library needs it in every program
    LIBS += -framework Security -framework CoreFoundation
} else {
    # found with pkg-config
    !packagesExist(libheif) {
        error("libheif-dev not found. Please install: sudo apt install libheif-dev libheif-plugin-libde265 pkg-config")
    }
    PKGCONFIG += libheif
}
!wasm: DEFINES += PEARPHOTOS_HEIF
