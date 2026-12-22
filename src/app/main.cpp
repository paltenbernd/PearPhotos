#include "i18n/translations.h"
#include "mainwindow.h"
#include "web/webplatform.h"
#include <QApplication>
#include <QIcon>
#ifndef Q_OS_WASM
#include "singleinstanceguard.h"
#endif

// Application entry point: allows only one instance (a second start just
// raises the existing window - there is never a second window), loads the
// translation of the desktop language and shows the main window. Closing
// the window ends the program. In the browser (WebAssembly) every tab is
// independent and the window fills the page.
int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("pearphotos"));
    QApplication::setApplicationDisplayName(QStringLiteral("Pear Photos"));
    QApplication::setApplicationVersion(QStringLiteral(APP_VERSION));
    QApplication::setOrganizationDomain(QStringLiteral("hda.de"));
    QApplication::setDesktopFileName(QStringLiteral("de.hda.pearphotos"));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/pearphotos.svg")));
    QApplication::setQuitOnLastWindowClosed(true);
    Translations::install(app);

#ifndef Q_OS_WASM
    // QLocalServer does not exist in the browser
    SingleInstanceGuard guard(SingleInstanceGuard::keyFor(QStringLiteral("de.hda.pearphotos")));
    if (!guard.tryBecomePrimary())
        return 0;
#endif

    // the web version keeps its index, settings and thumbnails where the browser keeps them
    MainWindow window(WebPlatform::isWeb() ? WebPlatform::persistentDirectory() : QString());
#ifdef Q_OS_WASM
    WebPlatform::setTitle(QStringLiteral("Pear Photos"));
    window.showFullScreen();
#else
    QObject::connect(&guard, &SingleInstanceGuard::anotherInstanceStarted, &window, &MainWindow::raiseWindow);
    window.show();
#endif
    return QApplication::exec();
}
