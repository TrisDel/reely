#include "RemoteControl.h"

#include <QCoreApplication>
#include <QHash>
#include <QKeyEvent>
#include <QQuickWindow>

RemoteControl::RemoteControl(QQuickWindow *window, QObject *parent)
    : QObject(parent)
    , m_window(window)
{
    m_timer.setInterval(kRepeatMs);
    connect(&m_timer, &QTimer::timeout, this, &RemoteControl::next);
}

int RemoteControl::keyFor(const QString &name)
{
    static const QHash<QString, int> keys{
        {QStringLiteral("up"), Qt::Key_Up},
        {QStringLiteral("down"), Qt::Key_Down},
        {QStringLiteral("left"), Qt::Key_Left},
        {QStringLiteral("right"), Qt::Key_Right},
        {QStringLiteral("ok"), Qt::Key_Return},
        {QStringLiteral("enter"), Qt::Key_Return},
        {QStringLiteral("back"), Qt::Key_Escape},
        {QStringLiteral("play"), Qt::Key_MediaTogglePlayPause},
        {QStringLiteral("menu"), Qt::Key_Menu},
        {QStringLiteral("home"), Qt::Key_HomePage},
        {QStringLiteral("stop"), Qt::Key_MediaStop},
        {QStringLiteral("backspace"), Qt::Key_Backspace},
    };
    return keys.value(name, 0);
}

bool RemoteControl::press(const QString &name, int count)
{
    const int key = keyFor(name);
    if (!key)
        return false;
    // Deleting typed letters: all at once. Spaced out, the last ones would
    // land after the letters typed next and take those away instead (what
    // a phone keyboard does when it corrects a word).
    if (key == Qt::Key_Backspace) {
        m_queue.clear();
        for (int i = qBound(1, count, kMaxText); i > 0; --i)
            sendKey(key);
        return true;
    }
    count = qBound(1, count, kMaxRepeat);
    // A new direction replaces what's left of the last swipe.
    if (!m_queue.isEmpty() && m_queue.head() != key)
        m_queue.clear();
    // Nothing waiting: the first one goes now, the rest follow spaced out.
    if (m_queue.isEmpty()) {
        sendKey(key);
        --count;
        m_timer.start();
    }
    for (int i = 0; i < count && m_queue.size() < kMaxRepeat; ++i)
        m_queue.enqueue(key);
    return true;
}

void RemoteControl::next()
{
    if (m_queue.isEmpty()) {
        m_timer.stop();
        return;
    }
    sendKey(m_queue.dequeue());
}

void RemoteControl::type(const QString &text)
{
    // One key event per character, carrying the character as its text, and no
    // key code: with one, C, X, P and the space would count as a remote
    // control's buttons (menu, stop, play; see RemoteInput) and never arrive
    // as letters. Everything that takes typing goes by event->text().
    for (const QChar c : text) {
        if (c == QLatin1Char('\n'))
            sendKey(Qt::Key_Return);
        else if (!c.isNull() && c.category() != QChar::Other_Control)
            sendKey(Qt::Key_unknown, QString(c));
    }
}

void RemoteControl::sendKey(int key, const QString &text)
{
    if (!m_window)
        return;
    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier, text);
    QCoreApplication::sendEvent(m_window, &press);
    QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier, text);
    QCoreApplication::sendEvent(m_window, &release);
}
