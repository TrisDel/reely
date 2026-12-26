#include "AudioOptions.h"

#include <QByteArray>
#include <QSettings>
#include <QStringList>
#include <algorithm>
#include <mpv/client.h>

void applyAudioOptions(mpv_handle *mpv, bool live)
{
    const auto opt = [mpv](const char *name, const char *value) { mpv_set_option_string(mpv, name, value); };
    // Audio passthrough to a receiver/soundbar, from ~/.config/reely/reely.conf:
    //   [audio]
    //   passthrough=ac3,eac3,dts,dts-hd,truehd
    //   maxChannels=8
    // Without it mpv decodes everything to PCM, which works with any TV.
    const QSettings settings;
    // Where the sound goes: ALSA's default, which reely-setup points at the
    // HDMI output with the TV (/etc/asound.conf, through the mixer with a
    // large buffer: straight to the hardware it stuttered). [audio] device=
    // (an mpv audio device) overrides it. Unquoted in reely.conf, a value
    // like alsa/plughw:CARD=x,DEV=5 reads as a list: joined back here.
    const QVariant deviceValue = settings.value("audio/device");
    const QString configuredDevice = (deviceValue.typeId() == QMetaType::QStringList
                                          ? deviceValue.toStringList().join(QLatin1Char(','))
                                          : deviceValue.toString()).trimmed();
    if (live) {
        // The output itself changes with a restart (SoundCheck).
    } else if (!configuredDevice.isEmpty()) {
        opt("audio-device", configuredDevice.toUtf8().constData());
        qInfo("reely: sound to %s (audio/device in reely.conf)", qPrintable(configuredDevice));
    } else {
        qInfo("reely: sound to ALSA's default output (/etc/asound.conf)");
    }
    // Lip sync: [audio] delayMs, negative = sound earlier (for a TV that
    // shows the picture late, or early). Within +/- 2 s.
    const int delayMs = std::clamp(settings.value("audio/delayMs", 0).toInt(), -2000, 2000);
    if (delayMs != 0 || live) {
        opt("audio-delay", QByteArray::number(delayMs / 1000.0, 'f', 3).constData());
        qInfo("reely: sound shifted by %d ms", delayMs);
    }
    const QVariant raw = settings.value("audio/passthrough");
    const QByteArray spdif = (raw.typeId() == QMetaType::QStringList ? raw.toStringList().join(QLatin1Char(',')) : raw.toString())
                                 .remove(' ').toLower().toUtf8();
    if (!spdif.isEmpty() || live) {
        opt("audio-spdif", spdif.constData());
        qInfo("reely: audio passthrough: %s", spdif.constData());
    }
    const int channels = settings.value("audio/maxChannels", 0).toInt();
    if (channels == 2)
        opt("audio-channels", "stereo");
    else if (channels == 6)
        opt("audio-channels", "5.1,stereo");
    else if (channels == 8)
        opt("audio-channels", "7.1,5.1,stereo");
    else
        opt("audio-channels", "auto-safe");
}
