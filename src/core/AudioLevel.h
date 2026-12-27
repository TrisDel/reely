#pragma once

#include <QObject>
#include <QJSEngine>
#include <QQmlEngine>

// reely's own volume and mute, shared by every player (films, highlights)
// and changed from the phone remote or a remote's volume keys. It is mpv's
// software volume, so it never touches the TV's own volume. Remembered in
// reely.conf ([state] volume, muted) so a restart keeps the level.
class AudioLevel : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Volume)
    QML_SINGLETON
    // For the volume on the TV (VolumeBadge.qml).
    Q_PROPERTY(int volume READ volume NOTIFY changed)
    Q_PROPERTY(bool muted READ muted NOTIFY changed)
public:
    static AudioLevel *instance();
    static AudioLevel *create(QQmlEngine *, QJSEngine *)
    {
        QJSEngine::setObjectOwnership(instance(), QJSEngine::CppOwnership);
        return instance();
    }

    int volume() const { return m_volume; }   // 0..100
    bool muted() const { return m_muted; }

    void setVolume(int volume);   // also unmutes, like a TV does
    void step(int delta);
    void setMuted(bool muted);
    // Softer for a moment, while somebody speaks to reely. Not kept.
    void setHushed(bool hushed);
    double heard() const { return m_hushed ? m_volume * 0.25 : m_volume; }   // for the players

signals:
    void changed();
    // The volume or mute was changed by somebody (not the hush for voice).
    void shown();

private:
    explicit AudioLevel(QObject *parent = nullptr);
    void save() const;

    int m_volume = 100;
    bool m_muted = false, m_hushed = false;
};
