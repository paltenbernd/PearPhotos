#ifndef VIEWERPAGE_H
#define VIEWERPAGE_H

#include "libraryview.h"
#include "longpress.h"
#include "model/mediaitem.h"
#include <QSet>
#include <QAudioOutput>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QMediaPlayer>
#include <QMenu>
#include <QSlider>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVideoFrame>
#include <QVideoSink>
#include <QVideoWidget>
#include "webvideo.h"
#include <QWidget>
#include <memory>

// Shows one photo as large as fits; double-click shows the real pixels,
// Ctrl+wheel zooms, dragging moves a zoomed photo.
class ImageCanvas : public QWidget
{
    Q_OBJECT
public:
    // Creates an empty canvas.
    explicit ImageCanvas(QWidget *parent = nullptr);

    // Shows a photo (fitted into the window).
    void setImage(const QImage &image);

    // Shows a text instead of a photo (loading, errors).
    void setMessage(const QString &message);

    // The shown photo (for tests).
    QImage image() const;

protected:
    // Draws the photo.
    void paintEvent(QPaintEvent *event) override;
    // Double-click: fit / real size.
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    // Dragging a zoomed photo.
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    // Ctrl+wheel zooms.
    void wheelEvent(QWheelEvent *event) override;

private:
    // The scale that fits the photo into the widget.
    double fitScale() const;

    QImage m_image;
    QString m_message;
    double m_zoom = 0;   // 0 = fit, otherwise the scale
    QPointF m_offset;    // shift of a zoomed photo
    QPoint m_dragStart;
};

// Plays a video with the usual controls (play/pause, position, sound).
// A video area that paints the frames itself (from a QVideoSink), turned and
// mirrored as the video says. An alternative to QVideoWidget for systems where
// that one makes trouble (PEARPHOTOS_VIDEO_FRAMES=1); not on macOS with Qt 6.4,
// whose backend crashes when it copies frames for a sink without graphics API.
class VideoFrameView : public QWidget
{
    Q_OBJECT
public:
    // Creates the area and its sink.
    explicit VideoFrameView(QWidget *parent = nullptr);

    // Where the player delivers the frames.
    QVideoSink *videoSink() const;

    // The frame shown (turned as displayed; null before the first one).
    QImage frame() const;

    // Shows black until the next frame.
    void clear();

    // The picture of a frame as it is displayed: turned clockwise, then mirrored.
    static QImage displayed(const QImage &image, int rotation, bool mirrored);

protected:
    // Paints the frame, as large as fits, on black.
    void paintEvent(QPaintEvent *event) override;

private slots:
    // A new frame arrived.
    void onFrame(const QVideoFrame &frame);

private:
    std::unique_ptr<QVideoSink> m_sink;
    QImage m_frame;
};

class VideoPanel : public QWidget
{
    Q_OBJECT
public:
    // Creates the player.
    explicit VideoPanel(QWidget *parent = nullptr);

    // Stops and frees the player.
    ~VideoPanel() override;

    // Plays a video file from the start.
    void play(const QString &path);

    // Stops playing.
    void stop();

    // Play or pause.
    void togglePlay();

    // The player (for tests).
    QMediaPlayer &player();

    // Whether the video area paints the frames itself (VideoFrameView): only with
    // PEARPHOTOS_VIDEO_FRAMES=1; otherwise QVideoWidget shows the video.
    static bool paintsFramesItself();

    // Whether a multimedia backend of Qt (a plugin in plugins/multimedia) can be found; without
    // one Qt 6.4 stops the app with qFatal as soon as a player is made.
    static bool backendAvailable();

    // The frame shown by a VideoFrameView (for tests; null otherwise).
    QImage shownFrame() const;

    // Shows or hides the bar with play button, position and sound (hidden in the slide show).
    void setControlsVisible(bool visible);

signals:
    // The video cannot be played.
    void failed(const QString &error);
    // The video has been played to its end.
    void ended();

private slots:
    void onPositionChanged(qint64 position);
    void onDurationChanged(qint64 duration);
    void onStateChanged(QMediaPlayer::PlaybackState state);
    void onSliderMoved(int value);
    void onError(QMediaPlayer::Error error, const QString &text);
    void onMuteButton();
    void onMediaStatusChanged(QMediaPlayer::MediaStatus status);

private:
    // Shows position and length as text.
    void updateTime();

    // Creates the player and the video area on first use (creating either
    // starts the multimedia backend, which probes the graphics hardware - so
    // this happens only when a video is actually played).
    void ensurePlayer();

    bool m_muted = false;

    std::unique_ptr<QMediaPlayer> m_player;
    std::unique_ptr<QAudioOutput> m_audio;
    std::unique_ptr<WebVideo> m_web; // web version: the video element of the browser plays
    // Members are destroyed in reverse order: parents before children, widgets before their layouts.
    std::unique_ptr<QVBoxLayout> m_layout;
    std::unique_ptr<QWidget> m_controls;
    std::unique_ptr<QHBoxLayout> m_controlsLayout;
    std::unique_ptr<QVideoWidget> m_video;     // the video area, or
    std::unique_ptr<VideoFrameView> m_frames;  // this one (see paintsFramesItself())
    std::unique_ptr<QToolButton> m_playButton;
    std::unique_ptr<QSlider> m_position;
    std::unique_ptr<QLabel> m_time;
    std::unique_ptr<QToolButton> m_muteButton;
};

// The viewer page of the window (no second window): one photo or video,
// the date as title, buttons for favorite, info, move, export and delete,
// arrow keys for the previous/next item and Esc to go back to the grid.
class ViewerPage : public QWidget
{
    Q_OBJECT
public:
    // Creates the page.
    explicit ViewerPage(QWidget *parent = nullptr);

    // Destroys the parts (in reverse order of declaration).
    ~ViewerPage() override;

    // Starts showing an item (the photo/video follows with setImage()/setVideo()).
    // source describes where it is kept; position/count: "3 of 120".
    void showItem(const MediaItem &item, const QString &source, int position, int count);

    // The loaded photo / video / error of an item (ignored if another item is shown meanwhile).
    void setImage(qint64 itemId, const QImage &image);
    void setVideo(qint64 itemId, const QString &path);
    void setFailed(qint64 itemId, const QString &error);

    // The text of the back button ("Library", "Favorites" ...).
    void setBackText(const QString &text);

    // The Nextcloud folders offered under "Move to Nextcloud"; only media of the iCloud accounts
    // (icloudAccounts) can be moved there.
    void setMoveTargets(const QList<MoveTarget> &targets, const QSet<QString> &icloudAccounts);

    // The shown item.
    qint64 currentId() const;

    // Stops a playing video (when leaving the page).
    void stopVideo();

    // Adapts fonts after the display size changed.
    void updateFonts();

    // The size of the shown picture (known once it is loaded; empty otherwise).
    QSize shownSize() const;

    // Parts (for tests).
    ImageCanvas &canvas();
    VideoPanel &videoPanel();

signals:
    void backRequested();
    void previousRequested();
    void nextRequested();
    void favoriteRequested(qint64 itemId, bool favorite);
    void deleteRequested(qint64 itemId);
    void restoreRequested(qint64 itemId);
    void exportRequested(qint64 itemId);
    void moveRequested(qint64 itemId, const QString &accountId, const QString &folder);
    // "Slide Show" from the shown item on.
    void slideshowRequested();
    // "Properties" of the shown item.
    void propertiesRequested(qint64 itemId);

protected:
    // Arrow keys, Esc, Space, I.
    void keyPressEvent(QKeyEvent *event) override;
    // A menu with "Properties".
    void contextMenuEvent(QContextMenuEvent *event) override;

private slots:
    void onFavoriteButton();
    void onInfoButton();
    void onPropertiesAction();
    void onDeleteButton();
    void onExportButton();
    void onMoveAction();
    void onVideoFailed(const QString &error);

private:
    // Fills the info panel.
    void updateInfo();

    MediaItem m_item;
    QString m_source;
    QSize m_imageSize;
    QList<MoveTarget> m_targets;
    QSet<QString> m_icloudAccounts; // media of these accounts can be moved to Nextcloud
    std::unique_ptr<QMenu> m_moveMenu;
    std::unique_ptr<QMenu> m_contextMenu; // the last context menu (shown with popup())

    std::unique_ptr<QVBoxLayout> m_layout;
    std::unique_ptr<QWidget> m_topBar;
    std::unique_ptr<QHBoxLayout> m_topLayout;
    std::unique_ptr<QVBoxLayout> m_titleLayout;
    std::unique_ptr<QHBoxLayout> m_bodyLayout;
    std::unique_ptr<QStackedWidget> m_stack;
    std::unique_ptr<QWidget> m_info;
    std::unique_ptr<QFormLayout> m_infoLayout;
    std::unique_ptr<QToolButton> m_backButton;
    std::unique_ptr<QLabel> m_title;
    std::unique_ptr<QLabel> m_subtitle;
    std::unique_ptr<QToolButton> m_favoriteButton;
    std::unique_ptr<QToolButton> m_infoButton;
    std::unique_ptr<QToolButton> m_moveButton;
    std::unique_ptr<QToolButton> m_exportButton;
    std::unique_ptr<QToolButton> m_deleteButton;
    std::unique_ptr<QToolButton> m_slideshowButton;
    std::unique_ptr<ImageCanvas> m_canvas;
    std::unique_ptr<LongPress> m_canvasLongPress; // context menu by pressing and holding
    std::unique_ptr<VideoPanel> m_videoPanel;
    std::unique_ptr<QLabel> m_infoName;
    std::unique_ptr<QLabel> m_infoDate;
    std::unique_ptr<QLabel> m_infoSize;
    std::unique_ptr<QLabel> m_infoDimensions;
    std::unique_ptr<QLabel> m_infoType;
    std::unique_ptr<QLabel> m_infoSource;
    std::unique_ptr<QLabel> m_infoLocal;
};

#endif // VIEWERPAGE_H
