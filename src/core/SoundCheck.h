#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>
#include <functional>
#include <QtQml/qqmlregistration.h>

class Updater;

// The Sound check of the web page and of the TV's settings (QML singleton
// `Sound`): what reely does with sound right now, a test
// tone on any output, and "use this one".
//  * status(): reely's own volume and mute, where the sound goes
//    (/etc/asound.conf as reely-setup wrote it, or an [audio] device in
//    reely.conf), every playback output from ALSA's lists, and which card
//    a TV is plugged into (its HDMI ELD: monitor_present, monitor_name).
//  * test(): a two-second tone on one output (the tone player is libmpv in
//    the app, a stand-in in tests).
//  * use(): the sound to that output for good: the root helper rewrites
//    /etc/asound.conf, then reely restarts so its players open the new one.
// Paths: REEL_ASOUND (/proc/asound), REEL_ASOUND_CONF (/etc/asound.conf).
class SoundCheck : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Sound)
    QML_SINGLETON
public:
    // device: an mpv audio device ("alsa/plughw:CARD=PCH,DEV=3" or
    // "alsa/default"); done(error) when it's over, error empty if it played.
    using TonePlayer = std::function<void(const QString &device, std::function<void(const QString &error)> done)>;

    explicit SoundCheck(Updater *updater = nullptr, QObject *parent = nullptr);
    void setUpdater(Updater *updater);
    void setTonePlayer(TonePlayer player) { m_tone = std::move(player); }

    Q_INVOKABLE QVariantMap status() const;
    // Return an error for the page, or an empty string.
    Q_INVOKABLE QString test(const QString &card, int dev);
    Q_INVOKABLE QString use(const QString &card, int dev);
    void unmute();

signals:
    void changed();                          // a test or a "use" got further
    void restartRequested();

private:
    struct Output { int index; QString card, cardName; int dev; QString name; bool hdmi; };
    QList<Output> outputs() const;
    const Output *find(const QList<Output> &list, const QString &card, int dev) const;
    QVariantMap current() const;

    Updater *m_updater = nullptr;
    TonePlayer m_tone;
    QString m_asound;
    QString m_asoundConf;
    QVariantMap m_test;      // {card, dev, state: playing|done|failed, error}
    QString m_useId;         // a "use" waiting for the helper
    QVariantMap m_use;       // {card, dev, state: working|done|failed, message}
};
