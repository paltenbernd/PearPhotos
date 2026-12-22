// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
#ifndef WEBPLATFORM_H
#define WEBPLATFORM_H

#include <QObject>
#include <QString>
#include <QTimer>

// The web version of Pear Photos (WebAssembly in the browser, or CONFIG+=web_ui on the
// desktop to try its user interface): only Nextcloud online, reached through the proxy of
// the web server that serves the page (the browser may only talk to its own address).
//
// In the browser:
// - /pearphotos is kept in the IndexedDB of the browser between visits (index, settings,
//   thumbnails; packaging/wasm/pearphotos-pre.js mounts and loads it before the program
//   starts, persist() saves it),
// - everything else (originals for the viewer, transfers) lives in the memory of the tab,
// - the passwords are encrypted with a key of the WebCrypto API (storage/keyring_web.cpp).
namespace WebPlatform {

// Whether this is the web version.
constexpr bool isWeb()
{
#ifdef PEARPHOTOS_WEB
    return true;
#else
    return false;
#endif
}

// The folder whose content stays between visits (index, settings, thumbnails).
QString persistentDirectory();

// A folder for data needed only during the visit (originals for the viewer, transfers).
QString temporaryDirectory();

// The address of the Nextcloud behind the proxy of the web server: the folder of the page
// plus "nextcloud" (e.g. https://photos.example.org/pearphotos/nextcloud). On the desktop
// (web_ui) from the environment variable PEARPHOTOS_NEXTCLOUD_URL.
QString nextcloudUrl();

// Saves the persistent folder into the IndexedDB of the browser (in the background; the
// page also does it when it is hidden or closed). No effect outside the browser.
void persist();

// Lets the thread of a worker really sleep while it has nothing to do (browser only): Qt 6.12
// for WebAssembly waits without end in an idle thread with an overflowing time limit, so the
// thread checks again and again without a break (one CPU core per thread). A timer that runs
// once a minute gives the wait a finite limit. timer becomes a child of worker and moves into
// its thread with it; call this before worker->moveToThread().
void keepThreadAsleep(QTimer &timer, QObject &worker);

// Sets the title of the browser tab. No effect outside the browser.
void setTitle(const QString &title);

// Offers a file to the user as a download of the browser under the given name (the file
// may be removed afterwards). Returns false if it cannot be read. Outside the browser: false.
bool offerDownload(const QString &path, const QString &name);

} // namespace WebPlatform

#endif // WEBPLATFORM_H
