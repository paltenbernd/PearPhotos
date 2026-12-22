// SPDX-License-Identifier: GPL-3.0-or-later
#include "activitydialog.h"
#include "network/activitylog.h"
#include <QClipboard>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QLocale>
#include <QScrollBar>

// Builds the dialog.
ActivityDialog::ActivityDialog(QWidget *parent)
    : QDialog(parent)
    , m_layout(std::make_unique<QVBoxLayout>())
    , m_summary(std::make_unique<QLabel>())
    , m_text(std::make_unique<QPlainTextEdit>())
    , m_buttons(std::make_unique<QDialogButtonBox>(QDialogButtonBox::Close))
    , m_copyButton(std::make_unique<QPushButton>(tr("Copy")))
{
    setWindowTitle(tr("What Is Going On"));
    resize(760, 520);
    m_summary->setWordWrap(true);
    m_text->setReadOnly(true);
    m_text->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_buttons->addButton(m_copyButton.get(), QDialogButtonBox::ActionRole);
    connect(m_copyButton.get(), &QPushButton::clicked, this, &ActivityDialog::onCopy);
    connect(m_buttons.get(), &QDialogButtonBox::rejected, this, &QDialog::reject);
    m_layout->addWidget(m_summary.get());
    m_layout->addWidget(m_text.get(), 1);
    m_layout->addWidget(m_buttons.get());
    setLayout(m_layout.get());
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, &ActivityDialog::refresh);
    m_timer.start();
    refresh();
}

// Destroys the parts (the layout knows them, but does not own them).
ActivityDialog::~ActivityDialog() = default;

// The shown text.
QString ActivityDialog::text() const
{
    return m_text->toPlainText();
}

// The text of the activity log.
QString ActivityDialog::logText()
{
    const QList<ActivityLog::Entry> entries = ActivityLog::entries();
    const QDateTime now = QDateTime::currentDateTime();
    QStringList lines;
    for (const ActivityLog::Entry &entry : entries) {
        QString line = entry.started.toString(QStringLiteral("HH:mm:ss  ")) + entry.what;
        if (entry.running) {
            line += QStringLiteral("  ... ") + tr("running for %1 s").arg(entry.started.secsTo(now));
        } else if (!entry.result.isEmpty()) {
            line += QStringLiteral("  -> ") + entry.result;
            if (entry.durationMs >= 0)
                line += QStringLiteral(" (") + QLocale().toString(entry.durationMs / 1000.0, 'f', 1)
                    + QStringLiteral(" s)");
        }
        lines.append(line);
    }
    return lines.join(QLatin1Char('\n'));
}

// Shows the current state of the log.
void ActivityDialog::refresh()
{
    const QList<ActivityLog::Entry> entries = ActivityLog::entries();
    int running = 0;
    int failed = 0;
    for (const ActivityLog::Entry &entry : entries) {
        if (entry.running)
            ++running;
        else if (entry.result.startsWith(QLatin1Char('4')) || entry.result.startsWith(QLatin1Char('5'))
                 || (!entry.result.isEmpty() && !entry.result.at(0).isDigit()))
            ++failed;
    }
    m_summary->setText(entries.isEmpty()
                           ? tr("Nothing has been requested from a server yet.")
                           : tr("Requests to the servers and the progress of reading, newest last. "
                                "Running now: %1; failed among the shown ones: %2.")
                                 .arg(running)
                                 .arg(failed));
    const QString text = logText();
    if (text == m_shown)
        return;
    const bool atEnd = m_text->verticalScrollBar()->value() >= m_text->verticalScrollBar()->maximum() - 2;
    m_shown = text;
    m_text->setPlainText(text);
    if (atEnd) // follows the newest entries unless the user scrolled up
        m_text->verticalScrollBar()->setValue(m_text->verticalScrollBar()->maximum());
}

// Copies the text to the clipboard.
void ActivityDialog::onCopy()
{
    QGuiApplication::clipboard()->setText(m_shown);
}
