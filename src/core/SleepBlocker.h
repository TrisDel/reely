#pragma once

#include <QDBusUnixFileDescriptor>
#include <QObject>
#include <QSet>

// Keeps the computer awake (no suspend, no screen blanking) while something
// plays. A desktop (GNOME, KDE...) is asked through the desktop portal, like
// a browser playing a video does; without one (the box under cage, a bare
// window manager) systemd-logind is asked to hold off sleep instead.
// mpv does this itself only with its own window, not inside reely.
//
// Anything can hold it: hold(this, true) while playing, hold(this, false)
// when paused, stopped or gone. Awake while at least one holds.
class SleepBlocker : public QObject
{
    Q_OBJECT
public:
    static SleepBlocker *instance();

    void hold(const QObject *holder, bool on);

    // What is in force right now: "portal", "logind", or "" (nothing).
    QString method() const { return m_method; }

signals:
    void methodChanged();

private:
    explicit SleepBlocker(QObject *parent = nullptr);
    void apply();
    void requestPortal();
    void requestLogind();
    void release();
    void setMethod(const QString &method);

    QSet<const QObject *> m_holders;
    bool m_requesting = false;
    QString m_method;
    QString m_portalHandle;              // the portal's request object, closed to let go
    QDBusUnixFileDescriptor m_logindFd;  // logind lets go when this closes
    bool m_logged = false;
};
