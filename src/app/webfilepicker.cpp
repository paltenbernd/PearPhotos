// SPDX-License-Identifier: GPL-3.0-or-later
#include "webfilepicker.h"
#include <QDir>
#include <QPointer>

#ifdef Q_OS_WASM
#include <emscripten.h>
#include <emscripten/bind.h>

EM_JS_DEPS(pearphotos_picker, "$UTF8ToString");
#endif

namespace {

// The picker that waits for the browser (the browser calls back into a plain function).
QPointer<WebFilePicker> g_waiting;

#ifdef Q_OS_WASM
// Called by the browser when the chosen files are in the memory of the tab.
void filesPicked(int count)
{
    if (g_waiting)
        QMetaObject::invokeMethod(g_waiting.data(), "onFilesArrived", Qt::QueuedConnection, Q_ARG(int, count));
}
#endif

} // namespace

#ifdef Q_OS_WASM
EMSCRIPTEN_BINDINGS(pearphotos_picker)
{
    emscripten::function("pearphotosFilesPicked", &filesPicked);
}
#endif

// Creates the picker.
WebFilePicker::WebFilePicker(QObject *parent)
    : QObject(parent)
{
}

// Opens the selection.
void WebFilePicker::pick(const QString &directory, QWidget *dialogParent)
{
#ifdef Q_OS_WASM
    Q_UNUSED(dialogParent)
    m_directory = directory;
    QDir(directory).removeRecursively(); // the files of the last import are no longer needed
    QDir().mkpath(directory);
    g_waiting = this;
    const QByteArray target = directory.toUtf8();
    // the click on a hidden file input must happen now, while the click of the user is handled
    EM_ASM(
        {
            var folder = UTF8ToString($0);
            var input = document.createElement('input');
            input.type = 'file';
            input.multiple = true;
            input.accept = 'image/*,video/*,.heic,.heif,.dng';
            input.style.display = 'none';
            document.body.appendChild(input);
            input.addEventListener('cancel', function() { input.remove(); });
            input.addEventListener('change', function() {
                var files = Array.from(input.files || []);
                var written = 0;
                var copy = function(index) {
                    if (index >= files.length) {
                        input.remove();
                        if (written > 0)
                            Module.pearphotosFilesPicked(written);
                        return;
                    }
                    files[index].arrayBuffer().then(function(buffer) {
                        try {
                            FS.writeFile(folder + '/' + files[index].name.split('/').join('_'), new Uint8Array(buffer));
                            ++written;
                        } catch (error) {
                            console.warn('Pear Photos: ' + files[index].name + ': ' + error);
                        }
                        copy(index + 1);
                    }).catch(function() { copy(index + 1); });
                };
                copy(0);
            });
            input.click();
        },
        target.constData());
#else
    // outside the browser the window uses the file dialog of Qt itself
    Q_UNUSED(directory)
    Q_UNUSED(dialogParent)
#endif
}

// The browser has copied the files.
void WebFilePicker::onFilesArrived(int count)
{
    if (count <= 0 || m_directory.isEmpty())
        return;
    QStringList files;
    const QFileInfoList entries = QDir(m_directory).entryInfoList(QDir::Files, QDir::Name);
    for (const QFileInfo &entry : entries)
        files.append(entry.absoluteFilePath());
    if (!files.isEmpty())
        emit picked(files);
}
