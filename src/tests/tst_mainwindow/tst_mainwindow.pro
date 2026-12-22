TARGET = tst_mainwindow
include(../testcase.pri)
QT += widgets multimedia multimediawidgets
include($$ROOT/src/app/appsources.pri)
SOURCES += tst_mainwindow.cpp
RESOURCES += $$ROOT/resources/resources.qrc
