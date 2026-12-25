#include "FinderSources.h"

#include "Finder.h"
#include "games/GameLibrary.h"
#include "highlights/HighlightsProvider.h"
#include "library/Backend.h"
#include "library/LibraryClient.h"
#include "music/MusicPlayer.h"
#include "videos/VideoHub.h"

#include <memory>

namespace {

QString str(const QVariantMap &m, const char *key) { return m.value(QLatin1String(key)).toString(); }

QVariantMap found(const char *kind, const QString &title, const QString &sub, const QString &art, const char *shape,
                  const QVariantMap &data)
{
    return {{"kind", QString::fromLatin1(kind)}, {"title", title}, {"sub", sub}, {"art", art},
            {"shape", QString::fromLatin1(shape)}, {"data", data}};
}

QString count(qsizetype n, const QString &one, const QString &many)
{
    return n == 0 ? QString() : QStringLiteral("%1 %2").arg(n).arg(n == 1 ? one : many);
}

QString joined(QStringList parts)
{
    parts.removeAll(QString());
    return parts.join(QStringLiteral(" · "));
}

// Films, shows and episodes of the server in use.
Finder::Cancel findInLibrary(LibraryClient *library, const QString &text, const Finder::Reply &reply)
{
    Backend *backend = library->backend();
    if (!backend) {
        reply({});
        return {};
    }
    struct State { QVariantList titles, episodes; int left = 3; };
    auto state = std::make_shared<State>();
    for (const char *type : {"Movie", "Series", "Episode"}) {
        const bool episode = qstrcmp(type, "Episode") == 0, show = qstrcmp(type, "Series") == 0;
        backend->fetch(backend->searchSource(text, QString::fromLatin1(type), 24),
                       [state, reply, text, episode, show](const QList<MediaItem> &items) {
            for (const MediaItem &it : items) {
                const QString year = it.productionYear > 0 ? QString::number(it.productionYear) : QString();
                (episode ? state->episodes : state->titles)
                    << found("item", it.name, episode ? it.subtitle : show ? joined({year, QObject::tr("Show")}) : year,
                             it.posterUrl, "poster", it.toVariantMap());
            }
            if (--state->left > 0)
                return;
            Finder::sort(state->titles, text);
            reply({state->titles + state->episodes,
                   joined({count(state->titles.size(), QObject::tr("movie or show"), QObject::tr("movies and shows")),
                           count(state->episodes.size(), QObject::tr("episode"), QObject::tr("episodes"))}), {}});
        });
    }
    return {};
}

Finder::Cancel findHighlights(const HighlightListModel *model, const QString &text, const Finder::Reply &reply)
{
    QVariantList items;
    for (int i = 0; i < model->rowCount(); ++i) {
        const QVariantMap e = model->get(i);
        if (Finder::matches(str(e, "title"), text))
            items << found("highlight", str(e, "title"), str(e, "dateStr"), str(e, "thumbUrl"), "wide", e);
    }
    const auto n = items.size();
    reply({items, count(n, QObject::tr("game"), QObject::tr("games")), {}});
    return {};
}

Finder::Cancel findGames(const GameLibrary *games, const QString &text, const Finder::Reply &reply)
{
    QVariantList items;
    for (const QVariant &v : games->search(text)) {
        const QVariantMap rom = v.toMap();
        items << found("game", str(rom, "title"), str(rom, "console"), str(rom, "art"), "poster", rom);
    }
    const auto n = items.size();
    reply({items, count(n, QObject::tr("game"), QObject::tr("games")), {}});
    return {};
}

Finder::Cancel findVideos(VideoHub *videos, const QString &app, const QString &text, const Finder::Reply &reply)
{
    QObject *job = videos->find(app, text, [reply](const QVariantList &list, const QString &error) {
        QVariantList items;
        for (const QVariant &v : list) {
            const QVariantMap video = v.toMap();
            items << found("video", str(video, "title"), str(video, "channel"), str(video, "thumbUrl"),
                           str(video, "shape") == QLatin1String("poster") ? "poster" : "wide", video);
        }
        reply({items, {}, error});
    });
    if (!job)
        return {};
    return [videos, app, job = QPointer<QObject>(job)] { if (job) videos->cancelFind(app, job); };
}

Finder::Cancel findMusic(MusicPlayer *music, const QString &text, const Finder::Reply &reply)
{
    const int ticket = music->load(QStringLiteral("search"), text);
    auto *once = new QObject(music);
    QObject::connect(music, &MusicPlayer::loaded, once,
                     [=](int which, const QVariantList &sections, const QString &error) {
        if (which != ticket)
            return;
        once->deleteLater();
        QVariantList items;
        qsizetype artists = 0, albums = 0, songs = 0;
        for (const QVariant &section : sections)
            for (const QVariant &v : section.toMap().value(QStringLiteral("items")).toList()) {
                const QVariantMap it = v.toMap();
                const QString kind = str(it, "kind");
                const bool artist = kind == QLatin1String("artist"), track = kind == QLatin1String("track");
                ++(artist ? artists : track ? songs : albums);
                items << found(artist ? "artist" : track ? "track" : "album", str(it, "title"),
                               artist ? QObject::tr("Artist") : joined({track ? QObject::tr("Song") : QString(), str(it, "artist")}),
                               music->cover(it), "square", it);
            }
        Finder::sort(items, text);
        reply({items, joined({count(artists, QObject::tr("artist"), QObject::tr("artists")),
                              count(albums, QObject::tr("album"), QObject::tr("albums")),
                              count(songs, QObject::tr("song"), QObject::tr("songs"))}), error});
    });
    return [once = QPointer<QObject>(once)] { delete once.data(); };
}

} // namespace

void addVideoApp(Finder *finder, VideoHub *videos, const QString &id, const QString &name, std::function<bool(const QString &)> isOn)
{
    finder->addSource({id, name, true, true, [isOn, id] { return isOn(id); },
                       [videos, id](const QString &text, const Finder::Reply &reply) { return findVideos(videos, id, text, reply); }});
}

void addFinderSources(Finder *finder, LibraryClient *library, HighlightsProvider *highlights, GameLibrary *games,
                      VideoHub *videos, MusicPlayer *music, std::function<bool(const QString &)> isOn)
{
    using Reply = Finder::Reply;
    finder->addSource({QStringLiteral("tv"), QObject::tr("TV"), false, true,
                       [library, isOn] { return isOn(QStringLiteral("tv")) && library->backend() != nullptr; },
                       [library](const QString &text, const Reply &reply) { return findInLibrary(library, text, reply); }});
    finder->addSource({QStringLiteral("nba"), QStringLiteral("NBA"), false, false,
                       [highlights, isOn] { return isOn(QStringLiteral("nba")) && highlights->nbaEnabled(); },
                       [highlights](const QString &text, const Reply &reply) { return findHighlights(highlights->nba(), text, reply); }});
    finder->addSource({QStringLiteral("mlb"), QStringLiteral("MLB"), false, false,
                       [highlights, isOn] { return isOn(QStringLiteral("mlb")) && highlights->mlbEnabled(); },
                       [highlights](const QString &text, const Reply &reply) { return findHighlights(highlights->mlb(), text, reply); }});
    finder->addSource({QStringLiteral("games"), QObject::tr("Games"), false, true,
                       [games, isOn] { return isOn(QStringLiteral("games")) && games->available(); },
                       [games](const QString &text, const Reply &reply) { return findGames(games, text, reply); }});
    for (const QVariant &v : videos->allApps())
        addVideoApp(finder, videos, str(v.toMap(), "id"), str(v.toMap(), "name"), isOn);
    finder->addSource({QStringLiteral("music"), QObject::tr("Music"), false, true,
                       [music, isOn] { return isOn(QStringLiteral("music")) && !music->servers().isEmpty(); },
                       [music](const QString &text, const Reply &reply) { return findMusic(music, text, reply); }});
}
