#ifndef SLIDESHOW_H
#define SLIDESHOW_H

#include "model/mediaitem.h"
#include "viewerpage.h"
#include <QButtonGroup>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QRadioButton>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <memory>

// How a slide show runs.
struct SlideshowOptions
{
    bool backward = false;  // towards older media (from the current one)
    bool automatic = true;  // goes on by itself; otherwise with the arrow keys
    int seconds = 5;        // per photo in the automatic mode (videos play to their end)
    int intervalMs = 0;     // overrides seconds when > 0 (tests)

    // The time a photo stays in milliseconds.
    int interval() const;
};

// Asks how the slide show should run: forwards or backwards from the current
// medium, automatic (seconds per photo) or by hand. The choices are kept.
class SlideshowDialog : public QDialog
{
    Q_OBJECT
public:
    // Offers the choices of the last slide show.
    explicit SlideshowDialog(QWidget *parent = nullptr);
    ~SlideshowDialog() override;

    // The chosen way.
    SlideshowOptions options() const;

    // The seconds offered for the automatic mode.
    static QList<int> secondChoices();

public slots:
    // Starts: keeps the choices for the next time.
    void accept() override;

private slots:
    // The seconds can only be chosen in the automatic mode.
    void updateSeconds();

private:
    std::unique_ptr<QVBoxLayout> m_layout;
    std::unique_ptr<QLabel> m_intro;
    std::unique_ptr<QFormLayout> m_form;
    std::unique_ptr<QVBoxLayout> m_directionLayout;
    std::unique_ptr<QVBoxLayout> m_modeLayout;
    std::unique_ptr<QHBoxLayout> m_automaticLayout;
    std::unique_ptr<QRadioButton> m_forward;
    std::unique_ptr<QRadioButton> m_backward;
    std::unique_ptr<QRadioButton> m_automatic;
    std::unique_ptr<QComboBox> m_seconds;
    std::unique_ptr<QRadioButton> m_manual;
    std::unique_ptr<QButtonGroup> m_directionGroup;
    std::unique_ptr<QButtonGroup> m_modeGroup;
    std::unique_ptr<QDialogButtonBox> m_buttons;
};

// The slide show: photos and videos on black over the whole screen. The main
// window shows it in full screen (no window of its own). → and ← go on and
// back, Space pauses (automatic) or goes on (by hand), Esc ends it. The same
// can be done with the buttons at the bottom (‹ pause › ✕), in both modes; they
// appear when the mouse moves and disappear with the pointer.
class SlideshowPage : public QWidget
{
    Q_OBJECT
public:
    // Creates the page.
    explicit SlideshowPage(QWidget *parent = nullptr);
    ~SlideshowPage() override;

    // Starts a slide show of this kind (the first item follows with showItem()).
    void start(const SlideshowOptions &options);

    // Ends playing and waiting.
    void stop();

    // Shows an item; preview: its thumbnail until the full picture is there (may be null).
    void showItem(const MediaItem &item, const QImage &preview);

    // The full photo of an item.
    void setImage(qint64 itemId, const QImage &image);

    // The video file of an item (played to its end).
    void setVideo(qint64 itemId, const QString &path);

    // An item cannot be shown (the slide show goes on after the usual time).
    void setFailed(qint64 itemId, const QString &error);

    // The item shown.
    qint64 currentId() const;

    // The way the slide show runs.
    const SlideshowOptions &options() const;

    // Whether the automatic slide show is paused.
    bool isPaused() const;

    // Whether the time of the shown photo runs (automatic mode; for tests).
    bool isTimerRunning() const;

    // The parts (for tests).
    ImageCanvas &canvas();
    VideoPanel &videoPanel();
    QToolButton &previousButton();
    QToolButton &pauseButton();
    QToolButton &nextButton();
    QToolButton &endButton();

    // Whether the buttons at the bottom are shown.
    bool areControlsShown() const;

signals:
    // The next (+1) or previous (-1) item in the order of the slide show is wanted.
    void stepRequested(int step);
    // The slide show should end.
    void endRequested();

protected:
    // Arrow keys, Space, Esc.
    void keyPressEvent(QKeyEvent *event) override;
    // Shows the mouse pointer again for a moment.
    void mouseMoveEvent(QMouseEvent *event) override;
    // Mouse movements over the parts (picture, video), which keep them for themselves.
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    // The time of a photo is over.
    void onTimer();
    // The video has been played to its end.
    void onVideoEnded();
    // Hides the mouse pointer and the buttons.
    void onHideCursor();
    // The button ‹: the previous medium.
    void onPrevious();
    // The button ›: the next medium.
    void onNext();
    // Pauses the automatic slide show or lets it go on (Space or the button).
    void togglePause();
    // Hides the hint at the bottom.
    void onHideHint();
    // Looks whether the pointer has moved (over a video, Qt reports no movements on every system).
    void onPointerCheck();

private:
    // Starts the time of the shown photo (automatic and not paused).
    void armTimer();
    // Shows a hint at the bottom for a few seconds (permanently: until it is replaced).
    void showHint(const QString &text, bool permanently = false);
    // Shows (and starts the time until they disappear) or hides the pointer and the buttons.
    void showControls(bool shown);
    // The symbol and tip of the pause button.
    void updatePauseButton();

    SlideshowOptions m_options;
    MediaItem m_item;
    bool m_paused = false;
    bool m_videoPlaying = false;
    QTimer m_timer;
    QTimer m_cursorTimer;
    QTimer m_hintTimer;
    QTimer m_pointerTimer;
    QPoint m_pointer;
    // Members are destroyed in reverse order: widgets before their layouts.
    std::unique_ptr<QVBoxLayout> m_layout;
    std::unique_ptr<QStackedWidget> m_stack;
    std::unique_ptr<ImageCanvas> m_canvas;
    std::unique_ptr<VideoPanel> m_video;
    std::unique_ptr<QWidget> m_bar;
    std::unique_ptr<QHBoxLayout> m_barLayout;
    std::unique_ptr<QToolButton> m_previous;
    std::unique_ptr<QToolButton> m_pause;
    std::unique_ptr<QToolButton> m_next;
    std::unique_ptr<QToolButton> m_end;
    std::unique_ptr<QLabel> m_hint;
    bool m_controlsShown = false;
};

#endif // SLIDESHOW_H
