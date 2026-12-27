#include "longpress.h"
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QMouseEvent>
#include <QWidget>

// Watches presses on widget.
LongPress::LongPress(QWidget &widget)
    : QObject(nullptr)
    , m_widget(widget)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(kDelayMs);
    connect(&m_timer, &QTimer::timeout, this, &LongPress::onTimeout);
    widget.installEventFilter(this);
}

// Starts, cancels or completes a long press.
bool LongPress::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != &m_widget)
        return false;
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick: { // a double tap held down counts as well
        const QMouseEvent &mouse = static_cast<const QMouseEvent &>(*event);
        m_fired = false;
        if (mouse.button() == Qt::LeftButton && mouse.modifiers() == Qt::NoModifier) {
            m_position = mouse.position().toPoint();
            m_global = mouse.globalPosition().toPoint();
            m_timer.start();
        } else {
            m_timer.stop();
        }
        return false;
    }
    case QEvent::MouseMove: {
        const QMouseEvent &mouse = static_cast<const QMouseEvent &>(*event);
        if (m_timer.isActive() && (mouse.position().toPoint() - m_position).manhattanLength() > kSlop)
            m_timer.stop();
        return m_fired && (mouse.buttons() & Qt::LeftButton); // no dragging after the menu
    }
    case QEvent::MouseButtonRelease: {
        m_timer.stop();
        const bool fired = m_fired;
        m_fired = false;
        return fired; // the menu is open: lifting the finger does nothing else
    }
    case QEvent::Hide:
        m_timer.stop();
        return false;
    default:
        return false;
    }
}

// Held long enough: the context menu.
void LongPress::onTimeout()
{
    if (!m_widget.isVisible())
        return;
    m_fired = true;
    QContextMenuEvent menu(QContextMenuEvent::Mouse, m_position, m_global);
    QCoreApplication::sendEvent(&m_widget, &menu);
}
