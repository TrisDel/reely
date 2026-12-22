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
    // One key event per character, carrying the character as its text: a
    // TextField inserts event->text(), whatever the key code.
    for (const QChar c : text) {
        if (c.isNull() || (c.category() == QChar::Other_Control && c != QLatin1Char('\n')))
            continue;
        if (c == QLatin1Char('\n')) {
            sendKey(Qt::Key_Return);
            continue;
        }
        const int key = c.isLetterOrNumber() && c.unicode() < 128 ? c.toUpper().unicode()
                                                                  : int(Qt::Key_unknown);
        sendKey(key, QString(c));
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
