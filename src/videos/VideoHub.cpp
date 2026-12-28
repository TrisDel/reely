#include "VideoHub.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>

#ifdef REEL_WEB
#include "../web/WebServer.h"
#endif

namespace {

constexpr int kFeedMinutes = 30;
constexpr int kFeedVideos = 12;     // per channel
constexpr int kFeedJobs = 2;        // channels asked at the same time
constexpr int kChannelPage = 40;
constexpr int kNewVideos = 30;
constexpr int kMaxChannels = 100;
constexpr int kMaxLater = 200;
constexpr int kMaxWatched = 60;

QString feedKey(const QString &app, const QString &channel) { return app + QLatin1Char(':') + channel; }

bool writeJson(const QString &path, const QJsonObject &o)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(o).toJson(QJsonDocument::Compact)) >= 0 && f.commit())
        return true;
    qWarning("reely: videos: couldn't write %s: %s", qPrintable(path), qPrintable(f.errorString()));
    return false;
}

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

} // namespace

QString VideoHub::storePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/reely/videos.json");
}

QString VideoHub::cachePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/reely/videos-feeds.json");
}

QString VideoHub::homesPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/reely/videos-homes.json");
}

VideoHub::VideoHub(QObject *parent)
    : QObject(parent)
{
    m_off = QSettings().value(QStringLiteral("videos/off")).toStringList();
    m_added = QSettings().value(QStringLiteral("videos/added")).toStringList();
    load();
    loadFeeds();
    m_watch = new QTimer(this);
    m_watch->setInterval(60 * 1000);
    connect(m_watch, &QTimer::timeout, this, &VideoHub::lookForNotes);
    m_watch->start();
#ifdef REEL_WEB
    WebServer::setVideos(this);
    connect(this, &QObject::destroyed, [] { WebServer::setVideos(nullptr); });
#endif
}

void VideoHub::addSource(VideoSource *source)
{
    source->setParent(this);
    for (VideoSource *&s : m_sources)
        if (s->id() == source->id()) {
            s->rest();
            s->deleteLater();
            s = source;
            if (const auto h = m_homes.find(source->id()); h != m_homes.end())
                *h = {{}, h->rows, false, false, {}};       // the new version is asked; until then what was there
            emit appsChanged();
            emit changed();
            return;
        }
    m_sources.append(source);
    emit appsChanged();
}

void VideoHub::removeSource(const QString &app)
{
    VideoSource *s = source(app);
    if (!s)
        return;
    m_sources.removeAll(s);
    s->rest();
    s->deleteLater();
    m_homes.remove(app);
    emit appsChanged();
}

void VideoHub::setPulled(const QString &app, bool pulled)
{
    if (VideoSource *s = source(app))
        s->setPulled(pulled);
}

VideoSource *VideoHub::source(const QString &app) const
{
    for (VideoSource *s : m_sources)
        if (s->id() == app)
            return s;
    return nullptr;
}

// ---------------------------------------------------------------------------
// Which apps there are

QVariantList VideoHub::allApps() const
{
    QVariantList out;
    for (const VideoSource *s : m_sources)
        out.append(QVariantMap{{"id", s->id()}, {"name", s->name()}, {"follow", s->follows()},
                               {"on", s->outside() ? m_added.contains(s->id()) : !m_off.contains(s->id())}});
    return out;
}

QVariantList VideoHub::apps() const
{
    QVariantList out;
    for (const QVariant &a : allApps())
        if (a.toMap().value(QStringLiteral("on")).toBool())
            out.append(a);
    return out;
}

bool VideoHub::setAppOn(const QString &app, bool on)
{
    VideoSource *s = source(app);
    if (!s)
        return false;
    if (s->outside()) {
        if (m_added.contains(app) == on)
            return true;
        m_added.removeAll(app);
        if (on)
            m_added.append(app);
        else
            s->rest();
        m_homes.remove(app);
        QSettings().setValue(QStringLiteral("videos/added"), m_added);
        emit appsChanged();
        return true;
    }
    if (m_off.contains(app) != on)
        return true;                        // so already
    m_off.removeAll(app);
    if (!on)
        m_off.append(app);
    QSettings().setValue(QStringLiteral("videos/off"), m_off);
    emit appsChanged();
    return true;
}

QString VideoHub::appName(const QString &app) const
{
    const VideoSource *s = source(app);
    return s ? s->name() : QString();
}

QVariantMap VideoHub::about(const QString &app) const
{
    const VideoSource *s = source(app);
    return s ? s->about() : QVariantMap();
}

QVariantList VideoHub::settings(const QString &app) const
{
    const VideoSource *s = source(app);
    return s ? s->settings() : QVariantList();
}

bool VideoHub::setSetting(const QString &app, const QString &id, const QVariant &value)
{
    VideoSource *s = source(app);
    if (!s || !s->setSetting(id, value))
        return false;
    // Its first page may be another one now.
    emit settingsChanged(app);
    refresh(app, true);
    return true;
}

bool VideoHub::notesAllowed(const QString &app) const
{
    return QSettings().value(QStringLiteral("videos/notes/") + app, false).toBool();
}

void VideoHub::setNotesAllowed(const QString &app, bool on)
{
    QSettings().setValue(QStringLiteral("videos/notes/") + app, on);
    emit settingsChanged(app);
}

void VideoHub::lookForNotes()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const QString &app : std::as_const(m_added)) {
        VideoSource *s = source(app);
        if (!s || s->watchEvery() <= 0 || !notesAllowed(app) || now - m_looked.value(app, 0) < s->watchEvery() * 60000LL - 5000)
            continue;
        m_looked.insert(app, now);
        s->watch([this, app](const QVariantList &notes, const QString &) {
            QSettings settings;
            const QString seenKey = QStringLiteral("videos/notesSeen/") + app;
            QStringList seen = settings.value(seenKey).toStringList();
            QList<qint64> &shown = m_shown[app];
            const qint64 at = QDateTime::currentMSecsSinceEpoch();
            shown.removeIf([at](qint64 t) { return at - t > 3600 * 1000; });
            for (const QVariant &v : notes) {
                QVariantMap n = v.toMap();
                const QString id = n.value(QStringLiteral("id")).toString();
                if (seen.contains(id) || shown.size() >= 3 || !m_added.contains(app))
                    continue;
                seen.append(id);
                shown.append(at);
                const QVariantMap about = this->about(app);
                n.insert(QStringLiteral("name"), about.value(QStringLiteral("name")));
                n.insert(QStringLiteral("icon"), about.value(QStringLiteral("icon")));
                emit note(app, n);
            }
            while (seen.size() > 200)
                seen.removeFirst();
            settings.setValue(seenKey, seen);
        });
    }
}

QVariantMap VideoHub::kept(const QString &app) const
{
    const auto mine = [&](const QVariant &v) { return v.toMap().value(QStringLiteral("app")) == app; };
    return {{"channels", int(channels(app).size())}, {"later", int(std::count_if(m_later.cbegin(), m_later.cend(), mine))},
            {"started", int(std::count_if(m_watched.cbegin(), m_watched.cend(), [&](const Watched &w) { return mine(w.video); }))}};
}

void VideoHub::forget(const QString &app)
{
    VideoSource *s = source(app);
    if (!s)
        return;
    const auto mine = [&](const QVariant &v) { return v.toMap().value(QStringLiteral("app")) == app; };
    m_channels.removeIf(mine);
    m_later.removeIf(mine);
    m_feedQueue.removeIf(mine);
    m_watched.removeIf([&](const auto &it) { return mine(it.value().video); });
    m_known.removeIf([&](const auto &it) { return mine(it.value()); });
    m_feeds.removeIf([&](const auto &it) { return it.key().startsWith(app + QLatin1Char(':')); });
    m_homes.remove(app);
    QSettings().remove(QStringLiteral("videos/notes/") + app);
    QSettings().remove(QStringLiteral("videos/notesSeen/") + app);
    if (std::any_of(m_results.cbegin(), m_results.cend(), mine)) {
        m_results.clear();
        m_searchText.clear();
        emit searchChanged();
    }
    s->forget();
    save();
    saveFeeds();
    saveHomes();
    emit changed();
}

// ---------------------------------------------------------------------------
// Kept on disk

// Only what a video is made of, in the types it has: what's stored may have
// come through QML or a restored backup.
QVariantMap VideoHub::clean(const QVariantMap &v)
{
    const QString key = v.value(QStringLiteral("key")).toString();
    const QString url = v.value(QStringLiteral("watchUrl")).toString();
    if (key.isEmpty() || !url.startsWith(QLatin1String("https://")))
        return {};
    QVariantMap out{{"key", key}, {"watchUrl", url}};
    for (const char *k : {"app", "id", "title", "channel", "channelId", "thumbUrl"})
        out.insert(QLatin1String(k), v.value(QLatin1String(k)).toString());
    out.insert(QStringLiteral("durationSec"), v.value(QStringLiteral("durationSec")).toInt());
    out.insert(QStringLiteral("timestamp"), v.value(QStringLiteral("timestamp")).toLongLong());
    out.insert(QStringLiteral("live"), v.value(QStringLiteral("live")).toBool());
    if (v.value(QStringLiteral("shape")).toString() == QLatin1String("poster"))
        out.insert(QStringLiteral("shape"), QStringLiteral("poster"));
    if (v.value(QStringLiteral("page")).toBool())
        out.insert(QStringLiteral("page"), true);
    return out;
}

void VideoHub::load()
{
    const QJsonObject o = readJson(storePath());
    for (const QJsonValue &c : o.value(QStringLiteral("channels")).toArray()) {
        const QString app = c[QStringLiteral("app")].toString(), id = c[QStringLiteral("id")].toString();
        if (!app.isEmpty() && !id.isEmpty())
            m_channels.append(QVariantMap{{"app", app}, {"id", id}, {"name", c[QStringLiteral("name")].toString()}});
    }
    for (const QJsonValue &v : o.value(QStringLiteral("later")).toArray())
        if (const QVariantMap video = clean(v.toObject().toVariantMap()); !video.isEmpty())
            m_later.append(video);
    for (const QJsonValue &v : o.value(QStringLiteral("watched")).toArray()) {
        const Watched w{v[QStringLiteral("position")].toDouble(), v[QStringLiteral("duration")].toDouble(),
                        v[QStringLiteral("at")].toInteger(), clean(v[QStringLiteral("video")].toObject().toVariantMap())};
        if (!w.video.isEmpty())
            m_watched.insert(w.video.value(QStringLiteral("key")).toString(), w);
    }
    remember(m_later);
}

void VideoHub::save() const
{
    QJsonArray watched;
    for (const Watched &w : m_watched)
        watched.append(QJsonObject{{"position", w.position}, {"duration", w.duration}, {"at", w.at},
                                   {"video", QJsonObject::fromVariantMap(w.video)}});
    writeJson(storePath(), {{"channels", QJsonArray::fromVariantList(m_channels)},
                            {"later", QJsonArray::fromVariantList(m_later)}, {"watched", watched}});
}

void VideoHub::loadFeeds()
{
    const QJsonObject o = readJson(cachePath());
    for (auto it = o.begin(); it != o.end(); ++it) {
        Feed f;
        f.at = QDateTime::fromSecsSinceEpoch((*it)[QStringLiteral("at")].toInteger());
        for (const QJsonValue &v : (*it)[QStringLiteral("videos")].toArray())
            if (const QVariantMap video = clean(v.toObject().toVariantMap()); !video.isEmpty())
                f.videos.append(video);
        remember(f.videos);
        m_feeds.insert(it.key(), f);
    }
    const QJsonObject homes = readJson(homesPath());
    for (auto it = homes.begin(); it != homes.end(); ++it) {
        if (!m_added.contains(it.key()))
            continue;
        Home h;
        for (const QJsonValue &r : it->toArray()) {
            QVariantList videos;
            for (const QJsonValue &v : r[QStringLiteral("videos")].toArray())
                if (const QVariantMap video = clean(v.toObject().toVariantMap()); video.value(QStringLiteral("app")).toString() == it.key())
                    videos.append(video);
            if (const QString title = r[QStringLiteral("title")].toString(); !videos.isEmpty())
                h.rows.append(QVariantMap{{"id", QStringLiteral("own:") + title}, {"title", title}, {"videos", videos}});
            remember(videos);
        }
        m_homes.insert(it.key(), h);
    }
}

void VideoHub::saveFeeds() const
{
    QJsonObject o;
    for (const QVariant &c : m_channels) {   // only the channels still followed
        const QVariantMap m = c.toMap();
        const QString key = feedKey(m.value(QStringLiteral("app")).toString(), m.value(QStringLiteral("id")).toString());
        if (const auto f = m_feeds.constFind(key); f != m_feeds.cend())
            o.insert(key, QJsonObject{{"at", f->at.toSecsSinceEpoch()}, {"videos", QJsonArray::fromVariantList(f->videos)}});
    }
    writeJson(cachePath(), o);
}

// What was there last time, straight away: no waiting for a website after a
// restart. Asked again all the same.
void VideoHub::saveHomes() const
{
    QJsonObject o;
    for (auto it = m_homes.cbegin(); it != m_homes.cend(); ++it)
        if (!it->rows.isEmpty())
            o.insert(it.key(), QJsonArray::fromVariantList(it->rows));
    writeJson(homesPath(), o);
}

void VideoHub::remember(const QVariantList &videos)
{
    if (m_known.size() > 5000)
        m_known.clear();
    for (const QVariant &v : videos) {
        const QVariantMap m = v.toMap();
        m_known.insert(m.value(QStringLiteral("key")).toString(), m);
    }
}

QVariantList VideoHub::withProgress(const QVariantList &videos) const
{
    QVariantList out;
    for (const QVariant &v : videos) {
        QVariantMap m = v.toMap();
        const auto w = m_watched.constFind(m.value(QStringLiteral("key")).toString());
        m.insert(QStringLiteral("progress"), w != m_watched.cend() && w->duration > 0 ? w->position / w->duration : 0.0);
        out.append(m);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Rows

QVariantList VideoHub::homeRows(const QString &app) const
{
    QVariantList rows;
    auto add = [&](const char *id, const QString &title, const QVariantList &videos) {
        if (!videos.isEmpty())
            rows.append(QVariantMap{{"id", QLatin1String(id)}, {"title", title}, {"videos", withProgress(videos)}});
    };
    QVariantList fresh;
    for (const QVariant &c : channels(app))
        fresh += m_feeds.value(feedKey(app, c.toMap().value(QStringLiteral("id")).toString())).videos;
    std::stable_sort(fresh.begin(), fresh.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("timestamp")).toLongLong() > b.toMap().value(QStringLiteral("timestamp")).toLongLong();
    });
    QList<Watched> started;
    for (const Watched &w : m_watched)
        if (w.video.value(QStringLiteral("app")) == app)
            started.append(w);
    std::sort(started.begin(), started.end(), [](const Watched &a, const Watched &b) { return a.at > b.at; });
    QVariantList going;
    for (const Watched &w : std::as_const(started))
        going.append(w.video);

    add("new", tr("New from your channels"), fresh.mid(0, kNewVideos));
    add("continue", tr("Continue watching"), going);
    if (const VideoSource *s = source(app); s && s->outside()) {      // the rest is the app's
        if (s->follows())
            rows += laterRows(app);
        for (const QVariant &r : m_homes.value(app).rows) {
            QVariantMap row = r.toMap();
            row[QStringLiteral("videos")] = withProgress(row.value(QStringLiteral("videos")).toList());
            rows.append(row);
        }
        return rows;
    }
    for (const QVariant &r : laterRows(app))
        rows.append(r);
    if (const VideoSource *s = source(app); s && !s->featured().id.isEmpty())
        add("featured", s->featured().title, m_feeds.value(feedKey(app, s->featured().id)).videos);
    return rows;
}

QVariantList VideoHub::channelRows(const QString &app) const
{
    QVariantList rows;
    for (const QVariant &c : channels(app)) {
        const QVariantMap m = c.toMap();
        const QVariantList videos = m_feeds.value(feedKey(app, m.value(QStringLiteral("id")).toString())).videos;
        if (!videos.isEmpty())
            rows.append(QVariantMap{{"id", m.value(QStringLiteral("id"))}, {"title", m.value(QStringLiteral("name"))},
                                    {"videos", withProgress(videos)}});
    }
    return rows;
}

QVariantList VideoHub::laterRows(const QString &app) const
{
    QVariantList mine;
    for (const QVariant &v : m_later)
        if (v.toMap().value(QStringLiteral("app")) == app)
            mine.append(v);
    if (mine.isEmpty())
        return {};
    return {QVariantMap{{"id", QStringLiteral("later")}, {"title", tr("Watch later")}, {"videos", withProgress(mine)}}};
}

// ---------------------------------------------------------------------------
// The channels' newest videos

void VideoHub::refresh(const QString &app, bool force)
{
    const QDateTime now = QDateTime::currentDateTime();
    if (VideoSource *s = source(app); s && s->outside()) {
        if (s->follows())
            refreshChannels(app, force);
        Home &h = m_homes[app];
        if (h.loading || (!force && h.at.isValid() && h.at <= now && h.at.secsTo(now) < kFeedMinutes * 60))
            return;
        h.loading = true;
        emit changed();
        s->home([this, app](const QVariantMap &page, const QString &error) {
            if (!m_homes.contains(app))
                return;                      // taken off meanwhile
            Home &home = m_homes[app];
            const bool more = page.value(QStringLiteral("more")).toBool();
            home.loading = more;
            home.error = error;
            // What there is so far only helps where there was nothing.
            if (error.isEmpty() && (!more || home.rows.isEmpty() || home.partly)) {   // else what was there stays
                home.partly = more;
                home.rows = page.value(QStringLiteral("rows")).toList();
                for (const QVariant &r : std::as_const(home.rows))
                    remember(r.toMap().value(QStringLiteral("videos")).toList());
                if (!more) {
                    home.at = QDateTime::currentDateTime();
                    saveHomes();
                }
            }
            if (!more)
                QTimer::singleShot(0, this, &VideoHub::nextAhead);
            emit changed();
        });
        return;
    }
    refreshChannels(app, force);
}

void VideoHub::refreshChannels(const QString &app, bool force)
{
    const QDateTime now = QDateTime::currentDateTime();
    if (!source(app) || refreshing())
        return;
    QVariantList ask = channels(app);
    if (const VideoSource::Featured f = source(app)->featured(); !f.id.isEmpty())
        ask.append(QVariantMap{{"app", app}, {"id", f.id}});
    for (const QVariant &c : std::as_const(ask)) {
        const Feed f = m_feeds.value(feedKey(app, c.toMap().value(QStringLiteral("id")).toString()));
        if (force || !f.at.isValid() || f.at.secsTo(now) >= kFeedMinutes * 60 || f.at > now)
            m_feedQueue.append(c);
    }
    if (m_feedQueue.isEmpty())
        return;
    m_feedFailed = 0;
    m_feedAsked = int(m_feedQueue.size());
    for (int i = 0; i < kFeedJobs; ++i)
        nextFeed();
    emit changed();
}

void VideoHub::lookAhead()
{
    for (const QString &app : std::as_const(m_added))
        if (const VideoSource *s = source(app); s && !s->follows() && !m_ahead.contains(app))      // asking all those channels every hour is too much
            m_ahead << app;
    nextAhead();
}

void VideoHub::nextAhead()
{
    const auto busy = [this](const QString &app) { return m_homes.value(app).loading; };
    while (!m_ahead.isEmpty() && !std::any_of(m_added.cbegin(), m_added.cend(), busy)) {
        const QString app = m_ahead.takeFirst();
        if (m_added.contains(app))
            refresh(app);                    // nothing when it was asked a moment ago
    }
}

void VideoHub::nextFeed()
{
    if (m_feedQueue.isEmpty()) {
        if (m_feedJobs.isEmpty()) {
            if (m_feedFailed < m_feedAsked)
                m_error.clear();   // something came: no need to complain
            saveFeeds();
            emit changed();
        }
        return;
    }
    const QVariantMap c = m_feedQueue.takeFirst().toMap();
    const QString app = c.value(QStringLiteral("app")).toString(), id = c.value(QStringLiteral("id")).toString();
    VideoSource *s = source(app);
    if (!s) {
        nextFeed();
        return;
    }
    auto *ticket = new QObject(this);   // "one is running", whatever the source does
    m_feedJobs.append(ticket);
    s->channel(id, kFeedVideos, [this, ticket, app, id](const QVariantList &videos, const QString &error) {
        m_feedJobs.removeAll(ticket);
        ticket->deleteLater();
        const VideoSource *asked = source(app);
        if (error.isEmpty() && !isFollowed(app, id) && !(asked && !asked->featured().id.isEmpty() && asked->featured().id == id && !m_off.contains(app))) {
            // Not followed any more, or its app was removed meanwhile.
        } else if (error.isEmpty()) {
            m_feeds.insert(feedKey(app, id), {QDateTime::currentDateTime(), videos});
            remember(videos);
        } else {
            ++m_feedFailed;
            m_error = error;
        }
        emit changed();
        nextFeed();
    });
}

void VideoHub::openChannel(const QString &app, const QString &channelId)
{
    VideoSource *s = source(app);
    if (!s || !s->channelIdOk(channelId)) {
        emit channelLoaded(app, channelId, {}, tr("That channel can't be opened."));
        return;
    }
    s->channel(channelId, kChannelPage, [this, app, channelId](const QVariantList &videos, const QString &error) {
        remember(videos);
        emit channelLoaded(app, channelId, withProgress(videos), error);
    });
}

void VideoHub::openPage(const QString &app, const QString &videoId)
{
    VideoSource *s = source(app);
    if (!s || !s->outside())
        return;
    s->page(videoId, [this, app, videoId](const QVariantMap &page, const QString &error) {
        for (const QVariant &r : page.value(QStringLiteral("rows")).toList())
            remember(r.toMap().value(QStringLiteral("videos")).toList());
        emit pageLoaded(app, videoId, page, error);
    });
}

bool VideoHub::resolve(const QVariantMap &video, bool simple)
{
    VideoSource *s = source(video.value(QStringLiteral("app")).toString());
    const QString url = video.value(QStringLiteral("watchUrl")).toString();
    // Answered later, also when the source knows at once.
    return s && s->resolve(video, simple, [this, url](const QVariantMap &streams, const QString &error) {
        QTimer::singleShot(0, this, [this, url, streams, error] {
            if (error.isEmpty())
                emit streamResolved(url, streams);
            else
                emit streamResolveFailed(url, error);
        });
    });
}

void VideoHub::screen(const QString &app, const QString &what, const QString &of)
{
    VideoSource *s = source(app);
    if (!s)
        return;
    s->screen(what, of, [this, app](const QVariantMap &scene, const QString &error) {
        QTimer::singleShot(0, this, [this, app, scene, error] {
            if (scene.isEmpty())
                emit sceneFailed(app, error.isEmpty() ? tr("%1 didn't answer.").arg(appName(app)) : error);
            else
                emit sceneReady(app, scene);
        });
    });
}

bool VideoHub::listens(const QString &app) const
{
    VideoSource *s = source(app);
    return s && s->listens();
}

void VideoHub::ask(const QString &app, const QString &words)
{
    VideoSource *s = source(app);
    if (!s)
        return;
    s->ask(words, [this, app](const QVariantMap &answer, const QString &error) {
        QTimer::singleShot(0, this, [this, app, answer, error] { emit voiceAnswered(app, answer, error); });
    });
}

void VideoHub::listen(const QVariantMap &video)
{
    const QString key = video.value(QStringLiteral("key")).toString(), app = video.value(QStringLiteral("app")).toString();
    VideoSource *s = source(app);
    const auto failed = [this, key](const QString &message) { QTimer::singleShot(0, this, [this, key, message] { emit soundFailed(key, message); }); };
    if (!s)
        return failed(tr("This app isn't there any more."));
    const bool asked = s->resolve(video, false, [this, key, video, app, failed](const QVariantMap &streams, const QString &error) {
        const QString url = streams.value(QStringLiteral("url")).toString();
        if (!error.isEmpty() || url.isEmpty())
            return failed(error.isEmpty() ? tr("There's nothing to listen to there.") : error);
        // What the card says, unless the directory knows better.
        const QVariantMap found = streams.value(QStringLiteral("sound")).toMap();
        const auto pick = [&](const char *there, const char *here) {
            const QString v = found.value(QLatin1String(there)).toString();
            return v.isEmpty() ? video.value(QLatin1String(here)).toString() : v;
        };
        const QVariantMap track{{"kind", "track"}, {"outside", true}, {"key", key}, {"id", key}, {"url", url}, {"title", pick("title", "title")},
                                {"artist", pick("sub", "channel")}, {"album", appName(app)}, {"artUrl", pick("art", "thumbUrl")},
                                {"live", found.value(QStringLiteral("live"), video.value(QStringLiteral("live"))).toBool()}};
        QTimer::singleShot(0, this, [this, key, track] { emit soundReady(key, track); });
    });
    if (!asked)
        failed(tr("This app can't play that."));
}

// ---------------------------------------------------------------------------
// Searching

void VideoHub::search(const QString &app, const QString &text)
{
    VideoSource *s = source(app);
    if (!s)
        return;
    if (m_searchJob)
        s->cancel(m_searchJob);
    m_searchJob = nullptr;
    const int gen = ++m_searchGen;       // an older answer is ignored
    m_searchText = text;
    m_searchError.clear();
    m_searching = !text.trimmed().isEmpty();
    if (!m_searching)
        m_results.clear();
    emit searchChanged();
    if (!m_searching)
        return;
    m_searchJob = s->search(text, [this, gen](const QVariantList &videos, const QString &error) {
        if (gen != m_searchGen)
            return;
        m_searching = false;
        m_searchError = error;
        m_results = videos;
        remember(videos);
        emit searchChanged();
    });
}

void VideoHub::webSearch(const QString &app, const QString &text, VideoSource::Reply reply)
{
    find(app, text, std::move(reply));
}

QObject *VideoHub::find(const QString &app, const QString &text, VideoSource::Reply reply)
{
    VideoSource *s = source(app);
    if (!s || text.trimmed().isEmpty()) {
        reply({}, tr("Type something to search for."));
        return nullptr;
    }
    return s->search(text, [this, reply](const QVariantList &videos, const QString &error) {
        remember(videos);
        reply(withProgress(videos), error);
    });
}

void VideoHub::cancelFind(const QString &app, QObject *job)
{
    if (VideoSource *s = source(app); s && job)
        s->cancel(job);
}

// ---------------------------------------------------------------------------
// Following

QVariantList VideoHub::channels(const QString &app) const
{
    if (app.isEmpty())
        return m_channels;
    QVariantList out;
    for (const QVariant &c : m_channels)
        if (c.toMap().value(QStringLiteral("app")) == app)
            out.append(c);
    return out;
}

bool VideoHub::isFollowed(const QString &app, const QString &channelId) const
{
    return std::any_of(m_channels.cbegin(), m_channels.cend(), [&](const QVariant &c) {
        const QVariantMap m = c.toMap();
        return m.value(QStringLiteral("app")) == app && m.value(QStringLiteral("id")) == channelId;
    });
}

void VideoHub::setFollowed(const QString &app, const QString &channelId, const QString &name, bool on)
{
    const VideoSource *s = source(app);
    if (!s || !s->channelIdOk(channelId) || on == isFollowed(app, channelId))
        return;
    if (on) {
        if (m_channels.size() >= kMaxChannels)
            return;
        m_channels.prepend(QVariantMap{{"app", app}, {"id", channelId}, {"name", name.isEmpty() ? channelId : name.left(100)}});
    } else {
        m_channels.removeIf([&](const QVariant &c) {
            const QVariantMap m = c.toMap();
            return m.value(QStringLiteral("app")) == app && m.value(QStringLiteral("id")) == channelId;
        });
        m_feeds.remove(feedKey(app, channelId));
    }
    save();
    emit changed();
    if (on)
        refresh(app);
}

QVariantMap VideoHub::followMany(const QString &app, const QVariantList &channels)
{
    const VideoSource *s = source(app);
    int added = 0, already = 0, full = 0, wrong = 0;
    for (const QVariant &c : channels) {
        const QString id = c.toMap().value(QStringLiteral("id")).toString().trimmed();
        const QString name = c.toMap().value(QStringLiteral("name")).toString().simplified();
        if (!s || !s->channelIdOk(id))
            ++wrong;
        else if (isFollowed(app, id))
            ++already;
        else if (m_channels.size() >= kMaxChannels)
            ++full;
        else {
            // The first in the file ends up first, as it was on YouTube.
            m_channels.insert(added, QVariantMap{{"app", app}, {"id", id}, {"name", name.isEmpty() ? id : name.left(100)}});
            ++added;
        }
    }
    if (added) {
        save();
        emit changed();
        refresh(app);
    }
    return {{"added", added}, {"already", already}, {"full", full}, {"wrong", wrong}};
}

void VideoHub::followText(const QString &app, const QString &text, std::function<void(QString, QString)> done)
{
    VideoSource *s = source(app);
    const QString asked = s ? s->channelFromText(text) : QString();
    if (asked.isEmpty()) {
        done({}, tr("That isn't a channel: type its name as the app shows it, or paste its address."));
        return;
    }
    s->channel(asked, kFeedVideos, [this, s, app, asked, done](const QVariantList &videos, const QString &error) {
        if (!error.isEmpty() || videos.isEmpty()) {
            done({}, error.isEmpty() ? tr("That channel has no videos.") : error);
            return;
        }
        // Its real id, so following it from a video later is the same channel.
        const QVariantMap first = videos.first().toMap();
        const QString found = first.value(QStringLiteral("channelId")).toString();
        const QString id = s->channelIdOk(found) ? found : asked;
        const QString name = first.value(QStringLiteral("channel")).toString();
        m_feeds.insert(feedKey(app, id), {QDateTime::currentDateTime(), videos});
        remember(videos);
        setFollowed(app, id, name, true);
        saveFeeds();
        done(name.isEmpty() ? id : name, {});
    });
}

// ---------------------------------------------------------------------------
// Watch later, and how far

bool VideoHub::isLater(const QString &key) const
{
    return std::any_of(m_later.cbegin(), m_later.cend(),
                       [&](const QVariant &v) { return v.toMap().value(QStringLiteral("key")) == key; });
}

void VideoHub::setLater(const QVariantMap &video, bool on)
{
    const QVariantMap v = clean(video);
    const QString key = v.value(QStringLiteral("key")).toString();
    if (key.isEmpty() || on == isLater(key))
        return;
    if (on) {
        m_later.prepend(v);
        if (m_later.size() > kMaxLater)
            m_later.resize(kMaxLater);
    } else {
        m_later.removeIf([&](const QVariant &l) { return l.toMap().value(QStringLiteral("key")) == key; });
    }
    save();
    emit changed();
}

int VideoHub::position(const QString &key) const
{
    return int(m_watched.value(key).position);
}

void VideoHub::savePosition(const QVariantMap &video, double position, double duration)
{
    const QVariantMap v = clean(video);
    const QString key = v.value(QStringLiteral("key")).toString();
    if (key.isEmpty() || v.value(QStringLiteral("live")).toBool())
        return;
    // Its app was removed while it played: nothing new is kept.
    const QString app = v.value(QStringLiteral("app")).toString();
    if (const VideoSource *s = source(app); s && (s->outside() ? !m_added.contains(app) : m_off.contains(app)))
        return;
    // Hardly begun: as it was. (Nearly) finished: done with it.
    if (duration > 0 && position >= std::max(duration * 0.95, duration - 60)) {
        if (!m_watched.remove(key))
            return;
    } else if (position < 30 || duration <= 0) {
        return;
    } else {
        m_watched.insert(key, {position, duration, QDateTime::currentMSecsSinceEpoch(), v});
        while (m_watched.size() > kMaxWatched)
            m_watched.erase(std::min_element(m_watched.begin(), m_watched.end(),
                                             [](const Watched &a, const Watched &b) { return a.at < b.at; }));
        remember({v});
    }
    save();
    emit changed();
}

void VideoHub::forgetPosition(const QString &key)
{
    if (!m_watched.remove(key))
        return;
    save();
    emit changed();
}

// ---------------------------------------------------------------------------
// The web page

QVariantMap VideoHub::status() const
{
    // One from outside only once it was added: the Apps page does that, and
    // says first which websites it reaches.
    QVariantList mine = allApps();
    mine.removeIf([this](const QVariant &a) {
        const QVariantMap m = a.toMap();
        return !m.value(QStringLiteral("on")).toBool() && source(m.value(QStringLiteral("id")).toString())->outside();
    });
    return {{"apps", mine}, {"channels", m_channels}, {"channelsMax", kMaxChannels}, {"later", withProgress(m_later)}};
}

bool VideoHub::playOnTv(const QString &key)
{
    const QVariantMap video = m_known.value(key);
    if (video.isEmpty())
        return false;
    emit playRequested(video);
    return true;
}
