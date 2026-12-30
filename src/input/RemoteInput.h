#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>

class QKeyEvent;
class QQuickWindow;

// Turns a 7-button remote into a richer one, Apple TV style, by giving the
// three non-arrow buttons a long press:
//
//   Select      short: Enter            long: Menu        (context menu)
//   Back/Menu   short: Escape           long: Home        (go to home screen)
//   Play/Pause  short: Play/Pause       long: Stop
//
// It filters key events for the window and re-sends them as ordinary key
// presses, so QML only ever handles plain keys (Qt::Key_Menu,
// Qt::Key_HomePage, ...). A keyboard or remote that has real Menu/Home/Stop
// keys works the same way without holding anything.
//
// Short actions fire on release, which is what makes a long press possible.
// Arrows are never delayed. Text fields get raw keys, so typing still works.
//
// FLIRC's Kodi profile keys are mapped as well: C (context menu) -> Menu,
// X (stop) -> Stop.
class RemoteInput : public QObject
{
    Q_OBJECT
public:
    explicit RemoteInput(QQuickWindow *window, QObject *parent = nullptr);

    static constexpr int kLongPressMs = 450;

signals:
    // Any key at all was pressed (used for the screensaver's idle timer).
    void activity();
    // The box's power button (or a remote's power or sleep key): Debian leaves
    // its short press to reely (reely-setup).
    void powerPressed();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    enum class Button { None, Select, Back, PlayPause };

    static Button buttonFor(int key);
    bool focusIsTextInput() const;
    bool focusTakesLetters() const;
    void onLongPress();
    void inject(int key, Qt::KeyboardModifiers mods = Qt::NoModifier);

    QPointer<QQuickWindow> m_window;
    QTimer m_longTimer;
    Button m_held = Button::None;
    int m_heldKey = 0;
    Qt::KeyboardModifiers m_heldMods;
    bool m_longFired = false;
    bool m_injecting = false;
};
