#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QFileSystemWatcher;
class QQuickWindow;
class QSocketNotifier;

// Real controllers (PlayStation, Xbox, Switch Pro...), QML singleton
// `Gamepads`: which are connected, and using one as reely's remote. RetroArch
// reads them by itself in a game; there reely only looks at the middle
// button (PS, Xbox, Home), which held for a second leaves the game.
//
//   directions, left stick   the arrows, repeating while held
//   the lower button         OK (Cross, A)       held: the menu
//   the right button         Back (Circle, B)    held: home
//   Nintendo's: A is OK and B is Back, as on their consoles
//   the other two            the menu (Triangle and Square, X and Y)
//   Options / Start          play or pause
//   L1, R1                   previous, next
//   PS / Xbox / Home         home
//
// They're read from the kernel (/dev/input/event*, group input), found as
// they come and go. The phones' pads (deploy/reely-gamepad-helper) are left out.
class Gamepads : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QStringList names READ names NOTIFY changed)
    Q_PROPERTY(QStringList cabled READ cabled NOTIFY changed)   // those not over Bluetooth

public:
    explicit Gamepads(QObject *parent = nullptr);
    ~Gamepads() override;

    void setWindow(QQuickWindow *window);      // where the keys go; starts looking
    void setInGame(bool inGame);
    QStringList names() const;
    QStringList cabled() const;

    // One controller, by an open file (closed when it goes). Public for the
    // tests, which hand in a pipe.
    struct Info {
        QString name;
        int vendor = 0;
        int min = -32768, max = 32767;         // of the left stick
        bool bluetooth = false;
    };
    void add(const QString &path, int fd, const Info &info);
    static QString niceName(const Info &info);
    QString leaveHint() const;                 // "Hold the PS button...", "" without a controller

    static constexpr int kRepeatDelayMs = 400, kRepeatMs = 110, kLeaveMs = 1000;

signals:
    void changed();
    void connected(const QString &name, const QString &hint);   // hint: which button is what
    void disconnected(const QString &name);
    void unreadable();                         // there's one, but reely may not read it
    void leaveGame();

private:
    struct Pad {
        QString path;
        Info info;
        int fd = -1;
        QSocketNotifier *notifier = nullptr;
        int hatX = 0, hatY = 0, stickX = 0, stickY = 0;
        QByteArray rest;                       // of an event that came in parts
        bool lost = false;                     // the kernel dropped some: until the next report
    };
    void scan();
    void read(Pad *pad);
    void event(Pad *pad, int type, int code, int value);
    void button(Pad *pad, int code, bool down);
    void remove(Pad *pad);
    void direction();                          // what all of them together point at
    void send(int key, bool down, bool repeat = false);
    void tap(int key) { send(key, true); send(key, false); }
    void letGo();

    QPointer<QQuickWindow> m_window;
    QFileSystemWatcher *m_watcher = nullptr;
    QTimer m_rescan, m_repeat, m_leave;
    QHash<QString, Pad *> m_pads;
    QHash<int, int> m_down;                    // button code -> the key it holds down
    int m_arrow = 0;
    int m_tries = 0;
    bool m_inGame = false;
    bool m_told = false;
    bool m_starting = false;                   // those there already aren't news
};
