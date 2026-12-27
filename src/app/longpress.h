#ifndef LONGPRESS_H
#define LONGPRESS_H

#include <QObject>
#include <QPoint>
#include <QTimer>

class QWidget;

// Opens the context menu of a widget when it is pressed and held without moving
// (for touch screens such as the iPad, which have no right button): after kDelayMs a
// context menu event is sent to the widget, exactly as a right click would.
// The rest of that press (moving, lifting the finger) is then swallowed, so it does not
// also select, drag or open something.
class LongPress : public QObject
{
    Q_OBJECT
public:
    // How long a press has to be held, and how far it may move meanwhile.
    static constexpr int kDelayMs = 500;
    static constexpr int kSlop = 12;

    // Watches presses on widget (not on its children).
    explicit LongPress(QWidget &widget);

protected:
    // Starts, cancels or completes a long press.
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    // The press was held long enough: show the context menu.
    void onTimeout();

private:
    QWidget &m_widget;
    QTimer m_timer;
    QPoint m_position;  // of the press, in the widget
    QPoint m_global;    // of the press, on the screen
    bool m_fired = false; // the context menu was opened by the current press
};

#endif // LONGPRESS_H
