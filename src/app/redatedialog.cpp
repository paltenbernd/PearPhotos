// SPDX-License-Identifier: GPL-3.0-or-later
#include "redatedialog.h"
#include <QPushButton>

// Builds the dialog.
RedateDialog::RedateDialog(const QString &text, const QDateTime &current, QWidget *parent)
    : QDialog(parent)
    , m_layout(std::make_unique<QVBoxLayout>())
    , m_text(std::make_unique<QLabel>(text))
    , m_edit(std::make_unique<QDateTimeEdit>(current))
    , m_note(std::make_unique<QLabel>(
          tr("The date is written into the files (EXIF for photos, the movie header for videos) and "
             "set as the file time, so that Nextcloud and the apps on the phone show it as well. "
             "Nextcloud keeps the previous version of each file.")))
    , m_buttons(std::make_unique<QDialogButtonBox>(QDialogButtonBox::Ok | QDialogButtonBox::Cancel))
{
    setWindowTitle(tr("Change Date and Time"));
    m_text->setWordWrap(true);
    m_edit->setCalendarPopup(true);
    m_edit->setDisplayFormat(QStringLiteral("dd.MM.yyyy HH:mm:ss"));
    m_note->setWordWrap(true);
    m_note->setStyleSheet(QStringLiteral("color: palette(mid);"));
    m_buttons->button(QDialogButtonBox::Ok)->setText(tr("Change"));
    connect(m_buttons.get(), &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons.get(), &QDialogButtonBox::rejected, this, &QDialog::reject);
    m_layout->addWidget(m_text.get());
    m_layout->addWidget(m_edit.get());
    m_layout->addWidget(m_note.get());
    m_layout->addWidget(m_buttons.get());
    setLayout(m_layout.get());
}

// Destroys the parts (the layout knows them, but does not own them).
RedateDialog::~RedateDialog() = default;

// The chosen date and time.
QDateTime RedateDialog::dateTime() const
{
    return m_edit->dateTime();
}

// Sets the date and time.
void RedateDialog::setDateTime(const QDateTime &dateTime)
{
    m_edit->setDateTime(dateTime);
}
