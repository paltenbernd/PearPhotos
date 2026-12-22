# The Pear Photos application (Qt Widgets) -> build/pearphotos
TEMPLATE = app
TARGET = pearphotos
QT += core gui widgets network sql multimedia multimediawidgets
linux:!wasm: QT += dbus
include(../common.pri)
include(appsources.pri)

SOURCES += main.cpp

RESOURCES += $$ROOT/resources/resources.qrc

# The .ts files are compiled to .qm and embedded (resource folder ":/i18n").
CONFIG += lrelease embed_translations
TRANSLATIONS += $$ROOT/translations/pearphotos_de.ts $$ROOT/translations/pearphotos_en.ts

LIBS += -L$$OUT_PWD/../core -lpearphotoscore
!wasm: LIBS += -lcrypto
PRE_TARGETDEPS += $$OUT_PWD/../core/libpearphotoscore.a

wasm {
    # The web version (packaging/build-wasm.sh collects the files for the web server). It needs
    # Qt for WebAssembly with threads ("multi-threaded"): the library scan, the loaders and the
    # transfers run in web workers and wait there for the network (synchronous XMLHttpRequest,
    # see core/network/httpsession_wasm.cpp). The web server must send the headers for
    # cross-origin isolation (packaging/nginx-pearphotos.conf).
    QMAKE_WASM_PTHREAD_POOL_SIZE = 8
    # the memory must be able to grow (large photos); Emscripten notes that this costs some speed with threads
    QMAKE_LFLAGS += -sALLOW_MEMORY_GROWTH=1 -sMAXIMUM_MEMORY=4GB -Wno-pthreads-mem-growth -lidbfs.js \
                    --pre-js $$shell_quote($$ROOT/packaging/wasm/pearphotos-pre.js)
    OTHER_FILES += $$ROOT/packaging/wasm/pearphotos-pre.js
} else {
    DESTDIR = $$ROOT/build
}

# macOS: an application bundle "Pear Photos.app" with icon and Info.plist (see packaging/macos)
macx {
    ICON = $$ROOT/resources/icons/pearphotos.icns
    QMAKE_INFO_PLIST = $$ROOT/packaging/macos/Info.plist
    QMAKE_TARGET_BUNDLE_PREFIX = de.hda
}
