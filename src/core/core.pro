# The testable heart of Pear Photos (static library, linked into the
# application and the unit tests). No widgets here.
TEMPLATE = lib
CONFIG += staticlib
TARGET = pearphotoscore
QT += core gui network sql
include(../common.pri)

HEADERS += \
    i18n/translations.h \
    icloud/applesrp.h \
    icloud/cloudkit.h \
    icloud/icloudauth.h \
    icloud/icloudphotos.h \
    icloud/icloudsecret.h \
    media/exif.h \
    media/geopoint.h \
    media/heifrepair.h \
    media/mediadates.h \
    media/mediadecoder.h \
    media/mp4duration.h \
    media/redate.h \
    media/similarity.h \
    media/videotools.h \
    model/account.h \
    model/duplicates.h \
    model/duplicatescan.h \
    model/mediaitem.h \
    network/activitylog.h \
    network/httpsession.h \
    network/loginflow.h \
    network/webdavclient.h \
    web/webplatform.h \
    settings/appsettings.h \
    storage/credentialstore.h \
    storage/keyring.h \
    storage/librarystore.h \
    sync/accountconnections.h \
    sync/libraryscanner.h \
    sync/medialoader.h \
    transfer/transferengine.h \
    transfer/transferplan.h

SOURCES += \
    i18n/translations.cpp \
    icloud/cloudkit.cpp \
    icloud/icloudauth.cpp \
    icloud/icloudphotos.cpp \
    icloud/icloudsecret.cpp \
    media/exif.cpp \
    media/heifrepair.cpp \
    media/mediadates.cpp \
    media/mediadecoder.cpp \
    media/mp4duration.cpp \
    media/redate.cpp \
    media/similarity.cpp \
    media/videotools.cpp \
    model/account.cpp \
    model/duplicates.cpp \
    model/duplicatescan.cpp \
    model/mediaitem.cpp \
    network/activitylog.cpp \
    network/httpsession.cpp \
    web/webplatform.cpp \
    network/loginflow.cpp \
    network/webdavclient.cpp \
    settings/appsettings.cpp \
    storage/credentialstore.cpp \
    storage/librarystore.cpp \
    sync/accountconnections.cpp \
    sync/libraryscanner.cpp \
    sync/medialoader.cpp \
    transfer/transferengine.cpp \
    transfer/transferplan.cpp

# Platform parts:
# - Apple's password check needs OpenSSL (not in the browser: no iCloud there),
# - the single instance needs QLocalServer (every browser tab is independent),
# - HTTP: in the browser synchronous XMLHttpRequests in the worker threads (httpsession_wasm.cpp),
# - the keyring of the system: Secret Service (D-Bus) on Linux, Keychain on macOS, WebCrypto in the browser.
wasm {
    SOURCES += icloud/applesrp_web.cpp network/httpsession_wasm.cpp storage/keyring_web.cpp
} else {
    HEADERS += singleinstanceguard.h
    SOURCES += icloud/applesrp.cpp singleinstanceguard.cpp
}
linux:!wasm {
    QT += dbus
    SOURCES += storage/keyring_linux.cpp
} else: macx {
    SOURCES += storage/keyring_mac.cpp
} else: !wasm {
    SOURCES += storage/keyring_none.cpp
}
OTHER_FILES += icloud/applesrp_web.cpp network/httpsession_wasm.cpp storage/keyring_web.cpp
