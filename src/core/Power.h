#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QVariantMap>
#include <qqmlintegration.h>

// When the box switches itself off: the sleep timer (30 minutes … 2 hours,
// or at the end of what plays) and "when nothing happens" (2, 4 or 6 hours
// with nothing playing, no remote, no game). Either way the TV first counts
// down a minute ("press any button to stay on"); any key or remote press
// stops it. At zero: shutDownNow() (main.cpp: Updater::shutDownBox).
// QML singleton "Power"; also behind /api/power (WebServer::setPower).
class Power : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString sleepMode READ sleepMode NOTIFY changed)          // "" | "timer" | "end"
    Q_PROPERTY(int sleepMinutesLeft READ sleepMinutesLeft NOTIFY changed)
    Q_PROPERTY(int idleHours READ idleHours NOTIFY changed)
    Q_PROPERTY(bool warning READ warning NOTIFY changed)
    Q_PROPERTY(int warningSeconds READ warningSeconds NOTIFY changed)
    Q_PROPERTY(QString warningReason READ warningReason NOTIFY changed)   // "sleep" | "idle"
    Q_PROPERTY(bool busy READ busy WRITE setBusy NOTIFY changed)          // playing, a game, updating

public:
    explicit Power(QObject *parent = nullptr);
    ~Power() override;

    QString sleepMode() const { return m_sleepMode; }
    int sleepMinutesLeft() const;
    int idleHours() const { return m_idleHours; }
    bool warning() const { return m_warningLeft > 0; }
    int warningSeconds() const { return m_warningLeft; }
    QString warningReason() const { return m_warningReason; }
    bool busy() const { return m_busy; }
    void setBusy(bool busy);

    // minutes 0: off. 1 … 600.
    Q_INVOKABLE bool setSleepMinutes(int minutes);
    Q_INVOKABLE void setSleepAtEnd();       // when what plays ends (or is stopped)
    Q_INVOKABLE void clearSleep();
    Q_INVOKABLE bool setIdleHours(int hours);   // 0 (never), 1 … 24
    // A key, a remote press, the phone: someone is there. Stops a countdown
    // (and the sleep timer that started it).
    Q_INVOKABLE void activity();
    // The player closed: the end of what played.
    Q_INVOKABLE void playbackEnded();

    // {sleep: {mode, minutesLeft}, idleHours, warning, warningSeconds, warningReason}
    QVariantMap status() const;

    // Tests: shorter waits.
    void setTimings(int warningSeconds, qint64 hourMs);

signals:
    void changed();
    void shutDownNow();

private:
    void tick();
    void startWarning(const QString &reason);

    QString m_sleepMode;
    qint64 m_sleepEndsAt = 0;          // ms since the epoch
    int m_idleHours = 0;
    bool m_busy = false;
    QElapsedTimer m_idle;              // since the last activity (or the end of being busy)
    int m_warningLeft = 0;
    QString m_warningReason;
    QTimer m_tick;
    int m_warningFrom = 60;
    qint64 m_hourMs = 3600 * 1000;
    int m_lastMinutes = -1;
};
