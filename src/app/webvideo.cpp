// SPDX-License-Identifier: GPL-3.0-or-later
#include "webvideo.h"
#include <QApplication>
#include <QScreen>

#ifdef Q_OS_WASM
#include <emscripten.h>
#include <string>

EM_JS_DEPS(pearphotos_video, "$UTF8ToString");
#endif

namespace {

// Numbers the video elements (the viewer and the slide show each have one).
int g_elements = 0;

} // namespace

// Creates the player for the area.
WebVideo::WebVideo(QWidget &area, QObject *parent)
    : QObject(parent)
    , m_area(&area)
    , m_id("pearphotos-video-" + QByteArray::number(++g_elements))
{
    m_poll.setInterval(150);
    connect(&m_poll, &QTimer::timeout, this, &WebVideo::onPoll);
}

// Removes the video.
WebVideo::~WebVideo()
{
    stop();
}

// Plays a video file.
void WebVideo::play(const QString &path, bool autoplay)
{
    stop();
#ifdef Q_OS_WASM
    const QByteArray file = path.toUtf8();
    const QByteArray &id = m_id;
    // the bytes as a Blob (the file lies in the memory of the tab), shown by a video element
    // of the browser with its own controls; "playsinline": no full screen of its own on the iPad
    EM_ASM(
        {
            var path = UTF8ToString($0);
            var video = document.createElement('video');
            video.id = UTF8ToString($1);
            video.controls = true;
            video.playsInline = true;
            video.setAttribute("playsinline", "");
            video.preload = 'auto';
            video.style.position = 'fixed';
            video.style.zIndex = '10';
            video.style.background = 'black';
            video.style.display = 'none';
            var bytes = FS.readFile(path);
            var lower = path.toLowerCase();
            var type = lower.endsWith('.mov') ? 'video/quicktime' : (lower.endsWith('.webm') ? 'video/webm' : 'video/mp4');
            video.src = URL.createObjectURL(new Blob([bytes], {type : type}));
            document.body.appendChild(video);
        },
        file.constData(), id.constData());
    m_element = emscripten::val::global("document").call<emscripten::val>("getElementById", m_id.toStdString());
    m_active = true;
    m_endReported = false;
    onPoll(); // in place at once
    if (autoplay) {
        // the browser may refuse to start without a tap: then its controls stay for the user
        EM_ASM(
            {
                var video = document.getElementById(UTF8ToString($0));
                if (video) {
                    var started = video.play();
                    if (started && started.catch)
                        started.catch(function() {});
                }
            },
            id.constData());
    }
    m_poll.start();
#else
    Q_UNUSED(path)
    Q_UNUSED(autoplay)
#endif
}

// Stops and removes the video.
void WebVideo::stop()
{
    m_poll.stop();
    if (!m_active)
        return;
    m_active = false;
#ifdef Q_OS_WASM
    const QByteArray &id = m_id;
    EM_ASM(
        {
            var video = document.getElementById(UTF8ToString($0));
            if (video) {
                video.pause();
                var source = video.src;
                video.removeAttribute('src');
                video.load();
                video.remove();
                if (source)
                    URL.revokeObjectURL(source);
            }
        },
        id.constData());
    m_element = emscripten::val::null();
#endif
}

// Play or pause.
void WebVideo::togglePlay()
{
#ifdef Q_OS_WASM
    if (!m_active || m_element.isNull())
        return;
    if (m_element["paused"].as<bool>())
        m_element.call<emscripten::val>("play").call<void>("catch", emscripten::val::global("Function").new_());
    else
        m_element.call<void>("pause");
#endif
}

// Whether a video is loaded.
bool WebVideo::isActive() const
{
    return m_active;
}

// Keeps the element on the widget and reports its end or errors.
void WebVideo::onPoll()
{
#ifdef Q_OS_WASM
    if (!m_active || m_element.isNull())
        return;
    emscripten::val style = m_element["style"];
    // hidden while the area is not shown or a menu or dialog of the window lies above it
    const bool shown = m_area && m_area->isVisible() && !QApplication::activePopupWidget()
        && (!QApplication::activeModalWidget() || QApplication::activeModalWidget() == m_area->window());
    if (!shown) {
        style.set("display", std::string("none"));
        return;
    }
    // the page position of the area: Qt's screen is the element "screen" of the page
    const QPoint global = m_area->mapToGlobal(QPoint(0, 0));
    const QRect screen = m_area->screen() ? m_area->screen()->geometry() : QRect();
    const emscripten::val container = emscripten::val::global("document").call<emscripten::val>(
        "getElementById", std::string("screen"));
    double left = 0;
    double top = 0;
    if (!container.isNull()) {
        const emscripten::val rect = container.call<emscripten::val>("getBoundingClientRect");
        left = rect["left"].as<double>();
        top = rect["top"].as<double>();
    }
    style.set("left", std::to_string(left + global.x() - screen.x()) + "px");
    style.set("top", std::to_string(top + global.y() - screen.y()) + "px");
    style.set("width", std::to_string(m_area->width()) + "px");
    style.set("height", std::to_string(m_area->height()) + "px");
    style.set("display", std::string("block"));
    const emscripten::val error = m_element["error"];
    if (!error.isNull() && !error.isUndefined()) {
        const int code = error["code"].as<int>();
        stop();
        emit failed(code == 4 ? tr("This browser cannot play the format of this video.")
                              : tr("The browser cannot play this video (error %1).").arg(code));
        return;
    }
    if (m_element["ended"].as<bool>() && !m_endReported) {
        m_endReported = true;
        emit ended();
    }
#endif
}
