#include "AudioLevel.h"

#include <QCoreApplication>
#include <QSettings>

AudioLevel *AudioLevel::instance()
{
    static AudioLevel *level = new AudioLevel(QCoreApplication::instance());
    return level;
}

AudioLevel::AudioLevel(QObject *parent)
    : QObject(parent)
{
    QSettings s;
    m_volume = qBound(0, s.value(QStringLiteral("state/volume"), 100).toInt(), 100);
    m_muted = s.value(QStringLiteral("state/muted"), false).toBool();
}

void AudioLevel::save() const
{
    QSettings s;
    s.setValue(QStringLiteral("state/volume"), m_volume);
    s.setValue(QStringLiteral("state/muted"), m_muted);
}

void AudioLevel::setVolume(int volume)
{
    volume = qBound(0, volume, 100);
    if (volume == m_volume && !m_muted) {
        emit shown();       // the same again: still show it
        return;
    }
    m_volume = volume;
    m_muted = false;
    save();
    emit changed();
    emit shown();
}

void AudioLevel::step(int delta)
{
    if (qBound(0, m_volume + delta, 100) == m_volume && !m_muted) {
        emit shown();       // at the end already: still show where it is
        return;
    }
    setVolume(m_volume + delta);
}

void AudioLevel::setMuted(bool muted)
{
    if (muted == m_muted)
        return;
    m_muted = muted;
    save();
    emit changed();
    emit shown();
}

void AudioLevel::setHushed(bool hushed)
{
    if (hushed == m_hushed)
        return;
    m_hushed = hushed;
    emit changed();
}
