#include "MediaItem.h"

#include <QJsonArray>

namespace {

constexpr double kTicksPerSecond = 10'000'000.0;

QString imageUrl(const QString &server, const QString &itemId, const QString &kind,
                 const QString &tag, const QString &sizing)
{
    if (itemId.isEmpty() || tag.isEmpty())
        return {};
    return QStringLiteral("%1/Items/%2/Images/%3?%4&quality=90&tag=%5")
        .arg(server, itemId, kind, sizing, tag);
}

// Quality badges from the first video and default audio stream, the way a
// TV shows them: resolution, dynamic range, immersive audio / channels.
QStringList qualityBadges(const QJsonObject &o)
{
    QStringList badges;
    const QJsonArray streams = o.value("MediaStreams").toArray();
    QJsonObject video, audio;
    for (const QJsonValue &v : streams) {
        const QJsonObject s = v.toObject();
        const QString type = s.value("Type").toString();
        if (type == QLatin1String("Video") && video.isEmpty())
            video = s;
        else if (type == QLatin1String("Audio")
                 && (audio.isEmpty() || s.value("IsDefault").toBool()))
            audio = s;
    }

    if (!video.isEmpty()) {
        const int w = video.value("Width").toInt(), h = video.value("Height").toInt();
        if (w >= 3800 || h >= 2100)
            badges << QStringLiteral("4K");
        else if (w >= 1900 || h >= 1060)
            badges << QStringLiteral("HD");

        const QString rangeType = video.value("VideoRangeType").toString();
        if (rangeType.startsWith(QLatin1String("DOVI")))
            badges << QStringLiteral("Dolby Vision");
        else if (rangeType == QLatin1String("HDR10Plus"))
            badges << QStringLiteral("HDR10+");
        else if (rangeType == QLatin1String("HDR10"))
            badges << QStringLiteral("HDR10");
        else if (rangeType == QLatin1String("HLG"))
            badges << QStringLiteral("HLG");
        else if (video.value("VideoRange").toString() == QLatin1String("HDR"))
            badges << QStringLiteral("HDR");
    }

    if (!audio.isEmpty()) {
        const QString profile = audio.value("Profile").toString() + ' '
                              + audio.value("DisplayTitle").toString();
        const int ch = audio.value("Channels").toInt();
        if (profile.contains(QLatin1String("Atmos"), Qt::CaseInsensitive))
            badges << QStringLiteral("Dolby Atmos");
        else if (profile.contains(QLatin1String("DTS:X"), Qt::CaseInsensitive))
            badges << QStringLiteral("DTS:X");
        else if (ch >= 8)
            badges << QStringLiteral("7.1");
        else if (ch >= 6)
            badges << QStringLiteral("5.1");
    }
    return badges;
}

} // namespace

bool MediaItem::isPlayable() const
{
    return type == QLatin1String("Movie") || type == QLatin1String("Episode")
        || type == QLatin1String("Video") || type == QLatin1String("MusicVideo");
}

MediaItem MediaItem::fromJson(const QJsonObject &o, const QString &server)
{
    MediaItem m;
    m.id = o.value("Id").toString();
    m.type = o.value("Type").toString();
    m.collectionType = o.value("CollectionType").toString();
    m.title = o.value("Name").toString();
    m.overview = o.value("Overview").toString();
    m.seriesId = o.value("SeriesId").toString();
    m.seasonId = o.value("SeasonId").toString();
    m.indexNumber = o.value("IndexNumber").toInt(-1);
    m.parentIndexNumber = o.value("ParentIndexNumber").toInt(-1);
    m.productionYear = o.value("ProductionYear").toInt();
    m.officialRating = o.value("OfficialRating").toString();
    m.communityRating = o.value("CommunityRating").toDouble();
    m.runtimeSeconds = o.value("RunTimeTicks").toDouble() / kTicksPerSecond;
    for (const QJsonValue &g : o.value("Genres").toArray())
        m.genres << g.toString();
    m.badges = qualityBadges(o);
    for (const QJsonValue &ch : o.value("Chapters").toArray())
        m.chapters << ch.toObject().value("StartPositionTicks").toDouble() / kTicksPerSecond;

    const QJsonObject imageTags = o.value("ImageTags").toObject();
    const QString primaryTag = imageTags.value("Primary").toString();
    const QString poster = QStringLiteral("fillHeight=540");
    const QString landscape = QStringLiteral("fillWidth=640");
    const QString logo = QStringLiteral("maxHeight=240&maxWidth=800");

    if (m.type == QLatin1String("Episode")) {
        m.name = o.value("SeriesName").toString();
        QString prefix;
        if (m.parentIndexNumber >= 0 && m.indexNumber >= 0)
            prefix = QStringLiteral("S%1:E%2 · ").arg(m.parentIndexNumber).arg(m.indexNumber);
        m.subtitle = prefix + m.title;

        m.posterUrl = imageUrl(server, m.seriesId, "Primary",
                               o.value("SeriesPrimaryImageTag").toString(), poster);
        m.thumbUrl = imageUrl(server, m.id, "Primary", primaryTag, landscape);
        if (m.posterUrl.isEmpty())
            m.posterUrl = m.thumbUrl;
    } else {
        m.name = m.title;
        if (m.productionYear > 0)
            m.subtitle = QString::number(m.productionYear);
        m.posterUrl = imageUrl(server, m.id, "Primary", primaryTag, poster);
        m.thumbUrl = imageUrl(server, m.id, "Thumb", imageTags.value("Thumb").toString(), landscape);
        if (m.thumbUrl.isEmpty())
            m.thumbUrl = m.posterUrl;
    }

    // Logo: own, else the parent's (episodes and seasons use the series logo).
    m.logoUrl = imageUrl(server, m.id, "Logo", imageTags.value("Logo").toString(), logo);
    if (m.logoUrl.isEmpty())
        m.logoUrl = imageUrl(server, o.value("ParentLogoItemId").toString(), "Logo",
                             o.value("ParentLogoImageTag").toString(), logo);

    // Backdrop: own, else inherited from the parent series/movie.
    const QJsonArray backdrops = o.value("BackdropImageTags").toArray();
    const QString backdropSizing = QStringLiteral("fillWidth=1920");
    if (!backdrops.isEmpty()) {
        m.backdropUrl = imageUrl(server, m.id, "Backdrop", backdrops.first().toString(), backdropSizing);
    } else {
        const QJsonArray parent = o.value("ParentBackdropImageTags").toArray();
        if (!parent.isEmpty())
            m.backdropUrl = imageUrl(server, o.value("ParentBackdropItemId").toString(), "Backdrop",
                                     parent.first().toString(), backdropSizing);
    }

    const QJsonObject ud = o.value("UserData").toObject();
    m.played = ud.value("Played").toBool();
    m.favorite = ud.value("IsFavorite").toBool();
    m.unplayedCount = ud.value("UnplayedItemCount").toInt();
    m.resumeSeconds = ud.value("PlaybackPositionTicks").toDouble() / kTicksPerSecond;
    m.progress = ud.value("PlayedPercentage").toDouble() / 100.0;
    return m;
}

QVariantMap MediaItem::toVariantMap() const
{
    return {
        {"itemId", id},
        {"type", type},
        {"collectionType", collectionType},
        {"name", name},
        {"title", title},
        {"subtitle", subtitle},
        {"overview", overview},
        {"seriesId", seriesId},
        {"seasonId", seasonId},
        {"indexNumber", indexNumber},
        {"parentIndexNumber", parentIndexNumber},
        {"productionYear", productionYear},
        {"officialRating", officialRating},
        {"communityRating", communityRating},
        {"genres", genres},
        {"badges", badges},
        {"posterUrl", posterUrl},
        {"thumbUrl", thumbUrl},
        {"backdropUrl", backdropUrl},
        {"logoUrl", logoUrl},
        {"progress", progress},
        {"resumeSeconds", resumeSeconds},
        {"runtimeSeconds", runtimeSeconds},
        {"played", played},
        {"favorite", favorite},
        {"unplayedCount", unplayedCount},
        {"chapters", chapters},
        {"playable", isPlayable()},
    };
}
