#pragma once

#include <QObject>
#include <QPointer>
#include <QQueue>
#include <QTimer>

class QQuickWindow;

// The phone remote's buttons, turned into key presses for the window. They
// go through the window like a real remote's keys, so RemoteInput sees them
// too (Select becomes Enter, the screensaver wakes...).
//
//   up down left right ok back play     the remote's own buttons
//   menu home stop                      what holding OK / Back / Play does
//   enter backspace                     while typing into a text field
//
// A swipe sends one key several times; they're spaced out a little so the
// TV shows the focus moving instead of jumping.
class RemoteControl : public QObject
{
    Q_OBJECT
public:
    explicit RemoteControl(QQuickWindow *window, QObject *parent = nullptr);

    static constexpr int kMaxRepeat = 20;
    static constexpr int kRepeatMs = 45;
    static constexpr int kMaxText = 200;   // letters in one go, typed or deleted

    // False for a name it doesn't know. count is clamped to 1..kMaxRepeat
    // (backspace: 1..kMaxText).
    bool press(const QString &name, int count = 1);
    // Typed text, for whatever text field has the focus.
    void type(const QString &text);

    static int keyFor(const QString &name);

private:
    void sendKey(int key, const QString &text = {});
    void next();

    QPointer<QQuickWindow> m_window;
    QQueue<int> m_queue;
    QTimer m_timer;
};
