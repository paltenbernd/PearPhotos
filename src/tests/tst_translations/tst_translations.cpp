#include <QDomDocument>
#include <QFile>
#include <QLocale>
#include <QTest>
#include <QTranslator>

#ifndef PROJECT_ROOT
#error "PROJECT_ROOT must be defined by the .pro file"
#endif

// Tests of the translations: the app follows the desktop language; German
// is complete, English has the plural forms.
class TestTranslations : public QObject
{
    Q_OBJECT
private slots:
    // Every German text is translated (nothing unfinished, all plural forms).
    void germanIsComplete();
    // The German translation is used for a German desktop.
    void loadsGerman();
    // English plural forms ("1 item" / "2 items").
    void englishPlurals();
};

// Complete.
void TestTranslations::germanIsComplete()
{
    QFile file(QStringLiteral(PROJECT_ROOT "/translations/pearphotos_de.ts"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QDomDocument document;
    QVERIFY(document.setContent(&file));
    const QDomNodeList messages = document.elementsByTagName(QStringLiteral("message"));
    QVERIFY(messages.size() > 150);
    int missing = 0;
    for (int i = 0; i < messages.size(); ++i) {
        const QDomElement message = messages.at(i).toElement();
        const QDomElement translation = message.firstChildElement(QStringLiteral("translation"));
        if (translation.attribute(QStringLiteral("type")) == QLatin1String("obsolete")
            || translation.attribute(QStringLiteral("type")) == QLatin1String("vanished"))
            continue;
        const bool numerus = message.attribute(QStringLiteral("numerus")) == QLatin1String("yes");
        const bool empty = numerus ? translation.firstChildElement(QStringLiteral("numerusform")).text().isEmpty()
                                   : translation.text().isEmpty();
        if (translation.attribute(QStringLiteral("type")) == QLatin1String("unfinished") || empty) {
            ++missing;
            qWarning("untranslated: %s", qPrintable(message.firstChildElement(QStringLiteral("source")).text()));
        }
    }
    QCOMPARE(missing, 0);
}

// German.
void TestTranslations::loadsGerman()
{
    QTranslator translator;
    QVERIFY(translator.load(QLocale(QLocale::German, QLocale::Germany), QStringLiteral("pearphotos"), QStringLiteral("_"),
                            QStringLiteral(":/i18n")));
    QCOMPARE(translator.translate("MainWindow", "Library"), QStringLiteral("Mediathek"));
    QCOMPARE(translator.translate("MainWindow", "Recently Deleted"), QStringLiteral("Zuletzt gelöscht"));
    QCOMPARE(translator.translate("LibraryView", "All Photos"), QStringLiteral("Alle Fotos"));
    QCOMPARE(translator.translate("CardsModel", "%n item(s)", nullptr, 1), QStringLiteral("%n Objekt"));
    QCOMPARE(translator.translate("CardsModel", "%n item(s)", nullptr, 3), QStringLiteral("%n Objekte"));
}

// English plurals.
void TestTranslations::englishPlurals()
{
    QTranslator translator;
    QVERIFY(translator.load(QLocale(QLocale::English, QLocale::UnitedStates), QStringLiteral("pearphotos"),
                            QStringLiteral("_"), QStringLiteral(":/i18n")));
    QCOMPARE(translator.translate("CardsModel", "%n item(s)", nullptr, 1), QStringLiteral("%n item"));
    QCOMPARE(translator.translate("CardsModel", "%n item(s)", nullptr, 2), QStringLiteral("%n items"));
}

QTEST_GUILESS_MAIN(TestTranslations)
#include "tst_translations.moc"
