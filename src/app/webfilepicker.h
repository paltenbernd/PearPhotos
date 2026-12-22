// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef WEBFILEPICKER_H
#define WEBFILEPICKER_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QWidget>

// Lets the user choose photos and videos to import in the browser (several at once): the file
// selection of the browser opens, the chosen files are copied into a folder in the memory of the
// tab and handed over as paths there. Never blocks: picked() follows when the user has chosen.
// (Outside the browser the window uses the file dialog of Qt; pick() does nothing there.)
class WebFilePicker : public QObject
{
    Q_OBJECT
public:
    // Creates the picker.
    explicit WebFilePicker(QObject *parent = nullptr);

    // Opens the selection; the files are copied into directory (browser only).
    void pick(const QString &directory, QWidget *dialogParent);

signals:
    // The chosen files (not emitted when nothing was chosen).
    void picked(const QStringList &files);

private slots:
    // The browser has copied count files into the directory.
    void onFilesArrived(int count);

private:
    QString m_directory;
};

#endif // WEBFILEPICKER_H
