// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef WEBVIDEO_H
#define WEBVIDEO_H

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QWidget>

#ifdef Q_OS_WASM
#include <emscripten/val.h>
#endif

// Plays a video in the browser with an HTML video element of the browser itself, laid exactly
// over a widget of the window (web version only). Qt Multimedia draws the frames itself there,
// which fails in Safari/WebKit (every browser on the iPad: sound without picture), and the
// browser only lets a video start right after a tap. The element of the browser has neither
// problem: its own controls start it, and Safari also plays HEVC videos of the iPhone.
// The element follows the widget (position, size, visibility) and hides while a menu or dialog
// of the window lies above it.
class WebVideo : public QObject
{
    Q_OBJECT
public:
    // area: the widget the video covers.
    explicit WebVideo(QWidget &area, QObject *parent = nullptr);
    ~WebVideo() override;

    // Plays a video file (in the memory of the tab); autoplay: tries to start at once (the
    // browser may refuse it until the user taps; then its controls are there for it).
    void play(const QString &path, bool autoplay);

    // Stops and removes the video.
    void stop();

    // Play or pause.
    void togglePlay();

    // Whether a video is loaded.
    bool isActive() const;

signals:
    // The video cannot be played (e.g. a format the browser does not know).
    void failed(const QString &error);
    // The video has been played to its end.
    void ended();

private slots:
    // Keeps the element on the widget and reports its end or errors.
    void onPoll();

private:
    QPointer<QWidget> m_area;
    QByteArray m_id; // of the element in the page
    QTimer m_poll;
    bool m_active = false;
    bool m_endReported = false;
#ifdef Q_OS_WASM
    emscripten::val m_element = emscripten::val::null();
#endif
};

#endif // WEBVIDEO_H
