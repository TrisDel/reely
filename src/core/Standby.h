#pragma once

#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <functional>

class Updater;

// Standby: the box sleeps with everything in memory and is back within
// seconds. Not every box can (some never come back, or without sound), so it
// is tried first, on the TV: asleep for 20 seconds with the clock to wake it,
// then once more to try the buttons. Only when that went well is it offered,
// and used for the sleep timer and "when nothing happens" if the owner wants.
//
// The sleeping is the helper's (deploy/reely-update-helper, "sleep"), which
// also decides what may wake the box. QML singleton "Standby"; also behind
// /api/power (WebServer::setStandby).
class Standby : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool possible READ possible NOTIFY changed)    // worth trying on this box
    Q_PROPERTY(bool works READ works NOTIFY changed)          // tried, and it went well
    Q_PROPERTY(bool on READ on NOTIFY changed)                // instead of shutting down by itself
    Q_PROPERTY(bool asleep READ asleep NOTIFY changed)        // from going down until it's back
    Q_PROPERTY(QStringList wakers READ wakers NOTIFY changed) // what woke it so far: usb, bluetooth, network
    Q_PROPERTY(bool lost READ lost NOTIFY changed)            // the last try: it never came back

public:
    explicit Standby(QObject *parent = nullptr);
    ~Standby() override;
    void setUpdater(Updater *updater);
    using TonePlayer = std::function<void(const QString &device, std::function<void(const QString &error)> done)>;
    void setTonePlayer(TonePlayer player) { m_tone = std::move(player); }
    // Whether Bluetooth may wake the box right now (Bluetooth::canWake).
    void setBluetooth(std::function<bool()> wakes) { m_bluetooth = std::move(wakes); }
    void setDelay(int ms) { m_delayMs = ms; }                 // tests

    bool possible() const;
    bool works() const { return m_works; }
    bool on() const { return m_works && m_on; }
    bool asleep() const { return m_asleep; }
    QStringList wakers() const { return m_wakers; }
    bool lost() const { return m_lost; }
    QVariantMap status() const;                               // {possible, works, on}

    // Sleep now. false: not now (updates are being installed, or it's
    // already on its way). woke() or failed() follows.
    Q_INVOKABLE bool sleep();
    Q_INVOKABLE bool tryIt();                                 // 20 seconds
    Q_INVOKABLE bool tryButton();                             // a minute at most
    Q_INVOKABLE void setWorks(bool works);
    Q_INVOKABLE void setOn(bool on);
    Q_INVOKABLE void playSound();
    Q_INVOKABLE void dismissLost();

signals:
    void changed();
    void aboutToSleep();                                      // what plays stops, so its place is saved
    // what: "" | "try" | "button"; by: "clock" | "usb" | "bluetooth" | "network" | "" (unknown)
    void woke(const QString &what, int seconds, const QString &by);
    void failed(const QString &message);

private:
    bool start(const QString &what, int wake);
    void answered(const QString &id, bool ok, const QString &message);

    QPointer<Updater> m_updater;
    TonePlayer m_tone;
    std::function<bool()> m_bluetooth;
    QString m_what, m_id;
    QStringList m_wakers;
    bool m_works = false, m_on = false, m_asleep = false, m_lost = false;
    int m_delayMs = 2000;
};
