#include "JellyfinBackend.h"
#include "LibraryClient.h"
#include "DeviceProfile.h"

#include <QJsonArray>
#include <QSettings>

namespace {

constexpr double kTicksPerSecond = 10'000'000.0;
qint64 toTicks(double seconds) { return qint64(seconds * kTicksPerSecond); }

// Fields and image types we want on every item query.
void addItemFields(QUrlQuery &q)
{
    // Callers may ask for extra fields (e.g. Chapters); merge them in.
    const QString extra = q.queryItemValue("fields");
    q.removeAllQueryItems("fields");
    q.addQueryItem("fields", extra.isEmpty() ? QStringLiteral("Overview,PrimaryImageAspectRatio")
                                             : QStringLiteral("Overview,PrimaryImageAspectRatio,") + extra);
    q.addQueryItem("enableImageTypes", "Primary,Backdrop,Thumb,Logo");
    q.addQueryItem("imageTypeLimit", "1");
}

bool isScreensaverName(const QJsonValue &v)
{
    return v.toObject().value("Name").toString().trimmed().compare(QLatin1String("screensaver"), Qt::CaseInsensitive) == 0;
}

} // namespace

// ---------------------------------------------------------------------------
// HTTP

QString JellyfinBackend::authorization(const LibraryClient *client, const QString &token)
{
    auto v = QStringLiteral(R"(MediaBrowser Client="reely", Device="%1", DeviceId="%2", Version="%3")")
                 .arg(client->deviceName(), client->deviceId(), QStringLiteral(REEL_VERSION));
    if (!token.isEmpty())
        v += QStringLiteral(R"(, Token="%1")").arg(token);
    return v;
}

Backend::Headers JellyfinBackend::headers() const
{
    return {{"Authorization", authorization(m_client, m_account.token).toUtf8()},
            {"Accept", "application/json"}};
}

QString JellyfinBackend::streamHeaders() const
{
    return QStringLiteral("Authorization: ") + authorization(m_client, m_account.token);
}

QUrl JellyfinBackend::url(const QString &path, const QUrlQuery &query) const
{
    QUrl u(m_account.url + path);
    u.setQuery(query);
    return u;
}

QUrlQuery JellyfinBackend::userQuery() const
{
    QUrlQuery q;
    q.addQueryItem("userId", m_account.userId);
    return q;
}

void JellyfinBackend::getJson(const QString &path, const QUrlQuery &query,
                              std::function<void(const QJsonDocument &)> done)
{
    call("GET", url(path, query), headers(), QByteArray(), [done](const Reply &r) {
        if (done)
            done(QJsonDocument::fromJson(r.body));
    });
}

void JellyfinBackend::sendJson(const QByteArray &verb, const QString &path, const QUrlQuery &query,
                               const QJsonObject &body, std::function<void(const QJsonDocument &)> done)
{
    const QByteArray data = body.isEmpty() && verb != "POST" ? QByteArray()
                          : body.isEmpty() ? QByteArray("") : QJsonDocument(body).toJson(QJsonDocument::Compact);
    call(verb, url(path, query), headers(), data, [done](const Reply &r) {
        if (done)
            done(QJsonDocument::fromJson(r.body));
    });
}

// ---------------------------------------------------------------------------
// Lists

void JellyfinBackend::fetch(const Source &source, std::function<void(Items)> done)
{
    QUrlQuery query = source.query;
    addItemFields(query);
    const QString server = m_account.url;
    const bool itemsKey = source.itemsKey;
    getJson(source.path, query, [done, server, itemsKey](const QJsonDocument &doc) {
        const QJsonArray arr = itemsKey ? doc.object().value("Items").toArray() : doc.array();
        Items items;
        items.reserve(arr.size());
        for (const QJsonValue &v : arr)
            items.append(MediaItem::fromJson(v.toObject(), server));
        done(std::move(items));
    });
}

void JellyfinBackend::buildHome(HomeModel *home)
{
    // Fixed order; rows pop in as their data arrives.
    // What you were watching, films and episodes in their own rows.
    const std::pair<QString, QString> resumeRows[] = {
        {tr("Continue Watching: Movies"), QStringLiteral("Movie")},
        {tr("Continue Watching: Shows"), QStringLiteral("Episode")},
    };
    int resumeOrder = 0;
    for (const auto &[title, type] : resumeRows) {
        Source resume{"/UserItems/Resume", userQuery(), true};
        resume.query.addQueryItem("mediaTypes", "Video");
        resume.query.addQueryItem("includeItemTypes", type);
        resume.query.addQueryItem("limit", "24");
        m_client->fillModel(home->addRow(title, resumeOrder++, {.landscape = true, .playDirect = true}, resume), resume);
    }

    Source nextUp{"/Shows/NextUp", userQuery(), true};
    nextUp.query.addQueryItem("limit", "24");
    m_client->fillModel(home->addRow(tr("Next Up"), 10, {.landscape = true, .playDirect = true}, nextUp), nextUp);

    // "Recently Added in <library>" rows: off unless home/recentlyAdded=true.
    const bool recentlyAdded = QSettings().value("home/recentlyAdded", false).toBool();
    QPointer<HomeModel> guard(home);
    getJson("/UserViews", userQuery(), [this, guard, recentlyAdded](const QJsonDocument &doc) {
        if (!guard)
            return;
        const QJsonArray arr = doc.object().value("Items").toArray();
        QList<MediaItem> libraries;
        int order = 100;
        for (const QJsonValue &v : arr) {
            const MediaItem lib = MediaItem::fromJson(v.toObject(), m_account.url);
            if (lib.collectionType != "movies" && lib.collectionType != "tvshows"
                && lib.collectionType != "homevideos" && lib.collectionType != "musicvideos")
                continue;
            // The screensaver's own library is not something to browse.
            if (lib.name.trimmed().compare(QLatin1String("screensaver"), Qt::CaseInsensitive) == 0)
                continue;
            libraries.append(lib);
            if (!recentlyAdded)
                continue;

            Source latest{"/Items/Latest", userQuery(), false};
            latest.query.addQueryItem("parentId", lib.id);
            latest.query.addQueryItem("limit", "24");
            m_client->fillModel(guard->addRow(tr("Recently Added in %1").arg(lib.name), order++, {}, latest), latest);
        }
        // Libraries themselves, as an entry point into the full collections.
        ItemListModel *libRow = guard->addRow(tr("Libraries"), 1000, {.landscape = true});
        libRow->setItems(libraries);
    });
}

Backend::Source JellyfinBackend::librarySource(const QString &libraryId) const
{
    Source s{"/Items", userQuery(), true};
    s.query.addQueryItem("parentId", libraryId);
    s.query.addQueryItem("recursive", "true");
    s.query.addQueryItem("includeItemTypes", "Movie,Series,Video,MusicVideo");
    s.query.addQueryItem("sortBy", "SortName");
    s.query.addQueryItem("sortOrder", "Ascending");
    return s;
}

Backend::Source JellyfinBackend::personSource(const QString &personId) const
{
    Source s{"/Items", userQuery(), true};
    s.query.addQueryItem("personIds", personId);
    s.query.addQueryItem("recursive", "true");
    s.query.addQueryItem("includeItemTypes", "Movie,Series");
    s.query.addQueryItem("sortBy", "ProductionYear,SortName");
    s.query.addQueryItem("sortOrder", "Descending");
    return s;
}

Backend::Source JellyfinBackend::screensaverSource() const
{
    Source s{"/Items", userQuery(), true};
    s.query.addQueryItem("recursive", "true");
    s.query.addQueryItem("includeItemTypes", "Movie,Series");
    s.query.addQueryItem("imageTypes", "Backdrop"); // only items that have one
    s.query.addQueryItem("sortBy", "Random");
    s.query.addQueryItem("limit", "40");
    return s;
}

void JellyfinBackend::findScreensaverVideos(std::function<void(std::optional<Source>)> done)
{
    // Videos inside a folder (library, collection or playlist), shuffled.
    auto from = [this](const QString &parentId) {
        Source s{"/Items", userQuery(), true};
        s.query.addQueryItem("parentId", parentId);
        s.query.addQueryItem("recursive", "true");
        s.query.addQueryItem("includeItemTypes", "Video,Movie,MusicVideo,Episode");
        s.query.addQueryItem("fields", "Chapters"); // scene starts, for segments of long videos
        s.query.addQueryItem("sortBy", "Random");
        s.query.addQueryItem("limit", "100");
        return s;
    };
    // 1. A library named "Screensaver"; 2. else a collection or playlist.
    getJson("/UserViews", userQuery(), [this, done, from](const QJsonDocument &doc) {
        for (const QJsonValue &v : doc.object().value("Items").toArray())
            if (isScreensaverName(v)) { done(from(v.toObject().value("Id").toString())); return; }
        QUrlQuery q = userQuery();
        q.addQueryItem("recursive", "true");
        q.addQueryItem("includeItemTypes", "BoxSet,Playlist");
        q.addQueryItem("searchTerm", "Screensaver");
        getJson("/Items", q, [done, from](const QJsonDocument &doc2) {
            for (const QJsonValue &v : doc2.object().value("Items").toArray())
                if (isScreensaverName(v)) { done(from(v.toObject().value("Id").toString())); return; }
            done(std::nullopt); // none: the screensaver shows backdrops
        });
    });
}

Backend::Source JellyfinBackend::searchSource(const QString &text, const QString &type, int limit) const
{
    Source s{"/Items", userQuery(), true};
    s.query.addQueryItem("searchTerm", text);
    s.query.addQueryItem("includeItemTypes", type);
    s.query.addQueryItem("recursive", "true");
    s.query.addQueryItem("limit", QString::number(limit));
    return s;
}

void JellyfinBackend::titles(std::function<void(Items)> done) { moreTitles({}, std::move(done)); }

void JellyfinBackend::moreTitles(Items have, std::function<void(Items)> done)
{
    QUrlQuery q = userQuery();
    for (const auto &[key, value] : {std::pair{"recursive", QStringLiteral("true")}, std::pair{"includeItemTypes", QStringLiteral("Movie,Series")},
                                     std::pair{"sortBy", QStringLiteral("SortName")}, std::pair{"enableImages", QStringLiteral("false")},
                                     std::pair{"enableUserData", QStringLiteral("false")}, std::pair{"limit", QString::number(kTitles)},
                                     std::pair{"startIndex", QString::number(have.size())}})
        q.addQueryItem(QLatin1String(key), value);
    call("GET", url(QStringLiteral("/Items"), q), headers(), QByteArray(), [self = QPointer<JellyfinBackend>(this), have, done](const Reply &r) mutable {
        const QJsonArray more = QJsonDocument::fromJson(r.body).object().value("Items").toArray();
        for (const QJsonValue &v : more) {
            MediaItem it;
            it.id = v["Id"].toString();
            it.type = v["Type"].toString();
            it.name = v["Name"].toString();
            have.append(it);
        }
        if (self && more.size() == kTitles && have.size() < kMostTitles)
            self->moreTitles(std::move(have), std::move(done));
        else
            done(std::move(have));
    }, true);
}

// ---------------------------------------------------------------------------
// One item

void JellyfinBackend::fetchItem(const QString &id, std::function<void(MediaItem, Items)> done)
{
    const QString server = m_account.url;
    getJson(QStringLiteral("/Items/%1").arg(id), userQuery(), [done, server](const QJsonDocument &doc) {
        const QJsonObject item = doc.object();
        // Actors first (in billing order), then directors and writers.
        Items actors, crew;
        for (const QJsonValue &v : item.value("People").toArray()) {
            const QJsonObject p = v.toObject();
            MediaItem m;
            m.id = p.value("Id").toString();
            m.type = QStringLiteral("Person");
            m.name = m.title = p.value("Name").toString();
            const QString kind = p.value("Type").toString();
            const QString role = p.value("Role").toString();
            m.subtitle = kind == QLatin1String("Actor") || kind == QLatin1String("GuestStar") ? role : kind;
            const QString tag = p.value("PrimaryImageTag").toString();
            if (!tag.isEmpty())
                m.posterUrl = QStringLiteral("%1/Items/%2/Images/Primary?fillHeight=400&quality=90&tag=%3")
                                  .arg(server, m.id, tag);
            if (kind == QLatin1String("Actor") || kind == QLatin1String("GuestStar")) {
                if (actors.size() < 20) actors << m;
            } else if (kind == QLatin1String("Director") || kind == QLatin1String("Writer")) {
                if (crew.size() < 6) crew << m;
            }
        }
        done(MediaItem::fromJson(item, server), actors + crew);
    });
}

Backend::Source JellyfinBackend::similarSource(const QString &id) const
{
    Source s{QStringLiteral("/Items/%1/Similar").arg(id), userQuery(), true};
    s.query.addQueryItem("limit", "16");
    return s;
}

Backend::Source JellyfinBackend::seasonsSource(const QString &seriesId) const
{
    return {QStringLiteral("/Shows/%1/Seasons").arg(seriesId), userQuery(), true};
}

Backend::Source JellyfinBackend::episodesSource(const QString &seriesId, const QString &seasonId) const
{
    Source s{QStringLiteral("/Shows/%1/Episodes").arg(seriesId), userQuery(), true};
    s.query.addQueryItem("seasonId", seasonId);
    return s;
}

void JellyfinBackend::nextUp(const QString &seriesId, std::function<void(MediaItem)> done)
{
    QUrlQuery q = userQuery();
    q.addQueryItem("seriesId", seriesId);
    q.addQueryItem("limit", "1");
    q.addQueryItem("fields", "Overview");
    q.addQueryItem("disableFirstEpisode", "false"); // unstarted series: S1:E1
    const QString server = m_account.url;
    getJson("/Shows/NextUp", q, [done, server](const QJsonDocument &doc) {
        const QJsonArray items = doc.object().value("Items").toArray();
        done(items.isEmpty() ? MediaItem{} : MediaItem::fromJson(items.first().toObject(), server));
    });
}

// ---------------------------------------------------------------------------
// User data

void JellyfinBackend::setPlayed(const QString &id, bool played, std::function<void()> done)
{
    sendJson(played ? "POST" : "DELETE", QStringLiteral("/UserPlayedItems/%1").arg(id), userQuery(), {},
             [done](const QJsonDocument &) { done(); });
}

void JellyfinBackend::setFavorite(const QString &id, bool favorite, std::function<void()> done)
{
    sendJson(favorite ? "POST" : "DELETE", QStringLiteral("/UserFavoriteItems/%1").arg(id), userQuery(), {},
             [done](const QJsonDocument &) { done(); });
}

QVariantMap JellyfinBackend::preferencesFrom(const QJsonObject &user)
{
    const QJsonObject cfg = user.value("Configuration").toObject();
    return {
        {"audioLanguage", cfg.value("AudioLanguagePreference").toString()},
        {"subtitleLanguage", cfg.value("SubtitleLanguagePreference").toString()},
        {"subtitleMode", cfg.value("SubtitleMode").toString("Default")},
        {"playDefaultAudioTrack", cfg.value("PlayDefaultAudioTrack").toBool(true)},
    };
}

void JellyfinBackend::fetchPreferences(std::function<void(QVariantMap)> done)
{
    getJson("/Users/Me", {}, [done](const QJsonDocument &doc) { done(preferencesFrom(doc.object())); });
}

// ---------------------------------------------------------------------------
// Playback

void JellyfinBackend::playbackInfo(const QString &itemId, bool forceTranscode, std::function<void(QVariantMap)> done)
{
    const QJsonObject body{
        {"DeviceProfile", DeviceProfile::build(m_client->hardwareCaps(), m_client->playbackSettings())},
        {"MaxStreamingBitrate", m_client->playbackSettings().maxBitrate},
        {"EnableDirectPlay", !forceTranscode},
        {"EnableDirectStream", !forceTranscode},
        {"EnableTranscoding", true},
        {"AllowVideoStreamCopy", !forceTranscode},
        {"AllowAudioStreamCopy", true},
        {"AutoOpenLiveStream", true},
    };
    const QString server = m_account.url;
    const QString fallback = directUrl(itemId);
    // Quiet: a failure here still plays (the original file), see below.
    call("POST", url(QStringLiteral("/Items/%1/PlaybackInfo").arg(itemId), userQuery()), headers(),
         QJsonDocument(body).toJson(QJsonDocument::Compact),
         [itemId, server, forceTranscode, fallback, done](const Reply &reply) {
        QVariantMap info;
        QVariantList subs;
        QString playSessionId, mediaSourceId = itemId;

        const QJsonObject r = reply.ok ? QJsonDocument::fromJson(reply.body).object() : QJsonObject();
        const QJsonArray sources = r.value("MediaSources").toArray();
        if (sources.isEmpty()) {
            // Old server or a hiccup: play the original file and hope for the best.
            qWarning("reely: PlaybackInfo failed (%s); trying direct play", qPrintable(reply.error));
            info = {{"url", fallback}, {"method", "DirectPlay"}};
        } else {
            const QJsonObject src = sources.first().toObject();
            playSessionId = r.value("PlaySessionId").toString();
            mediaSourceId = src.value("Id").toString(itemId);
            const QString transcodingUrl = src.value("TranscodingUrl").toString();
            const bool direct = !forceTranscode
                && (src.value("SupportsDirectPlay").toBool() || src.value("SupportsDirectStream").toBool());
            if (direct || transcodingUrl.isEmpty()) {
                QUrl url(QStringLiteral("%1/Videos/%2/stream").arg(server, itemId));
                QUrlQuery uq;
                uq.addQueryItem("static", "true");
                uq.addQueryItem("mediaSourceId", mediaSourceId);
                if (!playSessionId.isEmpty())
                    uq.addQueryItem("playSessionId", playSessionId);
                url.setQuery(uq);
                info = {{"url", url.toString()}, {"method", "DirectPlay"}};
            } else {
                info = {{"url", server + transcodingUrl}, {"method", "Transcode"},
                        {"reason", src.value("TranscodeReasons").toVariant()}};
                qInfo("reely: server transcodes this file (%s)",
                      qPrintable(src.value("TranscodeReasons").toVariant().toStringList().join(", ")));
            }

            // Subtitles that come as separate files: on the server next to
            // the video, or extracted by the server when transcoding.
            for (const QJsonValue &v : src.value("MediaStreams").toArray()) {
                const QJsonObject s = v.toObject();
                if (s.value("Type").toString() != QLatin1String("Subtitle"))
                    continue;
                QString url = s.value("DeliveryUrl").toString();
                const bool external = s.value("DeliveryMethod").toString() == QLatin1String("External")
                                   || s.value("IsExternal").toBool();
                if (!external || (url.isEmpty() && !s.value("IsExternal").toBool()))
                    continue;
                if (url.isEmpty()) {
                    QString format = s.value("Codec").toString().toLower();
                    if (format == QLatin1String("subrip") || format.isEmpty()) format = QStringLiteral("srt");
                    url = QStringLiteral("/Videos/%1/%2/Subtitles/%3/Stream.%4")
                              .arg(itemId, mediaSourceId).arg(s.value("Index").toInt()).arg(format);
                }
                QString title = s.value("Title").toString();
                if (s.value("IsForced").toBool() && !title.contains(QLatin1String("forced"), Qt::CaseInsensitive))
                    title = (title.isEmpty() ? QString() : title + ' ') + QStringLiteral("Forced");
                subs << QVariantMap{{"url", url.startsWith("http") ? url : server + url},
                                    {"title", title}, {"lang", s.value("Language").toString()}};
            }
        }
        info.insert("externalSubtitles", subs);
        info.insert("playSessionId", playSessionId);
        info.insert("mediaSourceId", mediaSourceId);
        done(info);
    }, /*quiet=*/true);
}

void JellyfinBackend::setPlaying(const QString &id, const QVariantMap &info)
{
    m_session = {id, info.value("playSessionId").toString(), info.value("mediaSourceId").toString(),
                 info.value("method").toString()};
}

void JellyfinBackend::webInfo(const QString &itemId, const QVariantMap &wish, std::function<void(QVariantMap)> done)
{
    const auto atMost = [](const char *property, const char *value) {
        return QJsonObject{{"Condition", "LessThanEqual"}, {"Property", property}, {"Value", value}, {"IsRequired", false}};
    };
    QJsonObject body{
        {"DeviceProfile", QJsonObject{
            {"Name", "reely in a browser"},
            {"MaxStreamingBitrate", 20'000'000},
            {"DirectPlayProfiles", QJsonArray{}},
            {"TranscodingProfiles", QJsonArray{QJsonObject{
                {"Type", "Video"}, {"Container", "ts"}, {"Protocol", "hls"}, {"Context", "Streaming"},
                {"VideoCodec", "h264"}, {"AudioCodec", "aac"}, {"MaxAudioChannels", "2"},
                {"MinSegments", 1}, {"BreakOnNonKeyFrames", true}}}},
            {"CodecProfiles", QJsonArray{QJsonObject{{"Type", "Video"}, {"Codec", "h264"},
                {"Conditions", QJsonArray{atMost("VideoLevel", "51"), atMost("VideoBitDepth", "8"), atMost("Width", "1920")}}}}},
            {"SubtitleProfiles", QJsonArray{QJsonObject{{"Format", "vtt"}, {"Method", "External"}}}},
        }},
        {"MaxStreamingBitrate", 20'000'000},
        {"EnableDirectPlay", false}, {"EnableDirectStream", false}, {"EnableTranscoding", true},
        {"AllowVideoStreamCopy", true}, {"AllowAudioStreamCopy", true}, {"SubtitleStreamIndex", -1},
    };
    if (const QString audio = wish.value(QStringLiteral("audio")).toString(); !audio.isEmpty())
        body.insert(QStringLiteral("AudioStreamIndex"), audio.toInt());
    const QString server = m_account.url;
    call("POST", url(QStringLiteral("/Items/%1/PlaybackInfo").arg(itemId), userQuery()), headers(),
         QJsonDocument(body).toJson(QJsonDocument::Compact), [server, itemId, done](const Reply &reply) {
        const QJsonObject r = reply.ok ? QJsonDocument::fromJson(reply.body).object() : QJsonObject();
        const QJsonObject src = r.value("MediaSources").toArray().first().toObject();
        const QString path = src.value("TranscodingUrl").toString();
        if (path.isEmpty()) {
            done({{"error", reply.ok ? tr("Jellyfin can't convert this one for a browser") : tr("Jellyfin didn't answer")}});
            return;
        }
        const QString source = src.value("Id").toString(itemId);
        const int audioNow = src.value("DefaultAudioStreamIndex").toInt(-1);
        QVariantList audio, subs;
        for (const QJsonValue &v : src.value("MediaStreams").toArray()) {
            const QJsonObject s = v.toObject();
            const QString type = s.value("Type").toString();
            const int index = s.value("Index").toInt();
            QString label = s.value("DisplayTitle").toString();
            if (label.isEmpty())
                label = s.value("Title").toString(s.value("Language").toString());
            if (type == QLatin1String("Audio")) {
                audio << QVariantMap{{"id", QString::number(index)}, {"label", label}, {"selected", index == audioNow}};
            } else if (type == QLatin1String("Subtitle") && s.value("IsTextSubtitleStream").toBool(s.value("IsExternal").toBool())) {
                // Pictures of text (Blu-ray's) can't be shown over a browser's video.
                QString at = s.value("DeliveryUrl").toString();
                if (at.isEmpty())
                    at = QStringLiteral("/Videos/%1/%2/Subtitles/%3/0/Stream.vtt").arg(itemId, source).arg(index);
                subs << QVariantMap{{"label", label}, {"lang", s.value("Language").toString()},
                                    {"url", at.startsWith(QLatin1String("http")) ? at : server + at}};
            }
        }
        done({{"url", server + path}, {"method", "Transcode"}, {"playSessionId", r.value("PlaySessionId").toString()},
              {"mediaSourceId", source}, {"duration", src.value("RunTimeTicks").toDouble() / 1e7},
              {"audio", audio}, {"subtitles", subs}});
    }, /*quiet=*/true);
}

void JellyfinBackend::stopTranscode(const QString &playSessionId)
{
    if (playSessionId.isEmpty())
        return;
    QUrlQuery q;
    q.addQueryItem("deviceId", m_client->deviceId());
    q.addQueryItem("playSessionId", playSessionId);
    call("DELETE", url("/Videos/ActiveEncodings", q), headers(), QByteArray(), {}, /*quiet=*/true);
}

QString JellyfinBackend::directUrl(const QString &itemId) const
{
    // Direct play: the server sends the original file untouched, the GPU decodes it.
    return QStringLiteral("%1/Videos/%2/stream?static=true&mediaSourceId=%2").arg(m_account.url, itemId);
}

QJsonObject JellyfinBackend::sessionReport(const QString &itemId, double seconds) const
{
    QJsonObject o{{"ItemId", itemId}, {"PositionTicks", toTicks(seconds)}, {"CanSeek", true}};
    if (m_session.itemId == itemId) {
        o.insert("PlayMethod", m_session.method);
        o.insert("MediaSourceId", m_session.mediaSourceId);
        if (!m_session.playSessionId.isEmpty())
            o.insert("PlaySessionId", m_session.playSessionId);
    } else {
        o.insert("PlayMethod", "DirectPlay");
    }
    return o;
}

void JellyfinBackend::reportStart(const QString &itemId, double seconds)
{
    sendJson("POST", "/Sessions/Playing", {}, sessionReport(itemId, seconds));
}

void JellyfinBackend::reportProgress(const QString &itemId, double seconds, bool paused)
{
    QJsonObject o = sessionReport(itemId, seconds);
    o.insert("IsPaused", paused);
    sendJson("POST", "/Sessions/Playing/Progress", {}, o);
}

void JellyfinBackend::reportStopped(const QString &itemId, double seconds, std::function<void()> done)
{
    // A transcode keeps running on the server until told to stop.
    if (m_session.itemId == itemId && m_session.method == QLatin1String("Transcode"))
        stopTranscode(m_session.playSessionId);
    sendJson("POST", "/Sessions/Playing/Stopped", {}, sessionReport(itemId, seconds),
             [done](const QJsonDocument &) { done(); });
    m_session = {};
}

// ---------------------------------------------------------------------------
// The account

void JellyfinBackend::check(std::function<void(bool, QString)> done)
{
    call("GET", url("/System/Info/Public"), {}, QByteArray(), [done](const Reply &r) {
        const QJsonObject o = QJsonDocument::fromJson(r.body).object();
        const bool online = r.ok && o.contains("Id");
        done(online, o.value("ServerName").toString().trimmed().left(80));
    }, /*quiet=*/true, 4000);
}

void JellyfinBackend::signOut()
{
    call("POST", url("/Sessions/Logout"), {{"Authorization", authorization(m_client, m_account.token).toUtf8()}},
         QByteArray(""), {}, /*quiet=*/true, 5000);
}

// ---------------------------------------------------------------------------
// Music

namespace {

QVariantMap musicFrom(const QJsonObject &o, const QString &server)
{
    const QString type = o.value("Type").toString(), id = o.value("Id").toString();
    const QString kind = type == QLatin1String("MusicAlbum") ? QStringLiteral("album") : type == QLatin1String("MusicArtist") ? QStringLiteral("artist")
                       : type == QLatin1String("Playlist") ? QStringLiteral("playlist") : type == QLatin1String("Audio") ? QStringLiteral("track") : QString();
    const QJsonObject artist = o.value("AlbumArtists").toArray().first().toObject();
    QStringList artists;
    for (const QJsonValue &a : o.value("Artists").toArray())
        artists << a.toString();
    QVariantMap out{{"kind", kind}, {"id", id}, {"title", o.value("Name").toString()}, {"year", o.value("ProductionYear").toInt()},
                    {"count", o.value("ChildCount").toInt()}, {"albumArtist", o.value("AlbumArtist").toString()},
                    {"artist", kind == QLatin1String("track") && !artists.isEmpty() ? artists.join(QStringLiteral(", ")) : o.value("AlbumArtist").toString()},
                    {"artistId", artist.value("Id").toString()}};
    QString artId = id, tag = o.value("ImageTags").toObject().value("Primary").toString();
    if (kind == QLatin1String("track")) {
        out.insert("album", o.value("Album").toString());
        out.insert("albumId", o.value("AlbumId").toString());
        out.insert("index", o.value("IndexNumber").toInt());
        out.insert("disc", o.value("ParentIndexNumber").toInt(1));
        out.insert("durationSec", o.value("RunTimeTicks").toDouble() / 10'000'000.0);
        out.insert("url", QStringLiteral("%1/Audio/%2/stream?static=true").arg(server, id));
        if (!o.value("AlbumPrimaryImageTag").toString().isEmpty()) {
            artId = o.value("AlbumId").toString();
            tag = o.value("AlbumPrimaryImageTag").toString();
        }
    }
    out.insert("artUrl", tag.isEmpty() ? QString()
        : QStringLiteral("%1/Items/%2/Images/Primary?fillWidth=500&fillHeight=500&quality=90&tag=%3").arg(server, artId, tag));
    return out;
}

} // namespace

void JellyfinBackend::music(const QString &kind, const QString &id, std::function<void(QVariantList, bool)> done)
{
    QString path = QStringLiteral("/Items"), types = QStringLiteral("Audio"), sort = QStringLiteral("SortName");
    QUrlQuery q = userQuery();
    q.addQueryItem("recursive", "true");
    int limit = 3000;
    if (kind == QLatin1String("albums") || kind == QLatin1String("added") || kind == QLatin1String("artist")) {
        types = QStringLiteral("MusicAlbum");
        if (kind == QLatin1String("artist")) {
            q.addQueryItem("albumArtistIds", id);
            sort = QStringLiteral("ProductionYear,SortName");
        }
    } else if (kind == QLatin1String("artists")) {
        path = QStringLiteral("/Artists/AlbumArtists");
        types.clear();
    } else if (kind == QLatin1String("playlists")) {
        types = QStringLiteral("Playlist");
    } else if (kind == QLatin1String("playlist")) {
        path = QStringLiteral("/Playlists/%1/Items").arg(id);
        types.clear();
        sort.clear();
    } else if (kind == QLatin1String("album")) {
        q.addQueryItem("parentId", id);
        sort = QStringLiteral("ParentIndexNumber,IndexNumber,SortName");
    } else if (kind == QLatin1String("artist-songs")) {
        q.addQueryItem("albumArtistIds", id);
        sort = QStringLiteral("ProductionYear,Album,ParentIndexNumber,IndexNumber");
    } else if (kind == QLatin1String("played")) {
        q.addQueryItem("filters", "IsPlayed");
        sort = QStringLiteral("DatePlayed");
        limit = 100;
    } else if (kind.startsWith(QLatin1String("search-"))) {
        q.addQueryItem("searchTerm", QString::fromLatin1(QUrl::toPercentEncoding(id)));
        types = kind.endsWith(QLatin1String("artist")) ? QStringLiteral("MusicArtist")
              : kind.endsWith(QLatin1String("album")) ? QStringLiteral("MusicAlbum") : QStringLiteral("Audio");
        limit = 18;
    }
    if (kind == QLatin1String("added")) {
        sort = QStringLiteral("DateCreated");
        limit = 12;
    }
    if (!types.isEmpty())
        q.addQueryItem("includeItemTypes", types);
    if (!sort.isEmpty())
        q.addQueryItem("sortBy", sort);
    if (kind == QLatin1String("played") || kind == QLatin1String("added"))
        q.addQueryItem("sortOrder", "Descending");
    q.addQueryItem("limit", QString::number(limit));
    const QString server = m_account.url;
    call("GET", url(path, q), headers(), QByteArray(), [server, kind, done](const Reply &r) {
        QVariantList out;
        QStringList albums;
        for (const QJsonValue &v : QJsonDocument::fromJson(r.body).object().value("Items").toArray()) {
            QVariantMap m = musicFrom(v.toObject(), server);
            if (m.value("kind").toString().isEmpty()
                || (kind == QLatin1String("playlists") && v.toObject().value("MediaType").toString() == QLatin1String("Video")))
                continue;
            if (kind == QLatin1String("played")) {
                // Jellyfin remembers songs: their albums, each once.
                const QString album = m.value("albumId").toString();
                if (album.isEmpty() || albums.contains(album) || out.size() >= 12)
                    continue;
                albums << album;
                m = {{"kind", "album"}, {"id", album}, {"title", m.value("album")}, {"artist", m.value("albumArtist")},
                     {"artistId", m.value("artistId")}, {"artUrl", m.value("artUrl")}};
            }
            out.append(m);
        }
        done(out, r.ok);
    });
}
