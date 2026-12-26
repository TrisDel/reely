#include "PlexBackend.h"
#include "LibraryClient.h"
#include "DeviceProfile.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QRandomGenerator>
#include <QUuid>

#include <algorithm>
#include <memory>

namespace {

constexpr double kMs = 1000.0;

QString typeFor(const QString &plexType)
{
    if (plexType == QLatin1String("movie")) return QStringLiteral("Movie");
    if (plexType == QLatin1String("show")) return QStringLiteral("Series");
    if (plexType == QLatin1String("season")) return QStringLiteral("Season");
    if (plexType == QLatin1String("episode")) return QStringLiteral("Episode");
    if (plexType == QLatin1String("clip")) return QStringLiteral("Video");
    return plexType;
}

// A picture from the server, scaled there (Plex's photo transcoder). The
// token goes in the address: pictures are loaded without our headers.
QString image(const QString &server, const QString &token, const QString &path, int w, int h)
{
    if (path.isEmpty())
        return {};
    if (path.startsWith(QLatin1String("http")))
        return path;   // cast photos come from Plex's own servers
    QUrl u(server + QStringLiteral("/photo/:/transcode"));
    QUrlQuery q;
    q.addQueryItem("width", QString::number(w));
    q.addQueryItem("height", QString::number(h));
    q.addQueryItem("minSize", "1");
    q.addQueryItem("upscale", "1");
    q.addQueryItem("url", QString::fromLatin1(QUrl::toPercentEncoding(path)));
    q.addQueryItem("X-Plex-Token", token);
    u.setQuery(q);
    return u.toString(QUrl::FullyEncoded);
}

QJsonArray metadataOf(const QJsonObject &mc)
{
    QJsonArray out = mc.value("Metadata").toArray();
    // Some lists (a show's seasons, say) also come as Directory entries.
    for (const QJsonValue &v : mc.value("Directory").toArray())
        if (v.toObject().contains("ratingKey"))
            out.append(v);
    return out;
}

// Splits reely's own filters off a query.
QUrlQuery serverPart(const QUrlQuery &q, QHash<QString, QString> *filters)
{
    QUrlQuery out;
    for (const auto &[k, v] : q.queryItems(QUrl::FullyDecoded)) {
        if (k.startsWith(QLatin1String("reely.")))
            filters->insert(k.mid(6), v);
        else
            out.addQueryItem(k, v);
    }
    return out;
}

bool keep(const QJsonObject &m, const QHash<QString, QString> &f)
{
    if (f.contains("type") && m.value("type").toString() != f.value("type"))
        return false;
    if (f.contains("started")) {
        const bool started = m.value("viewOffset").toDouble() > 0;
        if (started != (f.value("started") == QLatin1String("1")))
            return false;
    }
    if (f.contains("backdrop") && m.value("art").toString().isEmpty())
        return false;
    return true;
}

QString languageOf(const QJsonObject &stream)
{
    // languageCode is ISO 639-2 ("eng"), like Jellyfin's.
    const QString code = stream.value("languageCode").toString();
    return code.isEmpty() ? stream.value("languageTag").toString() : code;
}

} // namespace

// ---------------------------------------------------------------------------
// HTTP

Backend::Headers PlexBackend::clientHeaders(const LibraryClient *client, const QString &token)
{
    Headers h{
        {"Accept", "application/json"},
        {"X-Plex-Product", "reely"},
        {"X-Plex-Version", REEL_VERSION},
        {"X-Plex-Client-Identifier", client->deviceId().toUtf8()},
        {"X-Plex-Platform", "Linux"},
        {"X-Plex-Device", "reely"},
        {"X-Plex-Device-Name", client->deviceName().toUtf8()},
        {"X-Plex-Provides", "player"},
    };
    if (!token.isEmpty())
        h.append({"X-Plex-Token", token.toUtf8()});
    return h;
}

QString PlexBackend::streamHeaders() const
{
    return QStringLiteral("X-Plex-Token: %1\nX-Plex-Client-Identifier: %2\nX-Plex-Product: reely")
        .arg(m_account.token, m_client->deviceId());
}

QUrl PlexBackend::url(const QString &path, const QUrlQuery &query) const
{
    QUrl u(m_account.url + path);
    u.setQuery(query);
    return u;
}

void PlexBackend::container(const QString &path, const QUrlQuery &query,
                            std::function<void(const QJsonObject &)> done)
{
    call("GET", url(path, query), headers(), QByteArray(), [done](const Reply &r) {
        done(QJsonDocument::fromJson(r.body).object().value("MediaContainer").toObject());
    });
}

void PlexBackend::sections(std::function<void(QList<QJsonObject>)> done)
{
    container("/library/sections", {}, [done](const QJsonObject &mc) {
        QList<QJsonObject> out;
        for (const QJsonValue &v : mc.value("Directory").toArray()) {
            const QJsonObject d = v.toObject();
            const QString type = d.value("type").toString();
            if (type == QLatin1String("movie") || type == QLatin1String("show"))
                out.append(d);
        }
        done(out);
    });
}

// ---------------------------------------------------------------------------
// Items

MediaItem PlexBackend::itemFrom(const QJsonObject &m, const QString &server, const QString &token)
{
    MediaItem it;
    const QString plexType = m.value("type").toString();
    it.id = m.value("ratingKey").toString();
    it.type = typeFor(plexType);
    it.title = m.value("title").toString();
    it.overview = m.value("summary").toString();
    it.indexNumber = m.value("index").toInt(-1);
    it.parentIndexNumber = m.value("parentIndex").toInt(-1);
    it.productionYear = m.value("year").toInt();
    it.officialRating = m.value("contentRating").toString();
    it.communityRating = m.value("audienceRating").toDouble(m.value("rating").toDouble());
    it.runtimeSeconds = m.value("duration").toDouble() / kMs;
    it.resumeSeconds = m.value("viewOffset").toDouble() / kMs;
    if (it.runtimeSeconds > 0 && it.resumeSeconds > 0)
        it.progress = std::min(1.0, it.resumeSeconds / it.runtimeSeconds);
    for (const QJsonValue &g : m.value("Genre").toArray())
        it.genres << g.toObject().value("tag").toString();
    for (const QJsonValue &c : m.value("Chapter").toArray())
        it.chapters << c.toObject().value("startTimeOffset").toDouble() / kMs;

    const int leaves = m.value("leafCount").toInt(), viewed = m.value("viewedLeafCount").toInt();
    if (plexType == QLatin1String("show") || plexType == QLatin1String("season")) {
        it.played = leaves > 0 && viewed >= leaves;
        it.unplayedCount = std::max(0, leaves - viewed);
    } else {
        it.played = m.value("viewCount").toInt() > 0;
    }

    // Badges, from the first version of the file.
    const QJsonObject media = m.value("Media").toArray().first().toObject();
    const QString res = media.value("videoResolution").toString().toLower();
    if (res == QLatin1String("4k") || res == QLatin1String("2160"))
        it.badges << QStringLiteral("4K");
    else if (res == QLatin1String("1080"))
        it.badges << QStringLiteral("HD");
    const QString range = media.value("videoDynamicRange").toString() + ' ' + media.value("videoProfile").toString();
    if (range.contains(QLatin1String("Dolby Vision"), Qt::CaseInsensitive) || range.contains(QLatin1String("dovi")))
        it.badges << QStringLiteral("Dolby Vision");
    else if (range.contains(QLatin1String("HDR"), Qt::CaseInsensitive))
        it.badges << QStringLiteral("HDR");
    if (media.value("audioProfile").toString().contains(QLatin1String("atmos"), Qt::CaseInsensitive))
        it.badges << QStringLiteral("Dolby Atmos");
    else if (media.value("audioChannels").toInt() >= 8)
        it.badges << QStringLiteral("7.1");
    else if (media.value("audioChannels").toInt() >= 6)
        it.badges << QStringLiteral("5.1");

    auto pic = [&](const char *key, int w, int h) { return image(server, token, m.value(key).toString(), w, h); };
    if (plexType == QLatin1String("episode")) {
        it.name = m.value("grandparentTitle").toString();
        it.seriesId = m.value("grandparentRatingKey").toString();
        it.seasonId = m.value("parentRatingKey").toString();
        QString prefix;
        if (it.parentIndexNumber >= 0 && it.indexNumber >= 0)
            prefix = QStringLiteral("S%1:E%2 · ").arg(it.parentIndexNumber).arg(it.indexNumber);
        it.subtitle = prefix + it.title;
        it.posterUrl = pic("grandparentThumb", 360, 540);
        it.thumbUrl = pic("thumb", 640, 360);
        it.backdropUrl = pic("grandparentArt", 1920, 1080);
        if (it.backdropUrl.isEmpty())
            it.backdropUrl = pic("art", 1920, 1080);
        if (it.posterUrl.isEmpty())
            it.posterUrl = it.thumbUrl;
    } else {
        it.name = it.title;
        if (plexType == QLatin1String("season")) {
            it.seriesId = m.value("parentRatingKey").toString();
            it.name = m.value("parentTitle").toString(it.title);
        }
        if (it.productionYear > 0)
            it.subtitle = QString::number(it.productionYear);
        it.posterUrl = pic("thumb", 360, 540);
        it.backdropUrl = pic("art", 1920, 1080);
        it.thumbUrl = it.backdropUrl.isEmpty() ? it.posterUrl : pic("art", 640, 360);
    }
    // Title logo, where the server has one (newer servers list it under Image).
    for (const QJsonValue &v : m.value("Image").toArray()) {
        const QJsonObject img = v.toObject();
        if (img.value("type").toString() == QLatin1String("clearLogo"))
            it.logoUrl = image(server, token, img.value("url").toString(), 800, 240);
    }
    return it;
}

void PlexBackend::fetch(const Source &source, std::function<void(Items)> done)
{
    QHash<QString, QString> filters;
    const QUrlQuery query = serverPart(source.query, &filters);
    if (source.path == QLatin1String("reely:person") || source.path == QLatin1String("reely:random")) {
        gather(source.path.mid(6), query, done);
        return;
    }
    const QString server = m_account.url, token = m_account.token;
    const bool librariesList = source.path == QLatin1String("/library/sections");
    container(source.path, query, [done, filters, server, token, librariesList](const QJsonObject &mc) {
        Items items;
        if (librariesList) {
            // The film and show libraries, as tiles to open.
            for (const QJsonValue &v : mc.value("Directory").toArray()) {
                const QJsonObject d = v.toObject();
                const QString type = d.value("type").toString();
                if (type != QLatin1String("movie") && type != QLatin1String("show"))
                    continue;
                if (d.value("title").toString().trimmed().compare(QLatin1String("screensaver"), Qt::CaseInsensitive) == 0)
                    continue;
                MediaItem lib;
                lib.id = d.value("key").toString();
                lib.type = QStringLiteral("CollectionFolder");
                lib.collectionType = type == QLatin1String("movie") ? QStringLiteral("movies") : QStringLiteral("tvshows");
                lib.name = lib.title = d.value("title").toString();
                const QString art = d.value("composite").toString().isEmpty() ? d.value("art").toString()
                                                                               : d.value("composite").toString();
                lib.thumbUrl = lib.posterUrl = image(server, token, art, 640, 360);
                items.append(lib);
            }
            done(std::move(items));
            return;
        }
        QJsonArray list;
        if (filters.contains("hub")) {
            for (const QJsonValue &h : mc.value("Hub").toArray())
                if (h.toObject().value("type").toString() == filters.value("hub"))
                    list = h.toObject().value("Metadata").toArray();
        } else {
            list = metadataOf(mc);
        }
        for (const QJsonValue &v : list) {
            const QJsonObject m = v.toObject();
            if (keep(m, filters))
                items.append(itemFrom(m, server, token));
        }
        done(std::move(items));
    });
}

void PlexBackend::gather(const QString &kind, const QUrlQuery &query, std::function<void(Items)> done)
{
    QPointer<PlexBackend> self(this);
    sections([self, kind, query, done](const QList<QJsonObject> &libs) {
        if (!self)
            return;
        if (libs.isEmpty()) {
            done({});
            return;
        }
        // One request per library; answered once all are in.
        auto results = std::make_shared<Items>();
        auto left = std::make_shared<int>(int(libs.size()) * (kind == QLatin1String("person") ? 2 : 1));
        auto finish = [results, left, done, kind] {
            if (--*left > 0)
                return;
            if (kind == QLatin1String("person")) {
                std::stable_sort(results->begin(), results->end(), [](const MediaItem &a, const MediaItem &b) {
                    return a.productionYear > b.productionYear;
                });
            } else {
                std::shuffle(results->begin(), results->end(), *QRandomGenerator::global());
            }
            done(*results);
        };
        for (const QJsonObject &lib : libs) {
            const QString path = QStringLiteral("/library/sections/%1/all").arg(lib.value("key").toString());
            QList<QUrlQuery> asks;
            if (kind == QLatin1String("person")) {
                // Plays in it, or made it.
                QUrlQuery a, d;
                a.addQueryItem("actor", query.queryItemValue("actor"));
                d.addQueryItem("director", query.queryItemValue("actor"));
                asks << a << d;
            } else {
                QUrlQuery r;
                r.addQueryItem("sort", "random");
                r.addQueryItem("X-Plex-Container-Start", "0");
                r.addQueryItem("X-Plex-Container-Size", "20");
                asks << r;
            }
            for (const QUrlQuery &q : asks) {
                self->fetch({path, q, true}, [results, finish, kind](Items items) {
                    for (MediaItem &it : items) {
                        if (kind == QLatin1String("random") && it.backdropUrl.isEmpty())
                            continue;
                        const bool dup = std::any_of(results->cbegin(), results->cend(),
                                                     [&](const MediaItem &r) { return r.id == it.id; });
                        if (!dup)
                            results->append(it);
                    }
                    finish();
                });
            }
        }
    });
}

void PlexBackend::buildHome(HomeModel *home)
{
    // On Deck holds films in progress, episodes in progress and the next
    // episode of shows being watched: split into reely's usual rows.
    auto onDeck = [](const char *type, const char *started) {
        Source s{"/library/onDeck", {}, true};
        s.query.addQueryItem("reely.type", type);
        s.query.addQueryItem("reely.started", started);
        return s;
    };
    const Source movies = onDeck("movie", "1"), shows = onDeck("episode", "1"), next = onDeck("episode", "0");
    m_client->fillModel(home->addRow(tr("Continue Watching: Movies"), 0, {.landscape = true, .playDirect = true}, movies), movies);
    m_client->fillModel(home->addRow(tr("Continue Watching: Shows"), 1, {.landscape = true, .playDirect = true}, shows), shows);
    m_client->fillModel(home->addRow(tr("Next Up"), 10, {.landscape = true, .playDirect = true}, next), next);

    const Source libraries{"/library/sections", {}, true};
    m_client->fillModel(home->addRow(tr("Libraries"), 1000, {.landscape = true}, libraries), libraries);

    if (!QSettings().value("home/recentlyAdded", false).toBool())
        return;
    QPointer<HomeModel> guard(home);
    sections([this, guard](const QList<QJsonObject> &libs) {
        int order = 100;
        for (const QJsonObject &lib : libs) {
            if (!guard)
                return;
            if (lib.value("title").toString().trimmed().compare(QLatin1String("screensaver"), Qt::CaseInsensitive) == 0)
                continue;
            Source latest{QStringLiteral("/library/sections/%1/recentlyAdded").arg(lib.value("key").toString()), {}, true};
            latest.query.addQueryItem("X-Plex-Container-Start", "0");
            latest.query.addQueryItem("X-Plex-Container-Size", "24");
            m_client->fillModel(guard->addRow(tr("Recently Added in %1").arg(lib.value("title").toString()),
                                              order++, {}, latest), latest);
        }
    });
}

Backend::Source PlexBackend::librarySource(const QString &libraryId) const
{
    Source s{QStringLiteral("/library/sections/%1/all").arg(libraryId), {}, true};
    s.query.addQueryItem("sort", "titleSort");
    return s;
}

Backend::Source PlexBackend::personSource(const QString &personId) const
{
    Source s{"reely:person", {}, true};
    s.query.addQueryItem("actor", personId);
    return s;
}

Backend::Source PlexBackend::screensaverSource() const
{
    return {"reely:random", {}, true};
}

void PlexBackend::findScreensaverVideos(std::function<void(std::optional<Source>)> done)
{
    // A library named "Screensaver" (any kind), shuffled.
    container("/library/sections", {}, [done](const QJsonObject &mc) {
        for (const QJsonValue &v : mc.value("Directory").toArray()) {
            const QJsonObject d = v.toObject();
            if (d.value("title").toString().trimmed().compare(QLatin1String("screensaver"), Qt::CaseInsensitive) != 0)
                continue;
            Source s{QStringLiteral("/library/sections/%1/all").arg(d.value("key").toString()), {}, true};
            s.query.addQueryItem("sort", "random");
            s.query.addQueryItem("includeChapters", "1");
            s.query.addQueryItem("X-Plex-Container-Start", "0");
            s.query.addQueryItem("X-Plex-Container-Size", "100");
            done(s);
            return;
        }
        done(std::nullopt);
    });
}

Backend::Source PlexBackend::searchSource(const QString &text, const QString &type, int limit) const
{
    Source s{"/hubs/search", {}, true};
    s.query.addQueryItem("query", text);
    s.query.addQueryItem("limit", QString::number(limit));
    s.query.addQueryItem("reely.hub", type == QLatin1String("Movie") ? QStringLiteral("movie")
                                     : type == QLatin1String("Series") ? QStringLiteral("show")
                                                                      : QStringLiteral("episode"));
    return s;
}

void PlexBackend::titles(std::function<void(Items)> done)
{
    fetch({QStringLiteral("/library/sections"), {}, true}, [self = QPointer<PlexBackend>(this), done](const Items &libraries) {
        QStringList sections;
        for (const MediaItem &l : libraries)
            sections << l.id;
        if (self)
            self->moreTitles(sections, 0, {}, done);
    });
}

void PlexBackend::moreTitles(QStringList sections, int start, Items have, std::function<void(Items)> done)
{
    if (sections.isEmpty() || have.size() >= kMostTitles) {
        done(std::move(have));
        return;
    }
    QUrlQuery q;
    // Only the names: a library with everything about every film is many megabytes.
    for (const auto &[key, value] : {std::pair{"X-Plex-Container-Start", QString::number(start)}, std::pair{"X-Plex-Container-Size", QString::number(kTitles)},
                                     std::pair{"excludeElements", QStringLiteral("Media,Genre,Country,Director,Writer,Role,Collection,Guid,Image,UltraBlurColors")},
                                     std::pair{"excludeFields", QStringLiteral("summary,tagline")}})
        q.addQueryItem(QLatin1String(key), value);
    container(QStringLiteral("/library/sections/%1/all").arg(sections.first()), q,
              [self = QPointer<PlexBackend>(this), sections, start, have, done](const QJsonObject &mc) mutable {
        const QJsonArray more = mc.value("Metadata").toArray();
        for (const QJsonValue &v : more) {
            const QString type = v["type"].toString();
            if (type != QLatin1String("movie") && type != QLatin1String("show"))
                continue;
            MediaItem it;
            it.id = v["ratingKey"].toString();
            it.type = type == QLatin1String("movie") ? QStringLiteral("Movie") : QStringLiteral("Series");
            it.name = v["title"].toString();
            have.append(it);
        }
        if (!self)
            return;
        if (more.size() != kTitles) {
            sections.removeFirst();
            start = 0;
        } else {
            start += kTitles;
        }
        self->moreTitles(sections, start, std::move(have), std::move(done));
    });
}

// ---------------------------------------------------------------------------
// One item

void PlexBackend::fetchItem(const QString &id, std::function<void(MediaItem, Items)> done)
{
    QUrlQuery q;
    q.addQueryItem("includeChapters", "1");
    const QString server = m_account.url, token = m_account.token;
    container(QStringLiteral("/library/metadata/%1").arg(id), q, [done, server, token](const QJsonObject &mc) {
        const QJsonObject m = mc.value("Metadata").toArray().first().toObject();
        // Actors first (in billing order), then directors and writers.
        Items actors, crew;
        auto person = [&](const QJsonObject &p, const QString &sub) {
            MediaItem it;
            it.id = p.value("id").toVariant().toString();
            if (it.id.isEmpty())
                it.id = p.value("tag").toString();
            it.type = QStringLiteral("Person");
            it.name = it.title = p.value("tag").toString();
            it.subtitle = sub;
            it.posterUrl = image(server, token, p.value("thumb").toString(), 270, 400);
            return it;
        };
        for (const QJsonValue &v : m.value("Role").toArray())
            if (actors.size() < 20)
                actors << person(v.toObject(), v.toObject().value("role").toString());
        for (const QJsonValue &v : m.value("Director").toArray())
            if (crew.size() < 6)
                crew << person(v.toObject(), QStringLiteral("Director"));
        for (const QJsonValue &v : m.value("Writer").toArray())
            if (crew.size() < 6)
                crew << person(v.toObject(), QStringLiteral("Writer"));
        done(itemFrom(m, server, token), actors + crew);
    });
}

Backend::Source PlexBackend::similarSource(const QString &id) const
{
    Source s{QStringLiteral("/library/metadata/%1/similar").arg(id), {}, true};
    s.query.addQueryItem("count", "16");
    return s;
}

Backend::Source PlexBackend::seasonsSource(const QString &seriesId) const
{
    Source s{QStringLiteral("/library/metadata/%1/children").arg(seriesId), {}, true};
    s.query.addQueryItem("reely.type", "season");
    return s;
}

Backend::Source PlexBackend::episodesSource(const QString &, const QString &seasonId) const
{
    return {QStringLiteral("/library/metadata/%1/children").arg(seasonId), {}, true};
}

int PlexBackend::whereYouWere(const QJsonArray &episodes)
{
    if (episodes.isEmpty())
        return -1;
    const auto ep = [&](int i) { return episodes.at(i).toObject(); };
    const auto special = [&](int i) { return ep(i).value("parentIndex").toInt(1) == 0; };
    const auto seen = [&](int i) { return ep(i).value("viewCount").toInt() > 0; };
    const auto started = [&](int i) { return ep(i).value("viewOffset").toDouble() > 0; };
    int last = -1;
    qint64 when = -1;
    for (int i = 0; i < episodes.size(); ++i) {
        if (!seen(i) && !started(i))
            continue;
        // When it was seen, or else its place in the list: the later one wins.
        const qint64 at = qint64(ep(i).value("lastViewedAt").toDouble(0));
        if (at > when || (at == when && i > last)) {
            when = at;
            last = i;
        }
    }
    const auto firstOf = [&](auto fits) {
        for (int i = 0; i < episodes.size(); ++i)
            if (!special(i) && fits(i))
                return i;
        return -1;
    };
    if (last >= 0 && started(last))
        return last;                                  // in the middle of it
    if (last >= 0)
        for (int i = last + 1; i < episodes.size(); ++i)
            if (!special(i))
                return i;                             // the one after it
    // Never started, or the last one was the last: the first not seen, else the first.
    const int unseen = firstOf([&](int i) { return !seen(i); });
    if (unseen >= 0 && last < 0)
        return unseen;
    const int first = firstOf([](int) { return true; });
    return first >= 0 ? first : 0;
}

void PlexBackend::nextUp(const QString &seriesId, std::function<void(MediaItem)> done)
{
    QUrlQuery q;
    q.addQueryItem("includeOnDeck", "1");
    const QString server = m_account.url, token = m_account.token;
    QPointer<PlexBackend> self(this);
    container(QStringLiteral("/library/metadata/%1").arg(seriesId), q,
              [self, seriesId, done, server, token](const QJsonObject &mc) {
        const QJsonObject show = mc.value("Metadata").toArray().first().toObject();
        const QJsonArray deck = show.value("OnDeck").toObject().value("Metadata").toArray();
        if (!deck.isEmpty()) {
            done(itemFrom(deck.first().toObject(), server, token));
            return;
        }
        if (!self)
            return;
        // Plex leaves a series off its deck when it's been a while (a setting
        // on the server, 16 weeks at first), and when you saw the last episode
        // of a season. Then where you were is worked out from all episodes.
        QUrlQuery all;
        all.addQueryItem("excludeElements", "Genre,Country,Director,Writer,Role,Guid,Image,UltraBlurColors");
        all.addQueryItem("excludeFields", "summary");
        self->container(QStringLiteral("/library/metadata/%1/allLeaves").arg(seriesId), all,
                        [done, server, token](const QJsonObject &leaves) {
            const QJsonArray eps = leaves.value("Metadata").toArray();
            const int at = whereYouWere(eps);
            done(at < 0 ? MediaItem{} : itemFrom(eps.at(at).toObject(), server, token));
        });
    });
}

// ---------------------------------------------------------------------------
// User data

void PlexBackend::setPlayed(const QString &id, bool played, std::function<void()> done)
{
    QUrlQuery q;
    q.addQueryItem("key", id);
    q.addQueryItem("identifier", "com.plexapp.plugins.library");
    call("GET", url(played ? "/:/scrobble" : "/:/unscrobble", q), headers(), QByteArray(),
         [done](const Reply &) { done(); });
}

void PlexBackend::fetchPreferences(std::function<void(QVariantMap)> done)
{
    if (m_account.plexToken.isEmpty()) {
        done({});
        return;
    }
    // The language settings live in the Plex account, not on the server.
    QUrl u(LibraryClient::plexTvUrl() + QStringLiteral("/api/v2/user"));
    call("GET", u, clientHeaders(m_client, m_account.plexToken), QByteArray(), [done](const Reply &r) {
        const QJsonObject p = QJsonDocument::fromJson(r.body).object().value("profile").toObject();
        if (!r.ok || p.isEmpty()) {
            done({});
            return;
        }
        // autoSelectSubtitle: 0 only when asked, 1 with foreign audio, 2 always.
        const int subs = p.value("autoSelectSubtitle").toInt(1);
        done({
            {"audioLanguage", p.value("defaultAudioLanguage").toString()},
            {"subtitleLanguage", p.value("defaultSubtitleLanguage").toString()},
            {"subtitleMode", subs == 2 ? "Always" : subs == 0 ? "OnlyForced" : "Smart"},
            {"playDefaultAudioTrack", true},
        });
    }, /*quiet=*/true);
}

// ---------------------------------------------------------------------------
// Playback

QString PlexBackend::directUrl(const QString &id) const
{
    Q_UNUSED(id)
    return {};   // Plex needs the file's part: playbackInfo knows it
}

void PlexBackend::playbackInfo(const QString &id, bool forceTranscode, std::function<void(QVariantMap)> done)
{
    const QString server = m_account.url;
    const QStringList direct = DeviceProfile::directPlayVideoCodecs(m_client->hardwareCaps(), m_client->playbackSettings());
    const bool tenBitOk = m_client->hardwareCaps().hevc10 || m_client->playbackSettings().directPlayEverything;
    const QString deviceId = m_client->deviceId();
    container(QStringLiteral("/library/metadata/%1").arg(id), {},
              [id, server, forceTranscode, direct, tenBitOk, deviceId, done](const QJsonObject &mc) {
        const QJsonObject m = mc.value("Metadata").toArray().first().toObject();
        const QJsonObject media = m.value("Media").toArray().first().toObject();
        const QJsonObject part = media.value("Part").toArray().first().toObject();
        QString codec = media.value("videoCodec").toString().toLower();
        if (codec == QLatin1String("mpeg2"))
            codec = QStringLiteral("mpeg2video");
        int bitDepth = 8;
        QVariantList subs;
        for (const QJsonValue &v : part.value("Stream").toArray()) {
            const QJsonObject s = v.toObject();
            const int type = s.value("streamType").toInt();
            if (type == 1 && s.value("bitDepth").toInt() > 0)
                bitDepth = s.value("bitDepth").toInt();
            // Subtitle files next to the video (embedded ones mpv finds itself).
            if (type == 3 && !s.value("key").toString().isEmpty()) {
                QString title = s.value("title").toString();
                if (s.value("forced").toBool() && !title.contains(QLatin1String("forced"), Qt::CaseInsensitive))
                    title = (title.isEmpty() ? QString() : title + ' ') + QStringLiteral("Forced");
                subs << QVariantMap{{"url", server + s.value("key").toString()}, {"title", title},
                                    {"lang", languageOf(s)}};
            }
        }
        const bool canDirect = !forceTranscode && !part.value("key").toString().isEmpty()
            && (codec.isEmpty() || direct.contains(codec))
            && !(codec == QLatin1String("hevc") && bitDepth > 8 && !tenBitOk);

        QVariantMap info;
        if (canDirect) {
            info = {{"url", server + part.value("key").toString()}, {"method", "DirectPlay"}};
        } else {
            // Plex converts it: HLS, H.264 up to 1080p.
            const QString session = QUuid::createUuid().toString(QUuid::WithoutBraces);
            QUrl u(server + QStringLiteral("/video/:/transcode/universal/start.m3u8"));
            QUrlQuery q;
            q.addQueryItem("path", QString::fromLatin1(QUrl::toPercentEncoding(QStringLiteral("/library/metadata/%1").arg(id))));
            q.addQueryItem("mediaIndex", "0");
            q.addQueryItem("partIndex", "0");
            q.addQueryItem("protocol", "hls");
            q.addQueryItem("fastSeek", "1");
            q.addQueryItem("directPlay", "0");
            q.addQueryItem("directStream", forceTranscode ? "0" : "1");
            q.addQueryItem("videoQuality", "100");
            q.addQueryItem("maxVideoBitrate", "20000");
            q.addQueryItem("videoResolution", "1920x1080");
            q.addQueryItem("subtitles", "none");
            q.addQueryItem("copyts", "1");
            q.addQueryItem("session", session);
            q.addQueryItem("X-Plex-Session-Identifier", session);
            q.addQueryItem("X-Plex-Client-Identifier", deviceId);
            q.addQueryItem("X-Plex-Product", "reely");
            // A profile Plex knows well: H.264 + AAC over HLS.
            q.addQueryItem("X-Plex-Platform", "Chrome");
            u.setQuery(q);
            info = {{"url", u.toString(QUrl::FullyEncoded)}, {"method", "Transcode"},
                    {"playSessionId", session}};
            qInfo("reely: Plex converts this file (%s%s)", qPrintable(codec.isEmpty() ? QStringLiteral("?") : codec),
                  bitDepth > 8 ? " 10-bit" : "");
        }
        info.insert("externalSubtitles", subs);
        info.insert("duration", media.value("duration").toDouble(m.value("duration").toDouble()) / kMs);
        done(info);
    });
}

void PlexBackend::setPlaying(const QString &id, const QVariantMap &info)
{
    m_session = {id, info.value("playSessionId").toString(), info.value("method").toString(),
                 info.value("duration").toDouble()};
}

void PlexBackend::webInfo(const QString &id, const QVariantMap &wish, std::function<void(QVariantMap)> done)
{
    const QString server = m_account.url, deviceId = m_client->deviceId();
    const QString want = wish.value(QStringLiteral("audio")).toString();
    container(QStringLiteral("/library/metadata/%1").arg(id), {}, [this, id, server, deviceId, want, done](const QJsonObject &mc) {
        const QJsonObject m = mc.value("Metadata").toArray().first().toObject();
        const QJsonObject media = m.value("Media").toArray().first().toObject();
        const QJsonObject part = media.value("Part").toArray().first().toObject();
        if (part.isEmpty()) {
            done({{"error", tr("Plex didn't answer")}});
            return;
        }
        QVariantList audio, subs;
        for (const QJsonValue &v : part.value("Stream").toArray()) {
            const QJsonObject s = v.toObject();
            const int type = s.value("streamType").toInt();
            const QString sid = s.value("id").toVariant().toString(), codec = s.value("codec").toString().toLower();
            QString label = s.value("displayTitle").toString();
            if (label.isEmpty())
                label = s.value("title").toString(languageOf(s));
            if (type == 2)
                audio << QVariantMap{{"id", sid}, {"label", label}, {"selected", want.isEmpty() ? s.value("selected").toBool() : sid == want}};
            else if (type == 3 && !s.value("key").toString().isEmpty() && (codec == QLatin1String("srt") || codec == QLatin1String("vtt")))
                subs << QVariantMap{{"label", label}, {"lang", languageOf(s)}, {"url", server + s.value("key").toString()}};
        }
        const QString session = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QUrlQuery q;
        for (const auto &[key, value] : std::initializer_list<std::pair<const char *, QString>>{
                 {"path", QString::fromLatin1(QUrl::toPercentEncoding(QStringLiteral("/library/metadata/%1").arg(id)))},
                 {"mediaIndex", "0"}, {"partIndex", "0"}, {"protocol", "hls"}, {"fastSeek", "1"}, {"directPlay", "0"},
                 {"directStream", "1"}, {"directStreamAudio", "1"}, {"videoQuality", "100"}, {"maxVideoBitrate", "20000"},
                 {"videoResolution", "1920x1080"}, {"subtitles", "none"}, {"session", session},
                 {"X-Plex-Session-Identifier", session}, {"X-Plex-Client-Identifier", deviceId}, {"X-Plex-Product", "reely"},
                 {"X-Plex-Platform", "Chrome"}})
            q.addQueryItem(QString::fromLatin1(key), value);
        QUrl u(server + QStringLiteral("/video/:/transcode/universal/start.m3u8"));
        u.setQuery(q);
        const QVariantMap info{{"url", u.toString(QUrl::FullyEncoded)}, {"method", "Transcode"}, {"playSessionId", session},
                               {"duration", media.value("duration").toDouble(m.value("duration").toDouble()) / kMs},
                               {"audio", audio}, {"subtitles", subs}};
        const QString partId = part.value("id").toVariant().toString();
        if (want.isEmpty() || partId.isEmpty()) {
            done(info);
            return;
        }
        // Plex keeps the chosen sound with the film, as its own apps do.
        QUrlQuery pick;
        pick.addQueryItem("audioStreamID", want);
        pick.addQueryItem("allParts", "1");
        call("PUT", url(QStringLiteral("/library/parts/%1").arg(partId), pick), headers(), QByteArray(),
             [done, info](const Reply &) { done(info); }, /*quiet=*/true);
    });
}

void PlexBackend::stopTranscode(const QString &session)
{
    if (session.isEmpty())
        return;
    QUrlQuery q;
    q.addQueryItem("session", session);
    call("GET", url("/video/:/transcode/universal/stop", q), headers(), QByteArray(), {}, /*quiet=*/true);
}

void PlexBackend::timeline(const QString &id, const char *state, double seconds, std::function<void()> done)
{
    QUrlQuery q;
    q.addQueryItem("ratingKey", id);
    q.addQueryItem("key", QStringLiteral("/library/metadata/%1").arg(id));
    q.addQueryItem("state", QString::fromLatin1(state));
    q.addQueryItem("time", QString::number(qint64(seconds * kMs)));
    if (m_session.itemId == id && m_session.duration > 0)
        q.addQueryItem("duration", QString::number(qint64(m_session.duration * kMs)));
    if (m_session.itemId == id && !m_session.transcodeSession.isEmpty())
        q.addQueryItem("X-Plex-Session-Identifier", m_session.transcodeSession);
    call("GET", url("/:/timeline", q), headers(), QByteArray(), [done](const Reply &) {
        if (done)
            done();
    }, /*quiet=*/true);
}

void PlexBackend::reportStart(const QString &id, double seconds)
{
    timeline(id, "playing", seconds);
}

void PlexBackend::reportProgress(const QString &id, double seconds, bool paused)
{
    timeline(id, paused ? "paused" : "playing", seconds);
}

void PlexBackend::reportStopped(const QString &id, double seconds, std::function<void()> done)
{
    // Near the end counts as watched: Plex decides that from the timeline
    // (and reely reports the full length at the natural end).
    if (m_session.itemId == id && m_session.method == QLatin1String("Transcode"))
        stopTranscode(m_session.transcodeSession);
    timeline(id, "stopped", seconds, done);
    m_session = {};
}

// ---------------------------------------------------------------------------
// The account

void PlexBackend::check(std::function<void(bool, QString)> done)
{
    QStringList candidates{m_account.url};
    for (const QString &a : m_account.addresses)
        if (!candidates.contains(a))
            candidates << a;
    tryAddresses(candidates, done);
}

void PlexBackend::tryAddresses(QStringList left, std::function<void(bool, QString)> done)
{
    if (left.isEmpty()) {
        done(false, {});
        return;
    }
    const QString address = left.takeFirst();
    QPointer<PlexBackend> self(this);
    call("GET", QUrl(address + QStringLiteral("/identity")), clientHeaders(m_client), QByteArray(),
         [self, address, left, done](const Reply &r) {
        if (!self)
            return;
        const QJsonObject mc = QJsonDocument::fromJson(r.body).object().value("MediaContainer").toObject();
        const bool same = r.ok && mc.value("machineIdentifier").toString() == self->m_account.machineId;
        if (same) {
            if (address != self->m_account.url && self->m_client)
                self->m_client->updateAccountUrl(self->m_account.id, address);
            done(true, {});
            return;
        }
        self->tryAddresses(left, done);
    }, /*quiet=*/true, 4000);
}

// ---------------------------------------------------------------------------
// Music

namespace {

QVariantMap musicFrom(const QJsonObject &m, const QString &server, const QString &token)
{
    const QString type = m.value("type").toString();
    auto str = [&](const char *key) { return m.value(QLatin1String(key)).toString(); };
    auto id = [&](const char *key) { return m.value(QLatin1String(key)).toVariant().toString(); };
    QVariantMap out{{"kind", type}, {"id", id("ratingKey")}, {"title", str("title")}, {"year", m.value("year").toInt()},
                    {"count", m.value("leafCount").toInt()}};
    QString art = str("thumb");
    if (type == QLatin1String("album")) {
        out.insert("artist", str("parentTitle"));
        out.insert("artistId", id("parentRatingKey"));
    } else if (type == QLatin1String("track")) {
        const QString part = m.value("Media").toArray().first().toObject().value("Part").toArray().first().toObject()
                                 .value("key").toString();
        out.insert("artist", str("originalTitle").isEmpty() ? str("grandparentTitle") : str("originalTitle"));
        out.insert("albumArtist", str("grandparentTitle"));
        out.insert("artistId", id("grandparentRatingKey"));
        out.insert("album", str("parentTitle"));
        out.insert("albumId", id("parentRatingKey"));
        out.insert("index", m.value("index").toInt());
        out.insert("disc", m.value("parentIndex").toInt(1));
        out.insert("durationSec", m.value("duration").toDouble() / kMs);
        out.insert("url", part.isEmpty() ? QString() : server + part);
        if (!str("parentThumb").isEmpty())
            art = str("parentThumb");
    } else if (type == QLatin1String("playlist")) {
        art = str("composite");
    }
    out.insert("artUrl", image(server, token, art, 500, 500));
    return out;
}

} // namespace

void PlexBackend::music(const QString &kind, const QString &id, std::function<void(QVariantList, bool)> done)
{
    const QString server = m_account.url, token = m_account.token;
    const auto ask = [this, server, token](const QString &path, const QUrlQuery &query, std::function<void(QVariantList, bool)> then) {
        call("GET", url(path, query), headers(), QByteArray(), [then, server, token](const Reply &r) {
            const QJsonObject mc = QJsonDocument::fromJson(r.body).object().value("MediaContainer").toObject();
            QJsonArray list = metadataOf(mc);
            for (const QJsonValue &h : mc.value("Hub").toArray())
                for (const QJsonValue &v : h.toObject().value("Metadata").toArray())
                    list.append(v);
            QVariantList out;
            for (const QJsonValue &v : std::as_const(list)) {
                const QVariantMap m = musicFrom(v.toObject(), server, token);
                if (v.toObject().value("type").toString() != QLatin1String("album") || !m.value("title").toString().isEmpty())
                    out.append(m);
            }
            then(out, r.ok);
        });
    };
    const auto only = [done](const QString &type) {
        return [done, type](QVariantList items, bool ok) {
            items.removeIf([&](const QVariant &v) { return v.toMap().value("kind").toString() != type; });
            done(items, ok);
        };
    };
    QUrlQuery q;
    if (kind.startsWith(QLatin1String("search-"))) {
        q.addQueryItem("query", QString::fromLatin1(QUrl::toPercentEncoding(id)));
        q.addQueryItem("limit", "18");
        ask("/hubs/search", q, only(kind.mid(7)));
        return;
    }
    if (kind == QLatin1String("album"))
        return ask(QStringLiteral("/library/metadata/%1/children").arg(id), q, only("track"));
    if (kind == QLatin1String("artist"))
        return ask(QStringLiteral("/library/metadata/%1/children").arg(id), q, only("album"));
    if (kind == QLatin1String("artist-songs"))
        return ask(QStringLiteral("/library/metadata/%1/allLeaves").arg(id), q, only("track"));
    if (kind == QLatin1String("playlist"))
        return ask(QStringLiteral("/playlists/%1/items").arg(id), q, only("track"));
    if (kind == QLatin1String("playlists")) {
        q.addQueryItem("playlistType", "audio");
        return ask("/playlists", q, only("playlist"));
    }
    // The rest: from every music library.
    const bool recent = kind == QLatin1String("played") || kind == QLatin1String("added");
    const QString type = kind == QLatin1String("artists") ? "8" : kind == QLatin1String("songs") ? "10" : "9";
    q.addQueryItem("type", type);
    q.addQueryItem("sort", kind == QLatin1String("played") ? "lastViewedAt:desc" : kind == QLatin1String("added") ? "addedAt:desc" : "titleSort");
    if (kind == QLatin1String("played"))
        q.addQueryItem("viewCount>", "0");
    q.addQueryItem("X-Plex-Container-Start", "0");
    q.addQueryItem("X-Plex-Container-Size", recent ? "12" : "3000");
    QPointer<PlexBackend> self(this);
    call("GET", url("/library/sections"), headers(), QByteArray(), [self, ask, q, done](const Reply &r) {
        if (!self)
            return;
        QStringList keys;
        for (const QJsonValue &v : QJsonDocument::fromJson(r.body).object().value("MediaContainer").toObject().value("Directory").toArray())
            if (v.toObject().value("type").toString() == QLatin1String("artist"))
                keys << v.toObject().value("key").toString();
        if (keys.isEmpty())
            return done({}, r.ok);
        auto all = std::make_shared<QVariantList>();
        auto left = std::make_shared<int>(int(keys.size()));
        for (const QString &key : std::as_const(keys))
            ask(QStringLiteral("/library/sections/%1/all").arg(key), q, [all, left, done](const QVariantList &items, bool ok) {
                *all += items;
                if (--*left == 0)
                    done(*all, ok);
            });
    });
}
