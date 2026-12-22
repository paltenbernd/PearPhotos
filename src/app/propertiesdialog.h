#ifndef PROPERTIESDIALOG_H
#define PROPERTIESDIALOG_H

#include "model/mediaitem.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QSize>
#include <QVBoxLayout>
#include <memory>

// "Properties" of a photo or video: name, date taken, size, dimensions,
// length, file type and where it was taken. The place is filled in when it
// is known (it is read from the original, which may have to be loaded).
class PropertiesDialog : public QDialog
{
    Q_OBJECT
public:
    // Shows the properties of item; dimensions: the size of the picture (empty = unknown).
    PropertiesDialog(const MediaItem &item, const QSize &dimensions, QWidget *parent = nullptr);
    ~PropertiesDialog() override;

    // The item shown.
    qint64 itemId() const;

    // Where the item was taken (found: false if the file has no location; error: why it is not known).
    void setLocation(bool found, double latitude, double longitude, const QString &error);

    // The shown text of a row (for tests): "name", "taken", "size", "dimensions", "length", "type", "place".
    QString text(const QString &row) const;

    // A place as text, e.g. "50.11090° N, 8.68210° E" (numbers in the format of the desktop language).
    static QString placeText(double latitude, double longitude);

    // The OpenStreetMap address of a place.
    static QString mapUrl(double latitude, double longitude);

private:
    // A selectable label for a value.
    std::unique_ptr<QLabel> makeValue(const QString &text);

    qint64 m_itemId = 0;
    std::unique_ptr<QVBoxLayout> m_layout;
    std::unique_ptr<QFormLayout> m_form;
    std::unique_ptr<QLabel> m_name;
    std::unique_ptr<QLabel> m_taken;
    std::unique_ptr<QLabel> m_size;
    std::unique_ptr<QLabel> m_dimensions;
    std::unique_ptr<QLabel> m_length; // videos only
    std::unique_ptr<QLabel> m_type;
    std::unique_ptr<QLabel> m_place;
    std::unique_ptr<QDialogButtonBox> m_buttons;
};

#endif // PROPERTIESDIALOG_H
