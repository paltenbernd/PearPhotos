// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
#include "webplatform.h"
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QUrl>

#ifdef Q_OS_WASM
#include <emscripten.h>
#include <emscripten/val.h>
#include <string>

EM_JS_DEPS(pearphotos_platform, "$UTF8ToString");
#endif

// The folder whose content stays between visits.
QString WebPlatform::persistentDirectory()
{
#ifdef Q_OS_WASM
    return QStringLiteral("/pearphotos"); // mounted as IndexedDB file system by pearphotos-pre.js
#else
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/pearphotos-web");
#endif
}

// A folder for data needed only during the visit.
QString WebPlatform::temporaryDirectory()
{
#ifdef Q_OS_WASM
    return QStringLiteral("/tmp/pearphotos");
#else
    return QDir::tempPath() + QStringLiteral("/pearphotos-web");
#endif
}

// The address of the Nextcloud behind the proxy of the web server.
QString WebPlatform::nextcloudUrl()
{
#ifdef Q_OS_WASM
    const emscripten::val location = emscripten::val::global("location");
    const QString origin = QString::fromStdString(location["origin"].as<std::string>());
    QString path = QString::fromStdString(location["pathname"].as<std::string>());
    path = path.left(path.lastIndexOf(QLatin1Char('/')) + 1); // the folder of the page
    return origin + path + QStringLiteral("nextcloud");
#else
    const QString url = qEnvironmentVariable("PEARPHOTOS_NEXTCLOUD_URL");
    return url.isEmpty() ? QStringLiteral("http://localhost/pearphotos/nextcloud") : url;
#endif
}

// Saves the persistent folder into the IndexedDB of the browser.
void WebPlatform::persist()
{
#ifdef Q_OS_WASM
    MAIN_THREAD_ASYNC_EM_ASM({
        if (Module.pearphotosPersist)
            Module.pearphotosPersist();
    });
#endif
}

// Lets the thread of a worker really sleep while it has nothing to do.
void WebPlatform::keepThreadAsleep(QTimer &timer, QObject &worker)
{
#ifdef Q_OS_WASM
    timer.setParent(&worker);
    timer.setInterval(60000);
    timer.start();
#else
    Q_UNUSED(timer)
    Q_UNUSED(worker)
#endif
}

// Sets the title of the browser tab.
void WebPlatform::setTitle(const QString &title)
{
#ifdef Q_OS_WASM
    emscripten::val::global("document").set("title", title.toStdString());
#else
    Q_UNUSED(title)
#endif
}

// Offers a file as a download of the browser.
bool WebPlatform::offerDownload(const QString &path, const QString &name)
{
#ifdef Q_OS_WASM
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray data = file.readAll();
    const QByteArray fileName = name.toUtf8();
    // a copy of the bytes (the memory of WebAssembly is shared between the threads, a Blob
    // must not refer to it), then a click on a temporary link with the download attribute
    MAIN_THREAD_EM_ASM(
        {
            var bytes = HEAPU8.slice($0, $0 + $1);
            var url = URL.createObjectURL(new Blob([bytes], {type : 'application/octet-stream'}));
            var link = document.createElement('a');
            link.href = url;
            link.download = UTF8ToString($2);
            link.style.display = 'none';
            document.body.appendChild(link);
            link.click();
            document.body.removeChild(link);
            setTimeout(function() { URL.revokeObjectURL(url); }, 60000);
        },
        data.constData(), int(data.size()), fileName.constData());
    return true;
#else
    Q_UNUSED(path)
    Q_UNUSED(name)
    return false;
#endif
}
