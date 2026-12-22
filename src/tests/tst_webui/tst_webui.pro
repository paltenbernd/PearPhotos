# Only built with CONFIG+=web_ui: the user interface of the web version on the desktop.
TARGET = tst_webui
include(../testcase.pri)
QT += widgets multimedia multimediawidgets
include($$ROOT/src/app/appsources.pri)
SOURCES += tst_webui.cpp
RESOURCES += $$ROOT/resources/resources.qrc
