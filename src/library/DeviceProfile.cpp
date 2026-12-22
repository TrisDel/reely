#include "DeviceProfile.h"

#include <QJsonArray>

namespace {

QJsonObject condition(const char *cond, const char *property, const QString &value)
{
    return {{"Condition", cond}, {"Property", property}, {"Value", value}, {"IsRequired", false}};
}

} // namespace

QStringList DeviceProfile::directPlayVideoCodecs(const HardwareCaps &caps, const PlaybackSettings &s)
{
    if (s.directPlayEverything)
        return {"h264", "hevc", "vp9", "av1", "mpeg2video", "mpeg4", "vc1", "vp8", "msmpeg4v3"};

    // H.264, MPEG-2/4 and VC-1 are cheap enough for the CPU even without the
    // GPU; HEVC, VP9 and AV1 only when the GPU decodes them.
    QStringList codecs{"h264", "mpeg2video", "mpeg4", "vc1", "vp8", "msmpeg4v3"};
    if (caps.hevc || caps.hevc10)
        codecs << "hevc";
    if (caps.vp9)
        codecs << "vp9";
    if (caps.av1)
        codecs << "av1";
    return codecs;
}

QJsonObject DeviceProfile::build(const HardwareCaps &caps, const PlaybackSettings &s)
{
    const QStringList video = directPlayVideoCodecs(caps, s);
    // mpv decodes all common audio itself; passthrough only changes what
    // reaches the receiver, not what can be played.
    const QString audio = QStringLiteral("aac,mp3,mp2,ac3,eac3,dts,truehd,flac,alac,opus,vorbis,pcm_s16le,pcm_s24le");

    QJsonArray codecProfiles;
    // HEVC/VP9 at 10-bit (HDR) need the GPU's 10-bit support specifically.
    if (!s.directPlayEverything && caps.hevc && !caps.hevc10)
        codecProfiles.append(QJsonObject{{"Type", "Video"}, {"Codec", "hevc"},
            {"Conditions", QJsonArray{condition("LessThanEqual", "VideoBitDepth", "8")}}});
    if (!s.directPlayEverything && caps.vp9 && !caps.vp9_10)
        codecProfiles.append(QJsonObject{{"Type", "Video"}, {"Codec", "vp9"},
            {"Conditions", QJsonArray{condition("LessThanEqual", "VideoBitDepth", "8")}}});
    codecProfiles.append(QJsonObject{{"Type", "VideoAudio"},
        {"Conditions", QJsonArray{condition("LessThanEqual", "AudioChannels", QString::number(s.maxAudioChannels))}}});

    // When transcoding: HEVC if this GPU decodes it (better quality per bit),
    // otherwise H.264. Audio as AC3/E-AC3 when the receiver takes it as-is.
    QStringList transcodeVideo;
    if (caps.hevc || s.directPlayEverything) transcodeVideo << "hevc";
    transcodeVideo << "h264";
    QStringList transcodeAudio{"aac"};
    for (const QString &c : {QStringLiteral("eac3"), QStringLiteral("ac3")})
        if (s.passthrough.contains(c)) transcodeAudio.prepend(c);

    QJsonArray subtitles;
    for (const char *f : {"srt", "subrip", "ass", "ssa", "vtt", "webvtt"}) {
        subtitles.append(QJsonObject{{"Format", f}, {"Method", "Embed"}});
        subtitles.append(QJsonObject{{"Format", f}, {"Method", "External"}});
    }
    for (const char *f : {"pgssub", "pgs", "dvdsub", "dvbsub"})
        subtitles.append(QJsonObject{{"Format", f}, {"Method", "Embed"}});

    return {
        {"Name", "reely"},
        {"MaxStreamingBitrate", s.maxBitrate},
        {"MaxStaticBitrate", s.maxBitrate},
        {"DirectPlayProfiles", QJsonArray{QJsonObject{
            {"Type", "Video"},
            {"Container", "mkv,mp4,m4v,mov,webm,ts,m2ts,mpegts,avi,wmv,asf,flv,3gp"},
            {"VideoCodec", video.join(',')},
            {"AudioCodec", audio},
        }}},
        {"TranscodingProfiles", QJsonArray{QJsonObject{
            {"Type", "Video"},
            {"Container", "ts"},
            {"Protocol", "hls"},
            {"Context", "Streaming"},
            {"VideoCodec", transcodeVideo.join(',')},
            {"AudioCodec", transcodeAudio.join(',')},
            {"MaxAudioChannels", QString::number(s.maxAudioChannels)},
            {"MinSegments", 1},
            {"BreakOnNonKeyFrames", true},
        }}},
        {"CodecProfiles", codecProfiles},
        {"SubtitleProfiles", subtitles},
        {"ContainerProfiles", QJsonArray{}},
        {"ResponseProfiles", QJsonArray{}},
    };
}
