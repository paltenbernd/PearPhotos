#include "viewerpage.h"
#include "theme.h"
#include <QAction>
#include <QPointer>
#include <QApplication>
#include <QKeyEvent>
#include <QLocale>
#include <QMouseEvent>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDir>
#include <QPainter>
#include <QUrl>
#include <QWheelEvent>
#include <cmath>

namespace {

// Gives a toolbar button its symbol and tooltip.
void setupBarButton(QToolButton &button, Theme::Glyph glyph, const QString &tip)
{
    button.setIcon(Theme::icon(glyph, Theme::text()));
    button.setToolTip(tip);
    button.setAutoRaise(true);
    button.setIconSize(QSize(20, 20));
    button.setFocusPolicy(Qt::NoFocus);
}

// A label of the info panel that can be selected and wraps.
void setupInfoLabel(QLabel &label)
{
    label.setWordWrap(true);
    label.setTextInteractionFlags(Qt::TextSelectableByMouse);
}

} // namespace

// Creates an empty canvas.
ImageCanvas::ImageCanvas(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(200, 150);
    setFocusPolicy(Qt::NoFocus);
}

// Shows a photo.
void ImageCanvas::setImage(const QImage &image)
{
    m_image = image;
    m_message.clear();
    m_zoom = 0;
    m_offset = QPointF();
    update();
}

// Shows a text instead of a photo.
void ImageCanvas::setMessage(const QString &message)
{
    m_image = QImage();
    m_message = message;
    update();
}

// The shown photo.
QImage ImageCanvas::image() const
{
    return m_image;
}

// The scale that fits the photo into the widget.
double ImageCanvas::fitScale() const
{
    if (m_image.isNull())
        return 1;
    const QSizeF size = m_image.deviceIndependentSize();
    return qMin(1.0, qMin((width() - 20) / size.width(), (height() - 20) / size.height()));
}

// Draws the photo.
void ImageCanvas::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), Theme::viewerBackground());
    if (m_image.isNull()) {
        painter.setPen(Theme::secondaryText());
        painter.drawText(rect().adjusted(20, 20, -20, -20), Qt::AlignCenter | Qt::TextWordWrap, m_message);
        return;
    }
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const double scale = m_zoom > 0 ? m_zoom : fitScale();
    const QSizeF size = m_image.deviceIndependentSize() * scale;
    const QPointF topLeft(width() / 2.0 - size.width() / 2 + m_offset.x(), height() / 2.0 - size.height() / 2 + m_offset.y());
    painter.drawImage(QRectF(topLeft, size), m_image);
}

// Double-click: fit / real size (centred on the clicked point).
void ImageCanvas::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (m_image.isNull())
        return;
    if (m_zoom > 0) {
        m_zoom = 0;
        m_offset = QPointF();
    } else {
        const double fit = fitScale();
        m_zoom = qMax(1.0, fit * 2.5);
        const QPointF fromCentre = event->position() - QPointF(width() / 2.0, height() / 2.0) - m_offset;
        m_offset = -fromCentre * (m_zoom / fit - 1);
    }
    update();
}

// Starts dragging a zoomed photo.
void ImageCanvas::mousePressEvent(QMouseEvent *event)
{
    m_dragStart = event->position().toPoint();
    QWidget::mousePressEvent(event);
}

// Moves a zoomed photo.
void ImageCanvas::mouseMoveEvent(QMouseEvent *event)
{
    if (m_zoom > 0 && (event->buttons() & Qt::LeftButton)) {
        m_offset += event->position().toPoint() - m_dragStart;
        m_dragStart = event->position().toPoint();
        update();
    }
}

// Ctrl+wheel zooms.
void ImageCanvas::wheelEvent(QWheelEvent *event)
{
    if (m_image.isNull() || !(event->modifiers() & Qt::ControlModifier)) {
        QWidget::wheelEvent(event);
        return;
    }
    const double current = m_zoom > 0 ? m_zoom : fitScale();
    const double next = qBound(fitScale(), current * std::pow(1.2, event->angleDelta().y() / 120.0), 8.0);
    m_zoom = qFuzzyCompare(next, fitScale()) ? 0 : next;
    if (m_zoom == 0)
        m_offset = QPointF();
    else
        m_offset *= next / current;
    update();
    event->accept();
}

// Creates the player.
VideoPanel::VideoPanel(QWidget *parent)
    : QWidget(parent)
    , m_layout(std::make_unique<QVBoxLayout>())
    , m_controls(std::make_unique<QWidget>())
    , m_controlsLayout(std::make_unique<QHBoxLayout>())
    , m_playButton(std::make_unique<QToolButton>())
    , m_position(std::make_unique<QSlider>(Qt::Horizontal))
    , m_time(std::make_unique<QLabel>())
    , m_muteButton(std::make_unique<QToolButton>())
{
    setupBarButton(*m_playButton, Theme::Glyph::Play, tr("Play / Pause (Space)"));
    setupBarButton(*m_muteButton, Theme::Glyph::SpeakerOn, tr("Sound on / off"));
    m_position->setRange(0, 0);
    m_controlsLayout->setContentsMargins(12, 4, 12, 8);
    m_controlsLayout->addWidget(m_playButton.get());
    m_controlsLayout->addWidget(m_position.get(), 1);
    m_controlsLayout->addWidget(m_time.get());
    m_controlsLayout->addWidget(m_muteButton.get());
    m_controls->setLayout(m_controlsLayout.get());
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(0);
    m_layout->addStretch(1); // replaced by the video area when the first video is played
    m_layout->addWidget(m_controls.get());
    setLayout(m_layout.get());

    connect(m_position.get(), &QSlider::sliderMoved, this, &VideoPanel::onSliderMoved);
    connect(m_playButton.get(), &QToolButton::clicked, this, &VideoPanel::togglePlay);
    connect(m_muteButton.get(), &QToolButton::clicked, this, &VideoPanel::onMuteButton);
    updateTime();
}

// Stops and frees the player (the outputs are detached first).
VideoPanel::~VideoPanel()
{
    if (!m_player)
        return;
    m_player->stop();
    m_player->setVideoOutput(nullptr);
    m_player->setAudioOutput(nullptr);
}

// Creates the player on first use.
void VideoPanel::ensurePlayer()
{
    if (m_player)
        return;
    m_audio = std::make_unique<QAudioOutput>();
    m_audio->setMuted(m_muted);
    m_player = std::make_unique<QMediaPlayer>();
    m_player->setAudioOutput(m_audio.get());
    const std::unique_ptr<QLayoutItem> stretch(m_layout->takeAt(0)); // Qt hands over the placeholder; freed here
    if (paintsFramesItself()) {
        m_frames = std::make_unique<VideoFrameView>();
        m_layout->insertWidget(0, m_frames.get(), 1);
        m_player->setVideoSink(m_frames->videoSink());
    } else {
        m_video = std::make_unique<QVideoWidget>();
        m_layout->insertWidget(0, m_video.get(), 1);
        m_player->setVideoOutput(m_video.get());
    }
    connect(m_player.get(), &QMediaPlayer::positionChanged, this, &VideoPanel::onPositionChanged);
    connect(m_player.get(), &QMediaPlayer::durationChanged, this, &VideoPanel::onDurationChanged);
    connect(m_player.get(), &QMediaPlayer::playbackStateChanged, this, &VideoPanel::onStateChanged);
    connect(m_player.get(), &QMediaPlayer::errorOccurred, this, &VideoPanel::onError);
    connect(m_player.get(), &QMediaPlayer::mediaStatusChanged, this, &VideoPanel::onMediaStatusChanged);
}

// The player (created if needed).
QMediaPlayer &VideoPanel::player()
{
    ensurePlayer();
    return *m_player;
}

// Plays a video file from the start.
void VideoPanel::play(const QString &path)
{
#ifdef Q_OS_WASM
    // in the browser its own video element plays (see WebVideo): picture also in Safari/WebKit,
    // started by a tap on its controls where the browser demands it
    if (!m_web) {
        m_web = std::make_unique<WebVideo>(*this);
        connect(m_web.get(), &WebVideo::failed, this, &VideoPanel::failed);
        connect(m_web.get(), &WebVideo::ended, this, &VideoPanel::ended);
    }
    m_controls->hide(); // the browser has its own
    m_web->play(path, true);
    return;
#endif
    if (!backendAvailable()) { // Qt (6.4) would stop the whole app
        emit failed(tr("Videos cannot be played: the multimedia plugin of Qt (plugins/multimedia) is missing."));
        return;
    }
#if defined(Q_OS_MACOS) && QT_VERSION < QT_VERSION_CHECK(6, 5, 0)
    // the AVFoundation backend of Qt 6.4 crashes on current macOS as soon as it hands over a video
    // frame (AVFVideoRendererControl::copyPixelBufferFromLayer), whatever shows the video; from
    // Qt 6.5 on, Qt plays videos on the Mac with its FFmpeg backend
    emit failed(tr("Videos cannot be played with this build: Qt %1 crashes when playing videos on current "
                   "macOS. Build Pear Photos with Qt 6.5 or newer.")
                    .arg(QString::fromLatin1(qVersion())));
    return;
#endif
    ensurePlayer();
    m_player->stop();
    m_player->setSource(QUrl::fromLocalFile(path));
    m_player->play();
}

// Stops playing.
void VideoPanel::stop()
{
    if (m_web)
        m_web->stop();
    if (!m_player)
        return;
    m_player->stop();
    m_player->setSource(QUrl());
    if (m_frames)
        m_frames->clear();
}

// Shows or hides the bar with play button, position and sound.
void VideoPanel::setControlsVisible(bool visible)
{
    m_controls->setVisible(visible);
}

// The state of the loaded video changed: reports its end.
void VideoPanel::onMediaStatusChanged(QMediaPlayer::MediaStatus status)
{
    if (status == QMediaPlayer::EndOfMedia)
        emit ended();
}

// Whether a multimedia backend of Qt can be found.
bool VideoPanel::backendAvailable()
{
#ifdef Q_OS_WASM
    return true; // in the browser Qt Multimedia is built into the program (it plays with the browser)
#else
    const QStringList paths = QCoreApplication::libraryPaths();
    for (const QString &path : paths) {
        if (!QDir(path + QStringLiteral("/multimedia")).entryList(QDir::Files).isEmpty())
            return true;
    }
    return false;
#endif
}

// Whether the video area paints the frames itself.
bool VideoPanel::paintsFramesItself()
{
    // not on macOS by default: there Qt 6.4 copies the frames for a sink without graphics API
    // in a way that crashes (AVFVideoRendererControl::copyPixelBufferFromLayer); QVideoWidget
    // gets them as Metal textures
    return qEnvironmentVariableIntValue("PEARPHOTOS_VIDEO_FRAMES") == 1;
}

// The frame shown by a VideoFrameView.
QImage VideoPanel::shownFrame() const
{
    return m_frames ? m_frames->frame() : QImage();
}

// Play or pause.
void VideoPanel::togglePlay()
{
    if (m_web && m_web->isActive()) {
        m_web->togglePlay();
        return;
    }
    if (!m_player)
        return;
    if (m_player->playbackState() == QMediaPlayer::PlayingState)
        m_player->pause();
    else
        m_player->play();
}

// The position changed.
void VideoPanel::onPositionChanged(qint64 position)
{
    if (!m_position->isSliderDown())
        m_position->setValue(int(position / 100));
    updateTime();
}

// The length is known.
void VideoPanel::onDurationChanged(qint64 duration)
{
    m_position->setRange(0, int(duration / 100));
    updateTime();
}

// Playing or paused: the button changes.
void VideoPanel::onStateChanged(QMediaPlayer::PlaybackState state)
{
    m_playButton->setIcon(Theme::icon(state == QMediaPlayer::PlayingState ? Theme::Glyph::Pause : Theme::Glyph::Play,
                                      Theme::text()));
}

// The user moved the slider.
void VideoPanel::onSliderMoved(int value)
{
    if (m_player)
        m_player->setPosition(qint64(value) * 100);
}

// The video cannot be played.
void VideoPanel::onError(QMediaPlayer::Error, const QString &text)
{
    emit failed(text);
}

// Sound on/off.
void VideoPanel::onMuteButton()
{
    m_muted = !m_muted;
    if (m_audio)
        m_audio->setMuted(m_muted);
    m_muteButton->setIcon(Theme::icon(m_muted ? Theme::Glyph::SpeakerOff : Theme::Glyph::SpeakerOn,
                                      Theme::text()));
}

// Shows position and length as text.
void VideoPanel::updateTime()
{
    const qint64 position = m_player ? m_player->position() : 0;
    const qint64 duration = m_player ? m_player->duration() : 0;
    m_time->setText(Theme::formatDuration(position / 1000.0) + QStringLiteral(" / ")
                    + Theme::formatDuration(duration / 1000.0));
}

// Creates the area and its sink.
VideoFrameView::VideoFrameView(QWidget *parent)
    : QWidget(parent)
    , m_sink(std::make_unique<QVideoSink>())
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    connect(m_sink.get(), &QVideoSink::videoFrameChanged, this, &VideoFrameView::onFrame);
}

// Where the player delivers the frames.
QVideoSink *VideoFrameView::videoSink() const
{
    return m_sink.get();
}

// The frame shown.
QImage VideoFrameView::frame() const
{
    return m_frame;
}

// Shows black until the next frame.
void VideoFrameView::clear()
{
    m_frame = QImage();
    update();
}

// The picture of a frame as it is displayed.
QImage VideoFrameView::displayed(const QImage &image, int rotation, bool mirrored)
{
    QTransform transform;
    if (rotation % 360 != 0)
        transform.rotate(rotation);
    if (mirrored)
        transform = transform * QTransform::fromScale(-1, 1);
    return transform.isIdentity() ? image : image.transformed(transform);
}

// A new frame arrived.
void VideoFrameView::onFrame(const QVideoFrame &frame)
{
    if (!frame.isValid())
        return;
    const QImage image = frame.toImage(); // the stored picture: turning is up to the display
    if (image.isNull())
        return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    const int rotation = int(frame.rotation());
#else
    const int rotation = int(frame.rotationAngle());
#endif
    m_frame = displayed(image, rotation, frame.mirrored());
    update();
}

// Paints the frame, as large as fits, on black.
void VideoFrameView::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::black);
    if (m_frame.isNull())
        return;
    QSize size = m_frame.size();
    size.scale(this->size(), Qt::KeepAspectRatio);
    const QRect target(QPoint((width() - size.width()) / 2, (height() - size.height()) / 2), size);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(target, m_frame);
}

// Creates the page.
ViewerPage::ViewerPage(QWidget *parent)
    : QWidget(parent)
    , m_moveMenu(std::make_unique<QMenu>())
    , m_layout(std::make_unique<QVBoxLayout>())
    , m_topBar(std::make_unique<QWidget>())
    , m_topLayout(std::make_unique<QHBoxLayout>())
    , m_titleLayout(std::make_unique<QVBoxLayout>())
    , m_bodyLayout(std::make_unique<QHBoxLayout>())
    , m_stack(std::make_unique<QStackedWidget>())
    , m_info(std::make_unique<QWidget>())
    , m_infoLayout(std::make_unique<QFormLayout>())
    , m_backButton(std::make_unique<QToolButton>())
    , m_title(std::make_unique<QLabel>())
    , m_subtitle(std::make_unique<QLabel>())
    , m_favoriteButton(std::make_unique<QToolButton>())
    , m_infoButton(std::make_unique<QToolButton>())
    , m_moveButton(std::make_unique<QToolButton>())
    , m_exportButton(std::make_unique<QToolButton>())
    , m_deleteButton(std::make_unique<QToolButton>())
    , m_slideshowButton(std::make_unique<QToolButton>())
    , m_canvas(std::make_unique<ImageCanvas>())
    , m_canvasLongPress(std::make_unique<LongPress>(*m_canvas))
    , m_videoPanel(std::make_unique<VideoPanel>())
    , m_infoName(std::make_unique<QLabel>())
    , m_infoDate(std::make_unique<QLabel>())
    , m_infoSize(std::make_unique<QLabel>())
    , m_infoDimensions(std::make_unique<QLabel>())
    , m_infoType(std::make_unique<QLabel>())
    , m_infoSource(std::make_unique<QLabel>())
    , m_infoLocal(std::make_unique<QLabel>())
{
    setFocusPolicy(Qt::StrongFocus);
    setAutoFillBackground(true);
    QPalette pal = palette();
    pal.setColor(QPalette::Window, Theme::viewerBackground());
    setPalette(pal);

    m_backButton->setIcon(Theme::icon(Theme::Glyph::Back, Theme::pearGreen()));
    m_backButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_backButton->setAutoRaise(true);
    m_backButton->setFocusPolicy(Qt::NoFocus);
    m_backButton->setToolTip(tr("Back to the grid (Esc)"));
    m_subtitle->setForegroundRole(QPalette::PlaceholderText);
    m_title->setAlignment(Qt::AlignCenter);
    m_subtitle->setAlignment(Qt::AlignCenter);
    m_titleLayout->setSpacing(0);
    m_titleLayout->addWidget(m_title.get());
    m_titleLayout->addWidget(m_subtitle.get());
    setupBarButton(*m_favoriteButton, Theme::Glyph::Heart, tr("Favorite (.)"));
    setupBarButton(*m_infoButton, Theme::Glyph::Info, tr("Info (I)"));
    m_infoButton->setCheckable(true);
    setupBarButton(*m_moveButton, Theme::Glyph::Move, tr("Move to Nextcloud"));
    m_moveButton->setMenu(m_moveMenu.get());
    m_moveButton->setPopupMode(QToolButton::InstantPopup);
    setupBarButton(*m_exportButton, Theme::Glyph::Export, tr("Export ..."));
    setupBarButton(*m_deleteButton, Theme::Glyph::Trash, tr("Delete"));
    setupBarButton(*m_slideshowButton, Theme::Glyph::Slideshow, tr("Slide Show ..."));
    m_topLayout->setContentsMargins(10, 8, 12, 8);
    m_topLayout->addWidget(m_backButton.get());
    m_topLayout->addStretch(1);
    m_topLayout->addLayout(m_titleLayout.get());
    m_topLayout->addStretch(1);
    m_topLayout->addWidget(m_slideshowButton.get());
    m_topLayout->addWidget(m_favoriteButton.get());
    m_topLayout->addWidget(m_infoButton.get());
    m_topLayout->addWidget(m_moveButton.get());
    m_topLayout->addWidget(m_exportButton.get());
    m_topLayout->addWidget(m_deleteButton.get());
    m_topBar->setLayout(m_topLayout.get());

    setupInfoLabel(*m_infoName);
    setupInfoLabel(*m_infoDate);
    setupInfoLabel(*m_infoSize);
    setupInfoLabel(*m_infoDimensions);
    setupInfoLabel(*m_infoType);
    setupInfoLabel(*m_infoSource);
    setupInfoLabel(*m_infoLocal);
    m_infoLayout->setContentsMargins(16, 16, 16, 16);
    m_infoLayout->setRowWrapPolicy(QFormLayout::WrapAllRows);
    m_infoLayout->setVerticalSpacing(6);
    m_infoLayout->addRow(tr("File:"), m_infoName.get());
    m_infoLayout->addRow(tr("Taken:"), m_infoDate.get());
    m_infoLayout->addRow(tr("Size:"), m_infoSize.get());
    m_infoLayout->addRow(tr("Dimensions:"), m_infoDimensions.get());
    m_infoLayout->addRow(tr("Type:"), m_infoType.get());
    m_infoLayout->addRow(tr("Kept in:"), m_infoSource.get());
    m_infoLayout->addRow(tr("On this computer:"), m_infoLocal.get());
    m_info->setLayout(m_infoLayout.get());
    m_info->setFixedWidth(280);
    m_info->setVisible(false);
    m_info->setAutoFillBackground(true);
    QPalette infoPalette = m_info->palette();
    infoPalette.setColor(QPalette::Window, Theme::sidebarBackground());
    m_info->setPalette(infoPalette);

    m_stack->addWidget(m_canvas.get());
    m_stack->addWidget(m_videoPanel.get());
    m_bodyLayout->setContentsMargins(0, 0, 0, 0);
    m_bodyLayout->setSpacing(0);
    m_bodyLayout->addWidget(m_stack.get(), 1);
    m_bodyLayout->addWidget(m_info.get());
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(0);
    m_layout->addWidget(m_topBar.get());
    m_layout->addLayout(m_bodyLayout.get(), 1);
    setLayout(m_layout.get());

    connect(m_backButton.get(), &QToolButton::clicked, this, &ViewerPage::backRequested);
    connect(m_favoriteButton.get(), &QToolButton::clicked, this, &ViewerPage::onFavoriteButton);
    connect(m_infoButton.get(), &QToolButton::clicked, this, &ViewerPage::onInfoButton);
    connect(m_exportButton.get(), &QToolButton::clicked, this, &ViewerPage::onExportButton);
    connect(m_deleteButton.get(), &QToolButton::clicked, this, &ViewerPage::onDeleteButton);
    connect(m_slideshowButton.get(), &QToolButton::clicked, this, &ViewerPage::slideshowRequested);
    connect(m_videoPanel.get(), &VideoPanel::failed, this, &ViewerPage::onVideoFailed);
    setMoveTargets(QList<MoveTarget>(), QSet<QString>());
    updateFonts();
}

// Destroys the parts.
ViewerPage::~ViewerPage() = default;

// The size of the shown picture.
QSize ViewerPage::shownSize() const
{
    return m_imageSize;
}

// The photo canvas (for tests).
ImageCanvas &ViewerPage::canvas() { return *m_canvas; }
// The video player (for tests).
VideoPanel &ViewerPage::videoPanel() { return *m_videoPanel; }

// Starts showing an item.
void ViewerPage::showItem(const MediaItem &item, const QString &source, int position, int count)
{
    m_videoPanel->stop();
    m_item = item;
    m_source = source;
    m_imageSize = QSize(item.width, item.height);
    const QDateTime local = item.created.toLocalTime();
    m_title->setText(Theme::longDate(local.date()));
    m_subtitle->setText(QLocale().toString(local.time(), QLocale::ShortFormat) + QStringLiteral("   ·   ")
                        + tr("%1 of %2").arg(position).arg(count));
    m_favoriteButton->setIcon(Theme::icon(item.favorite ? Theme::Glyph::HeartFilled : Theme::Glyph::Heart, Theme::text()));
    m_favoriteButton->setVisible(!item.deleted);
    m_moveButton->setVisible(!item.deleted && m_icloudAccounts.contains(item.accountId)); // only media in iCloud
    m_deleteButton->setIcon(Theme::icon(item.deleted ? Theme::Glyph::Restore : Theme::Glyph::Trash, Theme::text()));
    m_deleteButton->setToolTip(item.deleted ? tr("Restore") : tr("Delete"));
    m_stack->setCurrentWidget(m_canvas.get());
    m_canvas->setMessage(tr("Loading %1 ...").arg(item.fileName));
    updateInfo();
    setFocus();
}

// The loaded photo of an item.
void ViewerPage::setImage(qint64 itemId, const QImage &image)
{
    if (itemId != m_item.id)
        return;
    m_stack->setCurrentWidget(m_canvas.get());
    m_canvas->setImage(image);
    if (m_imageSize.isEmpty())
        m_imageSize = image.size();
    updateInfo();
}

// The loaded video of an item.
void ViewerPage::setVideo(qint64 itemId, const QString &path)
{
    if (itemId != m_item.id)
        return;
    m_stack->setCurrentWidget(m_videoPanel.get());
    m_videoPanel->play(path);
}

// Loading an item failed.
void ViewerPage::setFailed(qint64 itemId, const QString &error)
{
    if (itemId != m_item.id)
        return;
    m_stack->setCurrentWidget(m_canvas.get());
    m_canvas->setMessage(tr("%1 cannot be shown.\n%2").arg(m_item.fileName, error));
}

// The video cannot be played.
void ViewerPage::onVideoFailed(const QString &error)
{
    setFailed(m_item.id, error.isEmpty() ? tr("The video format is not supported. Installing the package "
                                              "gstreamer1.0-libav may help.")
                                         : error);
}

// The text of the back button.
void ViewerPage::setBackText(const QString &text)
{
    m_backButton->setText(text);
}

// The Nextcloud folders offered under "Move to Nextcloud".
void ViewerPage::setMoveTargets(const QList<MoveTarget> &targets, const QSet<QString> &icloudAccounts)
{
    m_icloudAccounts = icloudAccounts;
    m_targets = targets;
    m_moveMenu->clear();
    if (targets.isEmpty()) {
        m_moveMenu->addAction(tr("No Nextcloud folder set up"))->setEnabled(false);
        return;
    }
    for (int i = 0; i < targets.size(); ++i) {
        const QPointer<QAction> action =
            m_moveMenu->addAction(Theme::icon(Theme::Glyph::Folder, Theme::pearGreen()), targets.at(i).label);
        action->setData(i);
        connect(action.data(), &QAction::triggered, this, &ViewerPage::onMoveAction);
    }
}

// The shown item.
qint64 ViewerPage::currentId() const
{
    return m_item.id;
}

// Stops a playing video.
void ViewerPage::stopVideo()
{
    m_videoPanel->stop();
}

// Adapts fonts after the display size changed.
void ViewerPage::updateFonts()
{
    QFont titleFont = QApplication::font();
    titleFont.setBold(true);
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.15);
    m_title->setFont(titleFont);
    m_subtitle->setFont(QApplication::font());
}

// Fills the info panel.
void ViewerPage::updateInfo()
{
    const QLocale locale;
    m_infoName->setText(m_item.fileName);
    m_infoDate->setText(locale.toString(m_item.created.toLocalTime(), QLocale::LongFormat));
    m_infoSize->setText(m_item.size > 0 ? locale.formattedDataSize(m_item.size) : tr("unknown"));
    QString dimensions = m_imageSize.isEmpty() ? tr("unknown")
                                               : QStringLiteral("%1 × %2").arg(m_imageSize.width()).arg(m_imageSize.height());
    if (m_item.isVideo() && m_item.duration > 0)
        dimensions += QStringLiteral(", ") + Theme::formatDuration(m_item.duration);
    m_infoDimensions->setText(dimensions);
    m_infoType->setText(m_item.isVideo() ? tr("Video") : tr("Photo"));
    m_infoSource->setText(m_source);
    m_infoLocal->setText(m_item.localPath.isEmpty() ? tr("no (only on the server)") : m_item.localPath);
}

// Arrow keys, Esc, Space, I, ".".
void ViewerPage::keyPressEvent(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_Left:
        emit previousRequested();
        return;
    case Qt::Key_Right:
        emit nextRequested();
        return;
    case Qt::Key_Escape:
        emit backRequested();
        return;
    case Qt::Key_Space:
        if (m_stack->currentWidget() == m_videoPanel.get())
            m_videoPanel->togglePlay();
        else
            emit nextRequested();
        return;
    case Qt::Key_I:
        m_infoButton->toggle();
        onInfoButton();
        return;
    case Qt::Key_Period:
        onFavoriteButton();
        return;
    case Qt::Key_Delete:
        onDeleteButton();
        return;
    default:
        QWidget::keyPressEvent(event);
    }
}

// A menu with "Properties".
void ViewerPage::contextMenuEvent(QContextMenuEvent *event)
{
    if (m_item.id == 0)
        return;
    m_contextMenu = std::make_unique<QMenu>(this); // popup(), not exec(): the browser cannot wait
    m_contextMenu->addAction(Theme::icon(Theme::Glyph::Slideshow), tr("Slide Show ..."), this,
                             &ViewerPage::slideshowRequested);
    m_contextMenu->addAction(Theme::icon(Theme::Glyph::Info), tr("Properties ..."), this,
                             &ViewerPage::onPropertiesAction);
    m_contextMenu->popup(event->globalPos());
}

// "Properties" in the context menu.
void ViewerPage::onPropertiesAction()
{
    if (m_item.id != 0)
        emit propertiesRequested(m_item.id);
}

// Favorite button.
void ViewerPage::onFavoriteButton()
{
    if (m_item.id == 0 || m_item.deleted)
        return;
    m_item.favorite = !m_item.favorite;
    m_favoriteButton->setIcon(Theme::icon(m_item.favorite ? Theme::Glyph::HeartFilled : Theme::Glyph::Heart,
                                          Theme::text()));
    emit favoriteRequested(m_item.id, m_item.favorite);
}

// Info button.
void ViewerPage::onInfoButton()
{
    m_info->setVisible(m_infoButton->isChecked());
}

// Delete / restore button.
void ViewerPage::onDeleteButton()
{
    if (m_item.id == 0)
        return;
    if (m_item.deleted)
        emit restoreRequested(m_item.id);
    else
        emit deleteRequested(m_item.id);
}

// Export button.
void ViewerPage::onExportButton()
{
    if (m_item.id != 0)
        emit exportRequested(m_item.id);
}

// A folder of the move menu was chosen.
void ViewerPage::onMoveAction()
{
    const QPointer<QAction> action = qobject_cast<QAction *>(sender());
    if (!action || m_item.id == 0)
        return;
    const MoveTarget target = m_targets.value(action->data().toInt());
    if (!target.accountId.isEmpty())
        emit moveRequested(m_item.id, target.accountId, target.folder);
}
