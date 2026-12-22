#include "propertiesdialog.h"
#include "theme.h"
#include <QLocale>
#include <QMimeDatabase>
#include <QPushButton>

// Shows the properties of an item.
PropertiesDialog::PropertiesDialog(const MediaItem &item, const QSize &dimensions, QWidget *parent)
    : QDialog(parent)
    , m_itemId(item.id)
    , m_layout(std::make_unique<QVBoxLayout>())
    , m_form(std::make_unique<QFormLayout>())
    , m_buttons(std::make_unique<QDialogButtonBox>(QDialogButtonBox::Close))
{
    setWindowTitle(tr("Properties of %1").arg(item.fileName));
    const QLocale locale;
    m_name = makeValue(item.fileName);
    m_taken = makeValue(item.created.isValid() ? locale.toString(item.created.toLocalTime(), QLocale::LongFormat)
                                               : tr("unknown"));
    m_size = makeValue(item.size > 0 ? tr("%1 (%2 bytes)")
                                           .arg(locale.formattedDataSize(item.size), locale.toString(item.size))
                                     : tr("unknown"));
    QString pixels = tr("unknown");
    if (!dimensions.isEmpty()) {
        pixels = QStringLiteral("%1 × %2").arg(dimensions.width()).arg(dimensions.height());
        if (!item.isVideo()) // megapixels, as cameras state them
            pixels += QStringLiteral(" (%1 MP)").arg(locale.toString(dimensions.width() * double(dimensions.height()) / 1e6,
                                                                    'f', 1));
    }
    m_dimensions = makeValue(pixels);
    const QMimeType mime = QMimeDatabase().mimeTypeForFile(item.fileName, QMimeDatabase::MatchExtension);
    QString type = mime.isDefault() ? (item.isVideo() ? tr("Video") : tr("Photo")) : mime.comment();
    const QString suffix = item.fileName.section(QLatin1Char('.'), -1).toUpper();
    if (!suffix.isEmpty() && item.fileName.contains(QLatin1Char('.')) && !type.contains(suffix, Qt::CaseInsensitive))
        type += QStringLiteral(" (") + suffix + QLatin1Char(')');
    m_type = makeValue(type);
    m_place = makeValue(tr("is determined ..."));
    m_place->setTextFormat(Qt::RichText);
    m_place->setOpenExternalLinks(true);
    m_place->setTextInteractionFlags(Qt::TextBrowserInteraction);

    m_form->setRowWrapPolicy(QFormLayout::DontWrapRows);
    m_form->setLabelAlignment(Qt::AlignRight);
    m_form->setHorizontalSpacing(14);
    m_form->setVerticalSpacing(8);
    m_form->addRow(tr("Name:"), m_name.get());
    m_form->addRow(tr("Taken:"), m_taken.get());
    m_form->addRow(tr("Size:"), m_size.get());
    m_form->addRow(tr("Dimensions:"), m_dimensions.get());
    if (item.isVideo()) {
        m_length = makeValue(item.duration > 0 ? Theme::formatDuration(item.duration) : tr("unknown"));
        m_form->addRow(tr("Length:"), m_length.get());
    }
    m_form->addRow(tr("Type:"), m_type.get());
    m_form->addRow(tr("Place:"), m_place.get());
    m_layout->addLayout(m_form.get());
    m_layout->addSpacing(8);
    m_layout->addWidget(m_buttons.get());
    m_layout->setSizeConstraint(QLayout::SetFixedSize);
    setLayout(m_layout.get());
    connect(m_buttons.get(), &QDialogButtonBox::rejected, this, &PropertiesDialog::reject);
}

// Frees the parts (layouts before the widgets they hold).
PropertiesDialog::~PropertiesDialog() = default;

// The item shown.
qint64 PropertiesDialog::itemId() const
{
    return m_itemId;
}

// Where the item was taken.
void PropertiesDialog::setLocation(bool found, double latitude, double longitude, const QString &error)
{
    if (found)
        m_place->setText(placeText(latitude, longitude).toHtmlEscaped() + QStringLiteral("<br><a href=\"")
                         + mapUrl(latitude, longitude).toHtmlEscaped() + QStringLiteral("\">") + tr("Show on OpenStreetMap")
                         + QStringLiteral("</a>"));
    else if (!error.isEmpty())
        m_place->setText(tr("unknown (%1)").arg(error).toHtmlEscaped());
    else
        m_place->setText(tr("not stored in the file").toHtmlEscaped());
}

// The shown text of a row.
QString PropertiesDialog::text(const QString &row) const
{
    const QLabel *label = row == QLatin1String("name")         ? m_name.get()
                          : row == QLatin1String("taken")      ? m_taken.get()
                          : row == QLatin1String("size")       ? m_size.get()
                          : row == QLatin1String("dimensions") ? m_dimensions.get()
                          : row == QLatin1String("length")     ? m_length.get()
                          : row == QLatin1String("type")       ? m_type.get()
                          : row == QLatin1String("place")      ? m_place.get()
                                                               : nullptr;
    return label ? label->text() : QString();
}

// A place as text.
QString PropertiesDialog::placeText(double latitude, double longitude)
{
    const QLocale locale;
    const QString north = latitude >= 0 ? tr("N", "north") : tr("S", "south");
    const QString east = longitude >= 0 ? tr("E", "east") : tr("W", "west");
    return QStringLiteral("%1° %2, %3° %4")
        .arg(locale.toString(qAbs(latitude), 'f', 5), north, locale.toString(qAbs(longitude), 'f', 5), east);
}

// The OpenStreetMap address of a place.
QString PropertiesDialog::mapUrl(double latitude, double longitude)
{
    const QString lat = QString::number(latitude, 'f', 6);
    const QString lon = QString::number(longitude, 'f', 6);
    return QStringLiteral("https://www.openstreetmap.org/?mlat=%1&mlon=%2#map=16/%1/%2").arg(lat, lon);
}

// A selectable label for a value.
std::unique_ptr<QLabel> PropertiesDialog::makeValue(const QString &text)
{
    auto label = std::make_unique<QLabel>(text);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setWordWrap(true);
    label->setMinimumWidth(260);
    label->setMaximumWidth(420);
    return label;
}
