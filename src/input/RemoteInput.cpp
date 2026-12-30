#include "RemoteInput.h"

#include "core/AudioLevel.h"

#include <QCoreApplication>
#include <QKeyEvent>
#include <QQuickItem>
#include <QQuickWindow>

RemoteInput::RemoteInput(QQuickWindow *window, QObject *parent)
    : QObject(parent)
    , m_window(window)
{
    m_longTimer.setSingleShot(true);
    m_longTimer.setInterval(kLongPressMs);
    connect(&m_longTimer, &QTimer::timeout, this, &RemoteInput::onLongPress);
    window->installEventFilter(this);
}

RemoteInput::Button RemoteInput::buttonFor(int key)
{
    switch (key) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Select:
        return Button::Select;
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
    case Qt::Key_Back:
        return Button::Back;
    case Qt::Key_Space:
    case Qt::Key_MediaTogglePlayPause:
    case Qt::Key_MediaPlay:
    case Qt::Key_MediaPause:
        return Button::PlayPause;
    default:
        return Button::None;
    }
}

bool RemoteInput::focusIsTextInput() const
{
    const QQuickItem *item = m_window ? m_window->activeFocusItem() : nullptr;
    return item && (item->inherits("QQuickTextInput") || item->inherits("QQuickTextEdit"));
}

// A page of reely's own letters (search, the admin login) says so with a
// property takesText, on the focused item or anything it is in.
bool RemoteInput::focusTakesLetters() const
{
    for (const QQuickItem *item = m_window ? m_window->activeFocusItem() : nullptr; item; item = item->parentItem())
        if (item->property("takesText").toBool())
            return true;
    return false;
}

void RemoteInput::inject(int key, Qt::KeyboardModifiers mods)
{
    if (!m_window)
        return;
    m_injecting = true;
    QKeyEvent press(QEvent::KeyPress, key, mods);
    QCoreApplication::sendEvent(m_window, &press);
    QKeyEvent release(QEvent::KeyRelease, key, mods);
    QCoreApplication::sendEvent(m_window, &release);
    m_injecting = false;
}

void RemoteInput::onLongPress()
{
    m_longFired = true;
    switch (m_held) {
    case Button::Select: inject(Qt::Key_Menu); break;
    case Button::Back: inject(Qt::Key_HomePage); break;
    case Button::PlayPause: inject(Qt::Key_MediaStop); break;
    case Button::None: break;
    }
}

bool RemoteInput::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() != QEvent::KeyPress && event->type() != QEvent::KeyRelease)
        return QObject::eventFilter(watched, event);
    if (m_injecting)
        return false;
    auto *ke = static_cast<QKeyEvent *>(event);
    const bool press = event->type() == QEvent::KeyPress;
    if (press)
        emit activity();
    if (focusIsTextInput())
        return false;

    // A real keyboard on such a page: C, X and the space are letters there.
    if ((ke->key() == Qt::Key_C || ke->key() == Qt::Key_X || ke->key() == Qt::Key_Space)
        && !ke->text().isEmpty() && focusTakesLetters())
        return false;

    // FLIRC "Kodi" profile extras.
    if (ke->modifiers() == Qt::NoModifier && (ke->key() == Qt::Key_C || ke->key() == Qt::Key_X)) {
        if (press && !ke->isAutoRepeat())
            inject(ke->key() == Qt::Key_C ? Qt::Key_Menu : Qt::Key_MediaStop);
        return true;
    }

    // A remote's or keyboard's own volume keys: reely's volume (see AudioLevel).
    switch (ke->key()) {
    case Qt::Key_VolumeUp:
    case Qt::Key_VolumeDown:
        if (press)
            AudioLevel::instance()->step(ke->key() == Qt::Key_VolumeUp ? 5 : -5);
        return true;
    case Qt::Key_VolumeMute:
        if (press && !ke->isAutoRepeat())
            AudioLevel::instance()->setMuted(!AudioLevel::instance()->muted());
        return true;
    case Qt::Key_PowerOff:
    case Qt::Key_PowerDown:
    case Qt::Key_Sleep:
    case Qt::Key_Suspend:
    case Qt::Key_Standby:
        if (press && !ke->isAutoRepeat())
            emit powerPressed();
        return true;
    default:
        break;
    }

    const Button button = buttonFor(ke->key());
    if (button == Button::None)
        return false; // arrows and everything else: untouched, no delay

    if (press) {
        if (ke->isAutoRepeat())
            return true; // held: wait for the timer or the release
        m_held = button;
        m_heldKey = ke->key();
        m_heldMods = ke->modifiers();
        m_longFired = false;
        m_longTimer.start();
        return true;
    }

    // Release. Autorepeat sends release/press pairs while held: ignore those.
    if (ke->isAutoRepeat())
        return true;
    if (m_held == Button::None || ke->key() != m_heldKey)
        return true; // release of a press we never saw (e.g. app just started)
    m_longTimer.stop();
    const bool wasLong = m_longFired;
    const int key = m_heldKey;
    const Qt::KeyboardModifiers mods = m_heldMods;
    m_held = Button::None;
    if (!wasLong)
        inject(key, mods);
    return true;
}
