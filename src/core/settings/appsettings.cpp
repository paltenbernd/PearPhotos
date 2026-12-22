#include "appsettings.h"
#include "web/webplatform.h"
#include <QSettings>
#include <QStandardPaths>
#include <memory>

namespace {

QString g_testPath;

// The settings object (the test file if one was set).
std::unique_ptr<QSettings> settings()
{
    if (!g_testPath.isEmpty())
        return std::make_unique<QSettings>(g_testPath, QSettings::IniFormat);
#ifdef PEARPHOTOS_WEB
    // web version: in the folder the browser keeps between visits
    return std::make_unique<QSettings>(WebPlatform::persistentDirectory() + QStringLiteral("/pearphotos.conf"),
                                       QSettings::IniFormat);
#else
    return std::make_unique<QSettings>(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                                           + QStringLiteral("/pearphotos/pearphotos.conf"),
                                       QSettings::IniFormat);
#endif
}

} // namespace

// Minutes between two automatic refreshes.
int AppSettings::syncIntervalMinutes()
{
    return qBound(1, settings()->value(QStringLiteral("sync/intervalMinutes"), 10).toInt(), 240);
}

// Sets the minutes between two automatic refreshes.
void AppSettings::setSyncIntervalMinutes(int minutes)
{
    settings()->setValue(QStringLiteral("sync/intervalMinutes"), qBound(1, minutes, 240));
}

// Main window geometry.
QByteArray AppSettings::windowGeometry()
{
    return settings()->value(QStringLiteral("window/geometry")).toByteArray();
}

// Stores the main window geometry.
void AppSettings::setWindowGeometry(const QByteArray &geometry)
{
    settings()->setValue(QStringLiteral("window/geometry"), geometry);
}

// The width of the sidebar.
QByteArray AppSettings::splitterState()
{
    return settings()->value(QStringLiteral("window/splitter")).toByteArray();
}

// Stores the width of the sidebar.
void AppSettings::setSplitterState(const QByteArray &state)
{
    settings()->setValue(QStringLiteral("window/splitter"), state);
}

// The sidebar entry that was selected last.
QString AppSettings::lastSelection()
{
    return settings()->value(QStringLiteral("window/lastSelection")).toString();
}

// Stores the sidebar entry that was selected last.
void AppSettings::setLastSelection(const QString &selection)
{
    settings()->setValue(QStringLiteral("window/lastSelection"), selection);
}

// The view of the library.
int AppSettings::viewMode()
{
    return qBound(0, settings()->value(QStringLiteral("window/viewMode"), 2).toInt(), 2);
}

// Stores the view of the library.
void AppSettings::setViewMode(int mode)
{
    settings()->setValue(QStringLiteral("window/viewMode"), qBound(0, mode, 2));
}

// Edge length of the thumbnails.
int AppSettings::gridSize()
{
    return qBound(60, settings()->value(QStringLiteral("window/gridSize"), 140).toInt(), 400);
}

// Stores the edge length of the thumbnails.
void AppSettings::setGridSize(int size)
{
    settings()->setValue(QStringLiteral("window/gridSize"), qBound(60, size, 400));
}

// Whether the last slide show ran backwards.
bool AppSettings::slideshowBackward()
{
    return settings()->value(QStringLiteral("slideshow/backward"), false).toBool();
}

// Stores whether the slide show runs backwards.
void AppSettings::setSlideshowBackward(bool backward)
{
    settings()->setValue(QStringLiteral("slideshow/backward"), backward);
}

// Whether the last slide show went on by itself.
bool AppSettings::slideshowAutomatic()
{
    return settings()->value(QStringLiteral("slideshow/automatic"), true).toBool();
}

// Stores whether the slide show goes on by itself.
void AppSettings::setSlideshowAutomatic(bool automatic)
{
    settings()->setValue(QStringLiteral("slideshow/automatic"), automatic);
}

// Seconds per picture of the last automatic slide show.
int AppSettings::slideshowSeconds()
{
    return qBound(1, settings()->value(QStringLiteral("slideshow/seconds"), 5).toInt(), 60);
}

// Stores the seconds per picture.
void AppSettings::setSlideshowSeconds(int seconds)
{
    settings()->setValue(QStringLiteral("slideshow/seconds"), qBound(1, seconds, 60));
}

// Display size.
int AppSettings::zoomLevel()
{
    return qBound(-5, settings()->value(QStringLiteral("window/zoomLevel"), 0).toInt(), 10);
}

// Stores the display size.
void AppSettings::setZoomLevel(int level)
{
    settings()->setValue(QStringLiteral("window/zoomLevel"), qBound(-5, level, 10));
}

// The folder last used for exports.
QString AppSettings::lastExportDirectory()
{
    return settings()->value(QStringLiteral("export/lastDirectory"),
                             QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)).toString();
}

// Stores the folder last used for exports.
void AppSettings::setLastExportDirectory(const QString &directory)
{
    settings()->setValue(QStringLiteral("export/lastDirectory"), directory);
}

// Overrides the settings file (unit tests).
void AppSettings::setFilePathForTesting(const QString &path)
{
    g_testPath = path;
}
