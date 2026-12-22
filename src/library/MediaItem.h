#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

// A flattened view of a Jellyfin BaseItemDto: just what the UI needs.
struct MediaItem
{
    QString id;
    QString type;            // Movie, Series, Season, Episode, CollectionFolder, ...
    QString collectionType;  // movies, tvshows, ... (for library views)
    QString name;            // headline (series name for episodes)
    QString title;           // the item's own name (episode title for episodes)
    QString subtitle;        // "S1:E3 · Title", year, ...
    QString overview;
    QString seriesId;
    QString seasonId;
    int indexNumber = -1;        // episode / season number
    int parentIndexNumber = -1;  // season number of an episode
    int productionYear = 0;
    QString officialRating;      // "PG-13", "TV-MA"
    double communityRating = 0;  // 0..10
    QStringList genres;
    QStringList badges;          // "4K", "Dolby Vision", "Dolby Atmos", ...

    QString posterUrl;       // portrait artwork
    QString thumbUrl;        // landscape artwork (episode still / thumb)
    QString backdropUrl;     // full-screen background
    QString logoUrl;         // transparent title logo, if the library has one

    double progress = 0.0;   // 0..1 watched
    double resumeSeconds = 0.0;
    double runtimeSeconds = 0.0;
    bool played = false;
    bool favorite = false;
    int unplayedCount = 0;   // series/season: unwatched episodes
    QVariantList chapters;   // chapter start times in seconds (when asked for)

    bool isPlayable() const;
    QVariantMap toVariantMap() const;

    static MediaItem fromJson(const QJsonObject &o, const QString &server);
};
