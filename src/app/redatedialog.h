// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef REDATEDIALOG_H
#define REDATEDIALOG_H

#include <QDateTime>
#include <QDateTimeEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QVBoxLayout>
#include <memory>

// "Change Date and Time": asks for the new date and time of the earliest of the chosen media
// (the others are moved by the same amount). Shown with open(), never blocking: the web version
// cannot wait for a dialog.
class RedateDialog : public QDialog
{
    Q_OBJECT
public:
    // text: what is changed; current: the date and time shown at first.
    RedateDialog(const QString &text, const QDateTime &current, QWidget *parent = nullptr);
    ~RedateDialog() override;

    // The chosen date and time.
    QDateTime dateTime() const;

    // Sets the date and time (tests).
    void setDateTime(const QDateTime &dateTime);

private:
    std::unique_ptr<QVBoxLayout> m_layout;
    std::unique_ptr<QLabel> m_text;
    std::unique_ptr<QDateTimeEdit> m_edit;
    std::unique_ptr<QLabel> m_note;
    std::unique_ptr<QDialogButtonBox> m_buttons;
};

#endif // REDATEDIALOG_H
