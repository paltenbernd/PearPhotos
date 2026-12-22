# Shared settings of all unit-test projects. Every test binary is RUN right
# after it is linked, so a failing test makes the whole build fail.
QT += testlib core gui network sql
linux: QT += dbus
CONFIG += testcase console
CONFIG -= app_bundle
include(../common.pri)
INCLUDEPATH += $$PWD
HEADERS += $$PWD/fakeserver.h $$PWD/fakecloud.h $$PWD/gpsblock.h

LIBS += -L$$OUT_PWD/../../core -lpearphotoscore -lcrypto
PRE_TARGETDEPS += $$OUT_PWD/../../core/libpearphotoscore.a

# offscreen platform: no display needed; fixed time zone and language: same results everywhere
TEST_LOCALE = C.UTF-8
macx: TEST_LOCALE = en_US.UTF-8 # macOS has no C.UTF-8
TEST_STYLE =
# the native macOS style needs the Cocoa platform and crashes without a screen (offscreen):
# the widget tests use the Fusion style there
macx: TEST_STYLE = QT_STYLE_OVERRIDE=Fusion
# PEARPHOTOS_NO_TEST_RUN=1 make: build the tests without running them (e.g. to start one in a debugger)
QMAKE_POST_LINK = test -n \"$(PEARPHOTOS_NO_TEST_RUN)\" || TZ=Europe/Berlin LC_ALL=$$TEST_LOCALE LANGUAGE= QT_QPA_PLATFORM=offscreen $$TEST_STYLE $$shell_quote($$OUT_PWD/$$TARGET)
DEFINES += PROJECT_ROOT=\\\"$$ROOT\\\"
