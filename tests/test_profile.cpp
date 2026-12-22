// What reely tells Jellyfin it can play, for different hardware.
#include <QJsonArray>
#include <QTest>

#include "library/DeviceProfile.h"

namespace {
QString directCodecs(const QJsonObject &p)
{
    return p.value("DirectPlayProfiles").toArray().at(0).toObject().value("VideoCodec").toString();
}
QJsonArray codecProfiles(const QJsonObject &p) { return p.value("CodecProfiles").toArray(); }
} // namespace

class TestProfile : public QObject
{
    Q_OBJECT
private slots:
    void noGpu()
    {
        const QJsonObject p = DeviceProfile::build(HardwareCaps{}, PlaybackSettings{});
        const QString c = directCodecs(p);
        QVERIFY(c.contains("h264"));   // fine on the CPU
        QVERIFY(!c.contains("hevc"));  // too heavy without the GPU
        QVERIFY(!c.contains("av1"));
        // Transcodes to H.264 (no HEVC decode here).
        QCOMPARE(p.value("TranscodingProfiles").toArray().at(0).toObject().value("VideoCodec").toString(),
                 QStringLiteral("h264"));
    }

    void gk41()
    {
        // J4125: H.264, HEVC incl. 10-bit, VP9; no AV1.
        HardwareCaps caps;
        caps.driver = "iHD"; caps.h264 = caps.hevc = caps.hevc10 = caps.vp9 = caps.vp9_10 = true;
        const QJsonObject p = DeviceProfile::build(caps, PlaybackSettings{});
        const QString c = directCodecs(p);
        QVERIFY(c.contains("hevc"));
        QVERIFY(c.contains("vp9"));
        QVERIFY(!c.contains("av1"));   // -> AV1 files get transcoded
        QCOMPARE(codecProfiles(p).size(), 1); // only the audio-channels limit
        QVERIFY(p.value("TranscodingProfiles").toArray().at(0).toObject()
                    .value("VideoCodec").toString().startsWith("hevc"));
    }

    void hevc8bitOnly()
    {
        HardwareCaps caps;
        caps.driver = "old"; caps.h264 = caps.hevc = true;
        const QJsonArray cps = codecProfiles(DeviceProfile::build(caps, PlaybackSettings{}));
        bool limited = false;
        for (const QJsonValue &v : cps)
            if (v.toObject().value("Codec").toString() == "hevc")
                limited = v.toObject().value("Conditions").toArray().at(0).toObject().value("Value").toString() == "8";
        QVERIFY(limited); // 10-bit HEVC (HDR) gets transcoded
    }

    void directPlayEverything()
    {
        PlaybackSettings s;
        s.directPlayEverything = true;
        const QString c = directCodecs(DeviceProfile::build(HardwareCaps{}, s));
        QVERIFY(c.contains("hevc"));
        QVERIFY(c.contains("av1"));
    }

    void passthroughShapesTranscodeAudio()
    {
        PlaybackSettings s;
        s.passthrough = {"ac3", "eac3"};
        s.maxAudioChannels = 6;
        const QJsonObject t = DeviceProfile::build(HardwareCaps{}, s)
                                  .value("TranscodingProfiles").toArray().at(0).toObject();
        QVERIFY(t.value("AudioCodec").toString().startsWith("ac3") || t.value("AudioCodec").toString().startsWith("eac3"));
        QCOMPARE(t.value("MaxAudioChannels").toString(), QStringLiteral("6"));
    }
};

QTEST_GUILESS_MAIN(TestProfile)
#include "test_profile.moc"
