#include "slideshow.h"
#include "settings/appsettings.h"
#include "theme.h"
#include <QApplication>
#include <QCursor>
#include <QKeyEvent>
#include <QPushButton>

namespace {

// The colour of the buttons on the black slide show.
QColor controlColor()
{
    return QColor(200, 200, 200);
}

// A round button of the slide show.
void setupControl(QToolButton &button, Theme::Glyph glyph, const QString &tip)
{
    button.setIcon(Theme::icon(glyph, controlColor()));
    button.setToolTip(tip);
    button.setAutoRaise(true);
    button.setIconSize(QSize(28, 28));
    button.setFocusPolicy(Qt::NoFocus); // the keys stay with the slide show
    button.setCursor(Qt::PointingHandCursor);
}

} // namespace

// The time a photo stays.
int SlideshowOptions::interval() const
{
    return intervalMs > 0 ? intervalMs : qMax(1, seconds) * 1000;
}

// Offers the choices of the last slide show.
SlideshowDialog::SlideshowDialog(QWidget *parent)
    : QDialog(parent)
    , m_layout(std::make_unique<QVBoxLayout>())
    , m_intro(std::make_unique<QLabel>(tr("The slide show starts at the current medium and fills the screen. "
                                          "Esc ends it.")))
    , m_form(std::make_unique<QFormLayout>())
    , m_directionLayout(std::make_unique<QVBoxLayout>())
    , m_modeLayout(std::make_unique<QVBoxLayout>())
    , m_automaticLayout(std::make_unique<QHBoxLayout>())
    , m_forward(std::make_unique<QRadioButton>(tr("Forwards (newer media)")))
    , m_backward(std::make_unique<QRadioButton>(tr("Backwards (older media)")))
    , m_automatic(std::make_unique<QRadioButton>(tr("Automatically, each photo for")))
    , m_seconds(std::make_unique<QComboBox>())
    , m_manual(std::make_unique<QRadioButton>(tr("By hand with the arrow keys ← →")))
    , m_directionGroup(std::make_unique<QButtonGroup>())
    , m_modeGroup(std::make_unique<QButtonGroup>())
    , m_buttons(std::make_unique<QDialogButtonBox>(QDialogButtonBox::Ok | QDialogButtonBox::Cancel))
{
    setWindowTitle(tr("Slide Show"));
    m_directionGroup->addButton(m_forward.get());
    m_directionGroup->addButton(m_backward.get());
    m_modeGroup->addButton(m_automatic.get());
    m_modeGroup->addButton(m_manual.get());
    const QList<int> choices = secondChoices();
    for (const int seconds : choices)
        m_seconds->addItem(tr("%n second(s)", nullptr, seconds), seconds);
    const int index = int(choices.indexOf(AppSettings::slideshowSeconds()));
    m_seconds->setCurrentIndex(index >= 0 ? index : int(choices.indexOf(5)));
    (AppSettings::slideshowBackward() ? m_backward : m_forward)->setChecked(true);
    (AppSettings::slideshowAutomatic() ? m_automatic : m_manual)->setChecked(true);

    m_directionLayout->addWidget(m_forward.get());
    m_directionLayout->addWidget(m_backward.get());
    m_automaticLayout->addWidget(m_automatic.get());
    m_automaticLayout->addWidget(m_seconds.get());
    m_automaticLayout->addStretch(1);
    m_modeLayout->addLayout(m_automaticLayout.get());
    m_modeLayout->addWidget(m_manual.get());
    m_form->addRow(tr("Direction:"), m_directionLayout.get());
    m_form->addRow(tr("Next medium:"), m_modeLayout.get());
    m_buttons->button(QDialogButtonBox::Ok)->setText(tr("Start"));
    m_intro->setWordWrap(true);
    m_layout->addWidget(m_intro.get());
    m_layout->addLayout(m_form.get());
    m_layout->addWidget(m_buttons.get());
    setLayout(m_layout.get());
    connect(m_buttons.get(), &QDialogButtonBox::accepted, this, &SlideshowDialog::accept);
    connect(m_buttons.get(), &QDialogButtonBox::rejected, this, &SlideshowDialog::reject);
    connect(m_automatic.get(), &QRadioButton::toggled, this, &SlideshowDialog::updateSeconds);
    updateSeconds();
}

// Frees the parts.
SlideshowDialog::~SlideshowDialog() = default;

// The chosen way.
SlideshowOptions SlideshowDialog::options() const
{
    SlideshowOptions options;
    options.backward = m_backward->isChecked();
    options.automatic = m_automatic->isChecked();
    options.seconds = m_seconds->currentData().toInt();
    return options;
}

// The seconds offered for the automatic mode.
QList<int> SlideshowDialog::secondChoices()
{
    return {3, 5, 10, 20};
}

// Starts: keeps the choices.
void SlideshowDialog::accept()
{
    const SlideshowOptions chosen = options();
    AppSettings::setSlideshowBackward(chosen.backward);
    AppSettings::setSlideshowAutomatic(chosen.automatic);
    AppSettings::setSlideshowSeconds(chosen.seconds);
    QDialog::accept();
}

// The seconds can only be chosen in the automatic mode.
void SlideshowDialog::updateSeconds()
{
    m_seconds->setEnabled(m_automatic->isChecked());
}

// Creates the page.
SlideshowPage::SlideshowPage(QWidget *parent)
    : QWidget(parent)
    , m_layout(std::make_unique<QVBoxLayout>())
    , m_stack(std::make_unique<QStackedWidget>())
    , m_canvas(std::make_unique<ImageCanvas>())
    , m_video(std::make_unique<VideoPanel>())
    , m_bar(std::make_unique<QWidget>())
    , m_barLayout(std::make_unique<QHBoxLayout>())
    , m_previous(std::make_unique<QToolButton>())
    , m_pause(std::make_unique<QToolButton>())
    , m_next(std::make_unique<QToolButton>())
    , m_end(std::make_unique<QToolButton>())
    , m_hint(std::make_unique<QLabel>())
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAutoFillBackground(true);
    QPalette pal = palette();
    pal.setColor(QPalette::Window, Qt::black);
    pal.setColor(QPalette::WindowText, QColor(170, 170, 170));
    setPalette(pal);
    m_canvas->setMouseTracking(true);
    m_video->setControlsVisible(false);
    setupControl(*m_previous, Theme::Glyph::Back, tr("Back (←)"));
    setupControl(*m_pause, Theme::Glyph::Pause, tr("Pause (Space)"));
    setupControl(*m_next, Theme::Glyph::Forward, tr("On (→)"));
    setupControl(*m_end, Theme::Glyph::Close, tr("End the slide show (Esc)"));
    m_bar->setMouseTracking(true);
    m_barLayout->setContentsMargins(0, 8, 0, 0);
    m_barLayout->setSpacing(24);
    m_barLayout->addStretch(1);
    m_barLayout->addWidget(m_previous.get());
    m_barLayout->addWidget(m_pause.get());
    m_barLayout->addWidget(m_next.get());
    m_barLayout->addSpacing(24);
    m_barLayout->addWidget(m_end.get());
    m_barLayout->addStretch(1);
    m_bar->setLayout(m_barLayout.get());
    m_bar->setFixedHeight(m_bar->sizeHint().height()); // the picture does not jump when the buttons go
    m_hint->setAlignment(Qt::AlignCenter);
    m_hint->setContentsMargins(0, 2, 0, 10);
    m_stack->addWidget(m_canvas.get());
    m_stack->addWidget(m_video.get());
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(0);
    m_layout->addWidget(m_stack.get(), 1);
    m_layout->addWidget(m_bar.get());
    m_layout->addWidget(m_hint.get());
    setLayout(m_layout.get());
    m_timer.setSingleShot(true);
    m_cursorTimer.setSingleShot(true);
    m_cursorTimer.setInterval(2000);
    m_hintTimer.setSingleShot(true);
    m_hintTimer.setInterval(4000);
    m_pointerTimer.setInterval(250);
    connect(&m_timer, &QTimer::timeout, this, &SlideshowPage::onTimer);
    connect(&m_cursorTimer, &QTimer::timeout, this, &SlideshowPage::onHideCursor);
    connect(&m_hintTimer, &QTimer::timeout, this, &SlideshowPage::onHideHint);
    connect(&m_pointerTimer, &QTimer::timeout, this, &SlideshowPage::onPointerCheck);
    connect(m_video.get(), &VideoPanel::ended, this, &SlideshowPage::onVideoEnded);
    connect(m_previous.get(), &QToolButton::clicked, this, &SlideshowPage::onPrevious);
    connect(m_pause.get(), &QToolButton::clicked, this, &SlideshowPage::togglePause);
    connect(m_next.get(), &QToolButton::clicked, this, &SlideshowPage::onNext);
    connect(m_end.get(), &QToolButton::clicked, this, &SlideshowPage::endRequested);
    showControls(false);
}

// Stops everything.
SlideshowPage::~SlideshowPage()
{
    stop();
}

// Starts a slide show.
void SlideshowPage::start(const SlideshowOptions &options)
{
    m_options = options;
    m_paused = false;
    m_item = MediaItem();
    showHint(options.automatic ? tr("Esc ends the slide show  ·  Space pauses  ·  ← → back and on")
                               : tr("Esc ends the slide show  ·  ← → back and on"));
    updatePauseButton();
    showControls(true);
    qApp->installEventFilter(this); // the picture and the video keep their mouse movements
    m_pointer = QCursor::pos();
    m_pointerTimer.start();
}

// Ends playing and waiting.
void SlideshowPage::stop()
{
    m_timer.stop();
    m_cursorTimer.stop();
    m_hintTimer.stop();
    m_pointerTimer.stop();
    m_videoPlaying = false;
    m_video->stop();
    qApp->removeEventFilter(this);
    showControls(false);
    unsetCursor();
}

// Shows an item.
void SlideshowPage::showItem(const MediaItem &item, const QImage &preview)
{
    m_timer.stop();
    if (m_videoPlaying) {
        m_videoPlaying = false;
        m_video->stop();
    }
    m_item = item;
    m_stack->setCurrentWidget(m_canvas.get());
    if (!preview.isNull())
        m_canvas->setImage(preview);
    else
        m_canvas->setMessage(tr("Loading %1 ...").arg(item.fileName));
}

// The full photo of an item.
void SlideshowPage::setImage(qint64 itemId, const QImage &image)
{
    if (itemId != m_item.id)
        return;
    m_stack->setCurrentWidget(m_canvas.get());
    m_canvas->setImage(image);
    armTimer();
}

// The video file of an item.
void SlideshowPage::setVideo(qint64 itemId, const QString &path)
{
    if (itemId != m_item.id)
        return;
    m_stack->setCurrentWidget(m_video.get());
    m_videoPlaying = true;
    m_video->play(path);
    if (m_paused)
        m_video->togglePlay();
}

// An item cannot be shown.
void SlideshowPage::setFailed(qint64 itemId, const QString &error)
{
    if (itemId != m_item.id)
        return;
    m_videoPlaying = false;
    m_stack->setCurrentWidget(m_canvas.get());
    m_canvas->setMessage(tr("%1 cannot be shown.\n%2").arg(m_item.fileName, error));
    armTimer();
}

// The item shown.
qint64 SlideshowPage::currentId() const
{
    return m_item.id;
}

// The way the slide show runs.
const SlideshowOptions &SlideshowPage::options() const
{
    return m_options;
}

// Whether the automatic slide show is paused.
bool SlideshowPage::isPaused() const
{
    return m_paused;
}

// Whether the time of the shown photo runs.
bool SlideshowPage::isTimerRunning() const
{
    return m_timer.isActive();
}

// The photo canvas.
ImageCanvas &SlideshowPage::canvas()
{
    return *m_canvas;
}

// The video player.
VideoPanel &SlideshowPage::videoPanel()
{
    return *m_video;
}

// Arrow keys, Space, Esc.
void SlideshowPage::keyPressEvent(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_Right:
    case Qt::Key_Down:
    case Qt::Key_PageDown:
        emit stepRequested(1);
        return;
    case Qt::Key_Left:
    case Qt::Key_Up:
    case Qt::Key_PageUp:
        emit stepRequested(-1);
        return;
    case Qt::Key_Space:
        if (!m_options.automatic) {
            emit stepRequested(1);
            return;
        }
        togglePause();
        return;
    case Qt::Key_Escape:
        emit endRequested();
        return;
    default:
        QWidget::keyPressEvent(event);
    }
}

// Shows the mouse pointer and the buttons again for a moment.
void SlideshowPage::mouseMoveEvent(QMouseEvent *event)
{
    showControls(true);
    QWidget::mouseMoveEvent(event);
}

// Mouse movements over the parts of the slide show show the pointer and the buttons.
bool SlideshowPage::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseMove && watched->isWidgetType() && isAncestorOf(qobject_cast<QWidget *>(watched)))
        showControls(true);
    return QWidget::eventFilter(watched, event);
}

// The previous medium.
void SlideshowPage::onPrevious()
{
    showControls(true);
    emit stepRequested(-1);
}

// The next medium.
void SlideshowPage::onNext()
{
    showControls(true);
    emit stepRequested(1);
}

// Pauses the automatic slide show or lets it go on.
void SlideshowPage::togglePause()
{
    if (!m_options.automatic)
        return;
    m_paused = !m_paused;
    if (m_videoPlaying)
        m_video->togglePlay();
    if (m_paused) {
        m_timer.stop();
        showHint(tr("Paused  ·  Space goes on  ·  Esc ends the slide show"), true);
    } else {
        showHint(tr("Goes on"));
        armTimer();
    }
    updatePauseButton();
}

// The buttons.
QToolButton &SlideshowPage::previousButton()
{
    return *m_previous;
}

// The pause button (automatic mode only).
QToolButton &SlideshowPage::pauseButton()
{
    return *m_pause;
}

// The button for the next medium.
QToolButton &SlideshowPage::nextButton()
{
    return *m_next;
}

// The button that ends the slide show.
QToolButton &SlideshowPage::endButton()
{
    return *m_end;
}

// Whether the buttons are shown.
bool SlideshowPage::areControlsShown() const
{
    return m_controlsShown;
}

// Shows or hides the pointer and the buttons.
void SlideshowPage::showControls(bool shown)
{
    m_controlsShown = shown;
    m_previous->setVisible(shown);
    m_pause->setVisible(shown && m_options.automatic);
    m_next->setVisible(shown);
    m_end->setVisible(shown);
    if (shown) {
        unsetCursor();
        m_cursorTimer.start();
    } else {
        m_cursorTimer.stop();
    }
}

// The symbol of the pause button: pause while it runs, play while it is paused.
void SlideshowPage::updatePauseButton()
{
    m_pause->setIcon(Theme::icon(m_paused ? Theme::Glyph::Play : Theme::Glyph::Pause, controlColor()));
    m_pause->setToolTip(m_paused ? tr("Go on (Space)") : tr("Pause (Space)"));
}

// The time of a photo is over.
void SlideshowPage::onTimer()
{
    if (m_options.automatic && !m_paused)
        emit stepRequested(1);
}

// The video has been played to its end.
void SlideshowPage::onVideoEnded()
{
    m_videoPlaying = false;
    if (m_options.automatic && !m_paused)
        emit stepRequested(1);
}

// Hides the mouse pointer and the buttons (not while the pointer is on one of them).
void SlideshowPage::onHideCursor()
{
    if (m_bar->underMouse() && m_bar->isVisible()) {
        m_cursorTimer.start();
        return;
    }
    showControls(false);
    setCursor(Qt::BlankCursor);
}

// Hides the hint at the bottom.
void SlideshowPage::onHideHint()
{
    m_hint->clear();
}

// Shows the pointer and the buttons when the pointer has moved.
void SlideshowPage::onPointerCheck()
{
    const QPoint pointer = QCursor::pos();
    if (pointer == m_pointer)
        return;
    m_pointer = pointer;
    if (isVisible() && rect().contains(mapFromGlobal(pointer)))
        showControls(true);
}

// Starts the time of the shown photo.
void SlideshowPage::armTimer()
{
    if (m_options.automatic && !m_paused && !m_videoPlaying) {
        m_timer.setInterval(m_options.interval());
        m_timer.start();
    }
}

// Shows a hint at the bottom.
void SlideshowPage::showHint(const QString &text, bool permanently)
{
    m_hint->setText(text);
    if (permanently)
        m_hintTimer.stop();
    else
        m_hintTimer.start();
}
