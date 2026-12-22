#include "translations.h"
#include <QLibraryInfo>
#include <QLocale>
#include <QTranslator>
#include <memory>

namespace {
// The translators must live as long as the application.
std::unique_ptr<QTranslator> g_qtTranslator;
std::unique_ptr<QTranslator> g_appTranslator;
} // namespace

// Installs the translators for the desktop language.
void Translations::install(QCoreApplication &app)
{
    const QLocale locale = QLocale::system();
    g_qtTranslator = std::make_unique<QTranslator>();
    if (g_qtTranslator->load(locale, QStringLiteral("qtbase"), QStringLiteral("_"),
                             QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        app.installTranslator(g_qtTranslator.get());

    g_appTranslator = std::make_unique<QTranslator>();
    const QStringList folders = {QStringLiteral(":/i18n"), QStringLiteral("/usr/share/pearphotos/translations")};
    for (const QString &folder : folders) {
        if (g_appTranslator->load(locale, QStringLiteral("pearphotos"), QStringLiteral("_"), folder)) {
            app.installTranslator(g_appTranslator.get());
            break;
        }
    }
}
