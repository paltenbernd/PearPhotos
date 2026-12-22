#include "theme.h"
#include <QApplication>
#include <QPainterPath>
#include <QPalette>
#include <QLocale>
#include <QPixmap>
#include <QRegularExpression>

// The pear green of the application icon.
QColor Theme::pearGreen()
{
    return QColor(0x4C, 0xB9, 0x44);
}

// Apple's blue for selections in the grid.
QColor Theme::selectionBlue()
{
    return QColor(0x0A, 0x84, 0xFF);
}

// The highlight of the selected sidebar entry.
QColor Theme::selectionTint()
{
    return isDark() ? QColor(0x2F, 0x5A, 0x2C) : QColor(0xD9, 0xF0, 0xD5);
}

// Whether the current palette is dark.
bool Theme::isDark()
{
    return QApplication::palette().color(QPalette::Window).lightness() < 128;
}

// Background of the sidebar.
QColor Theme::sidebarBackground()
{
    return isDark() ? QColor(0x2A, 0x2A, 0x2C) : QColor(0xEE, 0xEE, 0xF0);
}

// Background of the photo grid.
QColor Theme::contentBackground()
{
    return isDark() ? QColor(0x1E, 0x1E, 0x1E) : QColor(0xFF, 0xFF, 0xFF);
}

// Background of the viewer.
QColor Theme::viewerBackground()
{
    return isDark() ? QColor(0x0F, 0x0F, 0x0F) : QColor(0xF5, 0xF5, 0xF7);
}

// Placeholder of a thumbnail.
QColor Theme::placeholder()
{
    return isDark() ? QColor(0x33, 0x33, 0x36) : QColor(0xE8, 0xE8, 0xEB);
}

// Normal text.
QColor Theme::text()
{
    return isDark() ? QColor(0xEB, 0xEB, 0xF0) : QColor(0x1D, 0x1D, 0x1F);
}

// Secondary text.
QColor Theme::secondaryText()
{
    return isDark() ? QColor(0x98, 0x98, 0x9F) : QColor(0x86, 0x86, 0x8B);
}

// Hairline separators.
QColor Theme::separator()
{
    return isDark() ? QColor(0x3A, 0x3A, 0x3C) : QColor(0xDE, 0xDE, 0xE1);
}

// Draws a symbol centred in rect (designed on a 24x24 grid).
void Theme::paintGlyph(QPainter &painter, Glyph glyph, const QRectF &rect, const QColor &color)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal side = qMin(rect.width(), rect.height());
    painter.translate(rect.center().x() - side / 2, rect.center().y() - side / 2);
    painter.scale(side / 24.0, side / 24.0);
    painter.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);

    switch (glyph) {
    case Glyph::Library: {
        painter.drawRoundedRect(QRectF(3.5, 6.5, 14, 13), 2.5, 2.5);
        painter.drawLine(QPointF(6.5, 4), QPointF(18.5, 4));
        painter.drawLine(QPointF(20.5, 6.5), QPointF(20.5, 16.5));
        QPainterPath hills;
        hills.moveTo(4.5, 17.5);
        hills.lineTo(9, 13);
        hills.lineTo(12, 15.5);
        hills.lineTo(14, 13.5);
        hills.lineTo(16.5, 16);
        painter.drawPath(hills);
        painter.drawEllipse(QPointF(13, 10), 1.3, 1.3);
        break;
    }
    case Glyph::Heart:
    case Glyph::HeartFilled: {
        QPainterPath heart;
        heart.moveTo(12, 20);
        heart.cubicTo(4, 14.5, 2.5, 10.5, 4.5, 7.5);
        heart.cubicTo(6.5, 4.5, 10.5, 5, 12, 8);
        heart.cubicTo(13.5, 5, 17.5, 4.5, 19.5, 7.5);
        heart.cubicTo(21.5, 10.5, 20, 14.5, 12, 20);
        if (glyph == Glyph::HeartFilled)
            painter.setBrush(color);
        painter.drawPath(heart);
        break;
    }
    case Glyph::Video: {
        painter.drawRoundedRect(QRectF(3, 6.5, 12.5, 11), 2.5, 2.5);
        QPainterPath lens;
        lens.moveTo(15.5, 10.5);
        lens.lineTo(21, 7.5);
        lens.lineTo(21, 16.5);
        lens.lineTo(15.5, 13.5);
        painter.drawPath(lens);
        break;
    }
    case Glyph::Trash: {
        painter.drawLine(QPointF(4.5, 6.5), QPointF(19.5, 6.5));
        painter.drawLine(QPointF(9.5, 6.5), QPointF(10, 4));
        painter.drawLine(QPointF(10, 4), QPointF(14, 4));
        painter.drawLine(QPointF(14, 4), QPointF(14.5, 6.5));
        QPainterPath can;
        can.moveTo(6.5, 6.5);
        can.lineTo(7.5, 20);
        can.lineTo(16.5, 20);
        can.lineTo(17.5, 6.5);
        painter.drawPath(can);
        painter.drawLine(QPointF(10.2, 10), QPointF(10.5, 16.5));
        painter.drawLine(QPointF(13.8, 10), QPointF(13.5, 16.5));
        break;
    }
    case Glyph::Cloud:
    case Glyph::Move: {
        QPainterPath cloud;
        cloud.moveTo(7, 18);
        cloud.cubicTo(3, 18, 3, 12, 7, 12);
        cloud.cubicTo(7, 7, 14, 6, 15.5, 10);
        cloud.cubicTo(19.5, 9, 21.5, 13, 19.5, 15.5);
        cloud.cubicTo(21, 18, 18, 18, 18, 18);
        cloud.closeSubpath();
        painter.drawPath(cloud);
        if (glyph == Glyph::Move) {
            painter.drawLine(QPointF(12.5, 16), QPointF(12.5, 11));
            painter.drawLine(QPointF(10.3, 13.2), QPointF(12.5, 11));
            painter.drawLine(QPointF(14.7, 13.2), QPointF(12.5, 11));
        }
        break;
    }
    case Glyph::Folder: {
        QPainterPath folder;
        folder.moveTo(3.5, 7);
        folder.lineTo(3.5, 18.5);
        folder.lineTo(20.5, 18.5);
        folder.lineTo(20.5, 8.5);
        folder.lineTo(11.5, 8.5);
        folder.lineTo(9.5, 6);
        folder.lineTo(4.5, 6);
        folder.closeSubpath();
        painter.drawPath(folder);
        break;
    }
    case Glyph::Gear: {
        painter.drawEllipse(QPointF(12, 12), 3, 3);
        for (int i = 0; i < 8; ++i) {
            painter.save();
            painter.translate(12, 12);
            painter.rotate(i * 45);
            painter.drawLine(QPointF(0, -6.2), QPointF(0, -8.8));
            painter.restore();
        }
        painter.drawEllipse(QPointF(12, 12), 6.2, 6.2);
        break;
    }
    case Glyph::Refresh: {
        painter.drawArc(QRectF(5, 5, 14, 14), 30 * 16, 300 * 16);
        QPainterPath head;
        head.moveTo(18.8, 4.5);
        head.lineTo(18.8, 9);
        head.lineTo(14.3, 9);
        painter.drawPath(head);
        break;
    }
    case Glyph::Undo: { // an arrow bending back to the left
        QPainterPath path;
        path.moveTo(6, 10);
        path.lineTo(15, 10);
        path.cubicTo(21, 10, 21, 19, 15, 19);
        path.lineTo(9, 19);
        painter.drawPath(path);
        painter.drawLine(QPointF(6, 10), QPointF(10, 6));
        painter.drawLine(QPointF(6, 10), QPointF(10, 14));
        break;
    }
    case Glyph::Import: {
        painter.drawLine(QPointF(12, 4), QPointF(12, 15));
        painter.drawLine(QPointF(8, 11), QPointF(12, 15));
        painter.drawLine(QPointF(16, 11), QPointF(12, 15));
        painter.drawLine(QPointF(5, 19.5), QPointF(19, 19.5));
        break;
    }
    case Glyph::Export: {
        painter.drawLine(QPointF(12, 3.5), QPointF(12, 14));
        painter.drawLine(QPointF(8.5, 7), QPointF(12, 3.5));
        painter.drawLine(QPointF(15.5, 7), QPointF(12, 3.5));
        QPainterPath box;
        box.moveTo(9, 10);
        box.lineTo(6, 10);
        box.lineTo(6, 20);
        box.lineTo(18, 20);
        box.lineTo(18, 10);
        box.lineTo(15, 10);
        painter.drawPath(box);
        break;
    }
    case Glyph::Info: {
        painter.drawEllipse(QPointF(12, 12), 8.5, 8.5);
        painter.drawLine(QPointF(12, 11), QPointF(12, 16.5));
        painter.setBrush(color);
        painter.drawEllipse(QPointF(12, 7.8), 0.6, 0.6);
        break;
    }
    case Glyph::Back: {
        painter.drawLine(QPointF(15, 5), QPointF(8, 12));
        painter.drawLine(QPointF(8, 12), QPointF(15, 19));
        break;
    }
    case Glyph::Forward: {
        painter.drawLine(QPointF(9, 5), QPointF(16, 12));
        painter.drawLine(QPointF(16, 12), QPointF(9, 19));
        break;
    }
    case Glyph::Play: {
        QPainterPath triangle;
        triangle.moveTo(8, 5);
        triangle.lineTo(19, 12);
        triangle.lineTo(8, 19);
        triangle.closeSubpath();
        painter.setBrush(color);
        painter.drawPath(triangle);
        break;
    }
    case Glyph::Pause: {
        painter.setBrush(color);
        painter.drawRoundedRect(QRectF(7, 5, 3, 14), 1, 1);
        painter.drawRoundedRect(QRectF(14, 5, 3, 14), 1, 1);
        break;
    }
    case Glyph::Restore: {
        painter.drawArc(QRectF(5, 5, 14, 14), 120 * 16, 300 * 16);
        QPainterPath head;
        head.moveTo(5.2, 4.5);
        head.lineTo(5.5, 9.2);
        head.lineTo(10, 8.6);
        painter.drawPath(head);
        break;
    }
    case Glyph::SpeakerOn:
    case Glyph::SpeakerOff: {
        QPainterPath speaker;
        speaker.moveTo(4, 9.5);
        speaker.lineTo(7.5, 9.5);
        speaker.lineTo(12, 5.5);
        speaker.lineTo(12, 18.5);
        speaker.lineTo(7.5, 14.5);
        speaker.lineTo(4, 14.5);
        speaker.closeSubpath();
        painter.drawPath(speaker);
        if (glyph == Glyph::SpeakerOn) {
            painter.drawArc(QRectF(11, 8.5, 6, 7), -60 * 16, 120 * 16);
            painter.drawArc(QRectF(11, 5.5, 10, 13), -60 * 16, 120 * 16);
        } else {
            painter.drawLine(QPointF(15, 9.5), QPointF(20, 14.5));
            painter.drawLine(QPointF(20, 9.5), QPointF(15, 14.5));
        }
        break;
    }
    case Glyph::Clock: {
        painter.drawEllipse(QPointF(12, 12), 8.5, 8.5);
        painter.drawLine(QPointF(12, 12), QPointF(12, 7));
        painter.drawLine(QPointF(12, 12), QPointF(15.5, 14));
        break;
    }
    case Glyph::Close: {
        painter.drawLine(QPointF(6, 6), QPointF(18, 18));
        painter.drawLine(QPointF(18, 6), QPointF(6, 18));
        break;
    }
    case Glyph::Compare: { // two photos side by side with "=" between them
        painter.drawRoundedRect(QRectF(2.5, 6.5, 7.5, 11), 1.5, 1.5);
        painter.drawRoundedRect(QRectF(14, 6.5, 7.5, 11), 1.5, 1.5);
        painter.drawLine(QPointF(11.2, 10.5), QPointF(12.8, 10.5));
        painter.drawLine(QPointF(11.2, 13.5), QPointF(12.8, 13.5));
        break;
    }
    case Glyph::Slideshow: { // a screen with a play triangle
        painter.drawRoundedRect(QRectF(2.5, 4.5, 19, 15), 2, 2);
        QPainterPath triangle;
        triangle.moveTo(10, 8.5);
        triangle.lineTo(15.5, 12);
        triangle.lineTo(10, 15.5);
        triangle.closeSubpath();
        painter.drawPath(triangle);
        break;
    }
    case Glyph::Duplicates: { // two photos, one behind the other
        painter.drawRoundedRect(QRectF(3.5, 8.5, 12, 11), 2, 2);
        QPainterPath back;
        back.moveTo(7.5, 8.5);
        back.lineTo(7.5, 6.5);
        back.quadTo(7.5, 4.5, 9.5, 4.5);
        back.lineTo(18.5, 4.5);
        back.quadTo(20.5, 4.5, 20.5, 6.5);
        back.lineTo(20.5, 13.5);
        back.quadTo(20.5, 15.5, 18.5, 15.5);
        back.lineTo(15.5, 15.5);
        painter.drawPath(back);
        break;
    }
    }
    painter.restore();
}

// A symbol as icon.
QIcon Theme::icon(Glyph glyph, const QColor &color, int size)
{
    const QColor used = color.isValid() ? color : text();
    QIcon result;
    for (int scale : {1, 2}) {
        QPixmap pixmap(size * scale, size * scale);
        pixmap.setDevicePixelRatio(scale);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        paintGlyph(painter, glyph, QRectF(0, 0, size, size), used);
        painter.end();
        result.addPixmap(pixmap);
    }
    QPixmap disabled(size, size);
    disabled.fill(Qt::transparent);
    QPainter painter(&disabled);
    paintGlyph(painter, glyph, QRectF(0, 0, size, size), secondaryText());
    painter.end();
    result.addPixmap(disabled, QIcon::Disabled);
    return result;
}

// "0:42" or "1:02:03" for a duration in seconds.
QString Theme::formatDuration(double seconds)
{
    const int total = qMax(0, int(seconds + 0.5));
    const int hours = total / 3600;
    const int minutes = (total / 60) % 60;
    const int secs = total % 60;
    if (hours > 0)
        return QStringLiteral("%1:%2:%3").arg(hours).arg(minutes, 2, 10, QLatin1Char('0')).arg(secs, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(minutes).arg(secs, 2, 10, QLatin1Char('0'));
}

// A date in the long form of the desktop language without the weekday.
QString Theme::longDate(const QDate &date)
{
    const QLocale locale;
    QString format = locale.dateFormat(QLocale::LongFormat);
    static const QRegularExpression weekday(QStringLiteral("d{4}[,.]?\\s*"));
    format.remove(weekday);
    return locale.toString(date, format.trimmed());
}
