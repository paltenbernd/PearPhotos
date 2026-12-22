#ifndef THEME_H
#define THEME_H

#include <QColor>
#include <QDate>
#include <QIcon>
#include <QPainter>
#include <QRectF>

// Colours and small vector symbols in the style of Apple Photos. Everything
// is drawn with QPainter, so the look does not depend on the installed icon
// theme; backgrounds follow the palette, so a dark Plasma colour scheme works
// too. (Structure taken over from Pear Notes.)
namespace Theme {

// The symbols Pear Photos draws.
enum class Glyph {
    Library, Heart, HeartFilled, Video, Trash, Cloud, Folder, Gear, Refresh, Import, Export, Info, Back,
    Play, Pause, Move, Restore, SpeakerOn, SpeakerOff, Clock, Close, Duplicates, Compare, Undo, Slideshow, Forward
};

// The pear green of the application icon.
QColor pearGreen();

// Apple's blue for selections in the grid.
QColor selectionBlue();

// The highlight of the selected sidebar entry.
QColor selectionTint();

// Whether the current palette is dark.
bool isDark();

// Background of the sidebar (slightly darker than the content area).
QColor sidebarBackground();

// Background of the photo grid.
QColor contentBackground();

// Background of the viewer (black like Apple's).
QColor viewerBackground();

// Placeholder of a thumbnail that is not loaded yet.
QColor placeholder();

// Normal text.
QColor text();

// Secondary text (dates, counts).
QColor secondaryText();

// Hairline separators.
QColor separator();

// Draws a symbol centred in rect.
void paintGlyph(QPainter &painter, Glyph glyph, const QRectF &rect, const QColor &color);

// A symbol as icon (for buttons and menus).
QIcon icon(Glyph glyph, const QColor &color = QColor(), int size = 32);

// A date in the long form of the desktop language without the weekday ("21. August 2023").
QString longDate(const QDate &date);

// "0:42" or "1:02:03" for a duration in seconds.
QString formatDuration(double seconds);

} // namespace Theme

#endif // THEME_H
