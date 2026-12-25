#include "PhoneLibrary.h"

#include "Backend.h"
#include "HomeModel.h"
#include "ItemListModel.h"
#include "LibraryClient.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QTimer>
#include <QUuid>

#include <memory>

namespace {

constexpr int kMaxKnown = 20000;   // ids remembered for play/watched

bool sameBackend(const QPointer<LibraryClient> &client, const QPointer<Backend> &backend)
{
    return client && backend && client->backend() == backend;
}

QJsonObject gone() { return QJsonObject{{"ok", false}, {"error", "the media server changed"}}; }

} // namespace

PhoneLibrary::PhoneLibrary(LibraryClient *client, QObject *parent)
    : QObject(parent)
    , m_client(client)
{
    // Another server: other ids and pictures.
    connect(client, &LibraryClient::sessionChanged, this, [this] {
        m_known.clear();
        m_pictures.clear();
    });
}

PhoneLibrary::~PhoneLibrary() = default;

bool PhoneLibrary::available() const
{
    return m_client && m_client->backend();
}

QString PhoneLibrary::pictureKey(const QString &url)
{
    if (url.isEmpty())
        return {};
    const QString key = QString::fromLatin1(
        QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha1).toHex().left(24));
    m_pictures.insert(key, url);
    return key;
}

void PhoneLibrary::forgetIfLarge()
{
    // Rarely reached (tens of thousands of items shown); then start over.
    if (m_known.size() > kMaxKnown)
        m_known.clear();
    if (m_pictures.size() > 3 * kMaxKnown)
        m_pictures.clear();
}

QJsonObject PhoneLibrary::json(const MediaItem &it)
{
    forgetIfLarge();
    m_known.insert(it.id, it);
    QJsonObject o{
        {"id", it.id},
        {"type", it.type},
        {"name", it.name},
        {"title", it.title},
        {"subtitle", it.subtitle},
        {"overview", it.overview},
        {"progress", it.progress},
        {"resumeSeconds", it.resumeSeconds},
        {"runtimeSeconds", it.runtimeSeconds},
        {"played", it.played},
        {"favorite", it.favorite},
        {"playable", it.isPlayable()},
    };
    if (!it.collectionType.isEmpty()) o.insert("collectionType", it.collectionType);
    if (!it.seriesId.isEmpty()) o.insert("seriesId", it.seriesId);
    if (it.indexNumber >= 0) o.insert("index", it.indexNumber);
    if (it.parentIndexNumber >= 0) o.insert("season", it.parentIndexNumber);
    if (it.productionYear > 0) o.insert("year", it.productionYear);
    if (!it.officialRating.isEmpty()) o.insert("rating", it.officialRating);
    if (it.communityRating > 0) o.insert("score", it.communityRating);
    if (!it.genres.isEmpty()) o.insert("genres", QJsonArray::fromStringList(it.genres));
    if (!it.badges.isEmpty()) o.insert("badges", QJsonArray::fromStringList(it.badges));
    if (it.unplayedCount > 0) o.insert("unplayedCount", it.unplayedCount);
    if (const QString k = pictureKey(it.posterUrl); !k.isEmpty()) o.insert("poster", k);
    if (const QString k = pictureKey(it.thumbUrl); !k.isEmpty()) o.insert("thumb", k);
    if (const QString k = pictureKey(it.backdropUrl); !k.isEmpty()) o.insert("backdrop", k);
    return o;
}

QJsonArray PhoneLibrary::jsonList(const QList<MediaItem> &items)
{
    QJsonArray out;
    for (const MediaItem &it : items)
        out.append(json(it));
    return out;
}

void PhoneLibrary::home(Reply reply)
{
    HomeModel *tvHome = m_client->home();
    auto answer = [this, reply] {
        HomeModel *home = m_client ? m_client->home() : nullptr;
        QJsonArray rows;
        for (int r = 0; home && r < home->rowCount(); ++r) {
            const QModelIndex at = home->index(r);
            auto *model = home->data(at, HomeModel::ItemsRole).value<ItemListModel *>();
            if (!model || model->items().isEmpty())
                continue;
            const QList<MediaItem> &items = model->items();
            const bool libraries = std::all_of(items.cbegin(), items.cend(), [](const MediaItem &i) {
                return i.type == QLatin1String("CollectionFolder");
            });
            rows.append(QJsonObject{
                {"title", home->data(at, HomeModel::TitleRole).toString()},
                {"kind", libraries ? "libraries"
                         : home->data(at, HomeModel::LandscapeRole).toBool() ? "landscape" : "poster"},
                {"items", jsonList(items)}});
        }
        reply(200, QJsonObject{{"rows", rows}, {"server", m_client ? m_client->serverName() : QString()}});
    };
    // The TV's home has it all (and keeps it fresh); before the TV ever showed
    // it, ask for it and give the rows a moment to arrive.
    if (tvHome && tvHome->rowCount() > 0) {
        answer();
        return;
    }
    m_client->loadHome();
    QTimer::singleShot(2500, this, answer);
}

void PhoneLibrary::items(const QString &parentId, Reply reply)
{
    QPointer<Backend> backend = m_client->backend();
    backend->fetch(backend->librarySource(parentId), [this, reply, backend](QList<MediaItem> items) {
        if (!sameBackend(m_client, backend))
            return reply(409, gone());
        reply(200, QJsonObject{{"items", jsonList(items)}});
    });
}

void PhoneLibrary::item(const QString &id, int season, Reply reply)
{
    QPointer<Backend> backend = m_client->backend();
    QPointer<PhoneLibrary> self(this);
    backend->fetchItem(id, [self, reply, backend, id, season](MediaItem item, QList<MediaItem> people) {
        if (!self || !sameBackend(self->m_client, backend))
            return reply(409, gone());
        if (item.id.isEmpty())
            return reply(404, QJsonObject{{"ok", false}, {"error", "no such item"}});
        QJsonObject out{{"item", self->json(item)}, {"people", self->jsonList(people.mid(0, 30))}};
        if (item.type != QLatin1String("Series"))
            return reply(200, out);

        // A series: its seasons, the episode to watch next, and the episodes
        // of the chosen season (by default the next episode's).
        struct State { QList<MediaItem> seasons; MediaItem next; int parts = 2; };
        auto state = std::make_shared<State>();
        auto partDone = [self, reply, backend, id, season, state, out]() mutable {
            if (--state->parts > 0)
                return;
            if (!self || !sameBackend(self->m_client, backend))
                return reply(409, gone());
            const QList<MediaItem> &seasons = state->seasons;
            int index = season >= 0 && season < seasons.size() ? season : -1;
            for (int i = 0; index < 0 && i < seasons.size(); ++i)
                if (!state->next.seasonId.isEmpty() && seasons.at(i).id == state->next.seasonId)
                    index = i;
            for (int i = 0; index < 0 && i < seasons.size(); ++i)   // first regular unwatched
                if (seasons.at(i).indexNumber != 0 && !seasons.at(i).played)
                    index = i;
            for (int i = 0; index < 0 && i < seasons.size(); ++i)
                if (seasons.at(i).indexNumber != 0)
                    index = i;
            if (index < 0 && !seasons.isEmpty())
                index = 0;
            out.insert("seasons", self->jsonList(seasons));
            out.insert("seasonIndex", index);
            if (!state->next.id.isEmpty())
                out.insert("nextUp", self->json(state->next));
            if (index < 0) {
                out.insert("episodes", QJsonArray());
                return reply(200, out);
            }
            backend->fetch(backend->episodesSource(id, seasons.at(index).id),
                           [self, reply, backend, out](QList<MediaItem> episodes) mutable {
                if (!self || !sameBackend(self->m_client, backend))
                    return reply(409, gone());
                out.insert("episodes", self->jsonList(episodes));
                reply(200, out);
            });
        };
        backend->fetch(backend->seasonsSource(id), [state, partDone](QList<MediaItem> seasons) mutable {
            state->seasons = std::move(seasons);
            partDone();
        });
        backend->nextUp(id, [state, partDone](MediaItem next) mutable {
            state->next = std::move(next);
            partDone();
        });
    });
}

void PhoneLibrary::search(const QString &text, Reply reply)
{
    QPointer<Backend> backend = m_client->backend();
    struct State { QJsonObject out; int parts = 3; };
    auto state = std::make_shared<State>();
    const struct { const char *type, *key; } kinds[] = {
        {"Movie", "movies"}, {"Series", "shows"}, {"Episode", "episodes"}};
    for (const auto &k : kinds) {
        const QString key = QString::fromLatin1(k.key);
        backend->fetch(backend->searchSource(text, QString::fromLatin1(k.type), 30),
                       [this, reply, backend, state, key](QList<MediaItem> items) {
            if (!sameBackend(m_client, backend)) {
                if (state->parts > 0) { state->parts = 0; reply(409, gone()); }
                return;
            }
            state->out.insert(key, jsonList(items));
            if (--state->parts == 0)
                reply(200, state->out);
        });
    }
}

QString PhoneLibrary::imageUrl(const QString &key) const
{
    return m_pictures.value(key);
}

bool PhoneLibrary::play(const QString &id, bool fromStart)
{
    const auto it = m_known.constFind(id);
    if (it == m_known.cend() || !it->isPlayable())
        return false;
    emit m_client->playRequested(it->toVariantMap(), fromStart);
    return true;
}

bool PhoneLibrary::playAt(const QString &id, double seconds)
{
    const auto it = m_known.constFind(id);
    if (it == m_known.cend() || !it->isPlayable())
        return false;
    MediaItem item = *it;
    item.resumeSeconds = seconds;
    emit m_client->playRequested(item.toVariantMap(), false);
    return true;
}

void PhoneLibrary::watchOpen(const QString &id, const QVariantMap &wish, WatchReply reply)
{
    QPointer<Backend> backend = m_client ? m_client->separateBackend() : nullptr;
    if (!backend) {
        reply({{"error", tr("reely isn't signed in to a media server yet: sign in on the TV first")}});
        return;
    }
    // Asked anew: where it was left may have changed since it was listed.
    QPointer<PhoneLibrary> self(this);
    backend->fetchItem(id, [self, backend, id, wish, reply](const MediaItem &item, const QList<MediaItem> &) {
        if (!self || !backend || item.id.isEmpty() || !item.isPlayable()) {
            if (backend)
                backend->deleteLater();
            reply({{"error", tr("That one can't be played")}});
            return;
        }
        self->json(item);                    // known: "Back to the TV" may play it
        backend->webInfo(id, wish, [self, backend, id, item, wish, reply](QVariantMap info) {
            if (!self || !backend)
                return;
            if (!info.value(QStringLiteral("error")).toString().isEmpty() || info.value(QStringLiteral("url")).toString().isEmpty()) {
                backend->deleteLater();
                reply({{"error", info.value(QStringLiteral("error"), tr("The media server didn't answer"))}});
                return;
            }
            const double at = wish.contains(QStringLiteral("position")) ? wish.value(QStringLiteral("position")).toDouble() : item.resumeSeconds;
            backend->setPlaying(id, info);
            backend->reportStart(id, at);
            const QString key = QUuid::createUuid().toString(QUuid::Id128);
            self->m_watching.insert(key, {backend, item});
            const bool episode = item.type == QLatin1String("Episode");
            info.insert(QStringLiteral("key"), key);
            info.insert(QStringLiteral("headers"), backend->streamHeaders());
            info.insert(QStringLiteral("itemId"), id);
            info.insert(QStringLiteral("title"), item.name);
            info.insert(QStringLiteral("subtitle"), episode ? item.subtitle : QString());
            info.insert(QStringLiteral("position"), at);
            info.insert(QStringLiteral("hasNext"), episode && !item.seriesId.isEmpty());
            if (info.value(QStringLiteral("duration")).toDouble() <= 0)
                info.insert(QStringLiteral("duration"), item.runtimeSeconds);
            reply(info);
        });
    });
}

void PhoneLibrary::watchReport(const QString &key, const QString &what, double position, bool paused)
{
    const Watch w = m_watching.value(key);
    if (!w.backend)
        return;
    if (what != QLatin1String("stopped")) {
        w.backend->reportProgress(w.item.id, position, paused);
        return;
    }
    m_watching.remove(key);
    QPointer<LibraryClient> client = m_client;
    w.backend->reportStopped(w.item.id, position, [client, backend = w.backend] {
        if (client) {                        // the TV's Continue Watching
            emit client->userDataChanged();
            client->loadHome();
        }
        if (backend)
            backend->deleteLater();
    });
}

void PhoneLibrary::watchNext(const QString &key, std::function<void(QString id)> reply)
{
    const Watch w = m_watching.value(key);
    if (!w.backend || w.item.seriesId.isEmpty()) {
        reply({});
        return;
    }
    // The season's list, and the season after it: what comes next there is
    // sure, while "next up" may still be this one for a moment.
    const QString id = w.item.id, series = w.item.seriesId;
    QPointer<Backend> backend = w.backend;
    backend->fetch(backend->episodesSource(series, w.item.seasonId), [backend, id, series, reply](const QList<MediaItem> &episodes) {
        for (qsizetype i = 0; i + 1 < episodes.size(); ++i)
            if (episodes.at(i).id == id)
                return reply(episodes.at(i + 1).id);
        if (!backend)
            return reply({});
        backend->nextUp(series, [id, reply](const MediaItem &next) { reply(next.id == id ? QString() : next.id); });
    });
}

bool PhoneLibrary::setPlayed(const QString &id, bool played)
{
    if (!m_known.contains(id))
        return false;
    m_client->setPlayed(id, played);
    return true;
}

bool PhoneLibrary::setFavorite(const QString &id, bool favorite)
{
    if (!m_known.contains(id))
        return false;
    m_client->setFavorite(id, favorite);
    return true;
}
