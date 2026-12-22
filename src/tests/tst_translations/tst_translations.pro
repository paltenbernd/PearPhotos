TARGET = tst_translations
include(../testcase.pri)
QT += xml
SOURCES += tst_translations.cpp
# the translations are compiled and embedded like in the application
CONFIG += lrelease embed_translations
TRANSLATIONS += $$ROOT/translations/pearphotos_de.ts $$ROOT/translations/pearphotos_en.ts
