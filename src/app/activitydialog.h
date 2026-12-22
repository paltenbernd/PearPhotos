// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ACTIVITYDIALOG_H
#define ACTIVITYDIALOG_H

#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <memory>

// "What is going on": the activity log (requests to the servers with result and duration, the
// progress of the library scan), updated every second. Opened by a click on the status line;
// it does not block the window (the browser cannot wait). The text can be copied.
class ActivityDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ActivityDialog(QWidget *parent = nullptr);
    ~ActivityDialog() override;

    // The shown text (tests).
    QString text() const;

    // The text of the activity log as shown (newest last).
    static QString logText();

public slots:
    // Shows the current state of the log.
    void refresh();

private slots:
    // Copies the text to the clipboard.
    void onCopy();

private:
    std::unique_ptr<QVBoxLayout> m_layout;
    std::unique_ptr<QLabel> m_summary;
    std::unique_ptr<QPlainTextEdit> m_text;
    std::unique_ptr<QDialogButtonBox> m_buttons;
    std::unique_ptr<QPushButton> m_copyButton;
    QTimer m_timer;
    QString m_shown;
};

#endif // ACTIVITYDIALOG_H
