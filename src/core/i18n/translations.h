#ifndef TRANSLATIONS_H
#define TRANSLATIONS_H

#include <QCoreApplication>

// Loads the translation that matches the language set in the desktop
// (KDE Plasma passes it to programs via LANGUAGE/LANG). The source texts
// are English; if no translation exists for the desktop language, English
// is shown. Qt's own texts (standard buttons, dialogs) are translated too.
namespace Translations {

// Installs the translators for the desktop language into app.
void install(QCoreApplication &app);

} // namespace Translations

#endif // TRANSLATIONS_H
