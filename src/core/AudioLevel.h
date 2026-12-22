#pragma once

#include <QObject>

// reely's own volume and mute, shared by every player (films, highlights)
// and changed from the phone remote or a remote's volume keys. It is mpv's
// software volume, so it never touches the TV's own volume. Remembered in
// reely.conf ([state] volume, muted) so a restart keeps the level.
class AudioLevel : public QObject
{
    Q_OBJECT
public:
    static AudioLevel *instance();

    int volume() const { return m_volume; }   // 0..100
    bool muted() const { return m_muted; }

    void setVolume(int volume);   // also unmutes, like a TV does
    void step(int delta);
    void setMuted(bool muted);

signals:
    void changed();

private:
    explicit AudioLevel(QObject *parent = nullptr);
    void save() const;

    int m_volume = 100;
    bool m_muted = false;
};
