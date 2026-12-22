#ifndef APPSETTINGS_H
#define APPSETTINGS_H

#include <QByteArray>
#include <QString>

// The settings of Pear Photos (~/.config/pearphotos/pearphotos.conf).
class AppSettings
{
public:
    // Minutes between two automatic refreshes of the library.
    static int syncIntervalMinutes();
    static void setSyncIntervalMinutes(int minutes);

    // Main window geometry and the width of the sidebar.
    static QByteArray windowGeometry();
    static void setWindowGeometry(const QByteArray &geometry);
    static QByteArray splitterState();
    static void setSplitterState(const QByteArray &state);

    // The sidebar entry that was selected last (MediaFilter::toString()).
    static QString lastSelection();
    static void setLastSelection(const QString &selection);

    // The view of the library: 0 = Years, 1 = Months, 2 = All Photos.
    static int viewMode();
    static void setViewMode(int mode);

    // Edge length of the thumbnails in "All Photos" in pixels (before the display size).
    static int gridSize();
    static void setGridSize(int size);

    // Display size: steps of 10 % (0 = normal, -5 ... +10), as in Pear Calendar, Pear Remind and Pear Notes.
    static int zoomLevel();
    static void setZoomLevel(int level);

    // The folder last used for exports.
    static QString lastExportDirectory();
    static void setLastExportDirectory(const QString &directory);

    // The last choices for the slide show: backwards, automatic, seconds per picture.
    static bool slideshowBackward();
    static void setSlideshowBackward(bool backward);
    static bool slideshowAutomatic();
    static void setSlideshowAutomatic(bool automatic);
    static int slideshowSeconds();
    static void setSlideshowSeconds(int seconds);

    // Overrides the settings file (unit tests); empty = the standard one.
    static void setFilePathForTesting(const QString &path);
};

#endif // APPSETTINGS_H
