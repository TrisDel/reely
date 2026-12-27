#include "MusicPlayer.h"

#include "../core/AudioLevel.h"
#include "../core/NowPlaying.h"
#include "../core/SleepBlocker.h"
#include "../library/Backend.h"
#include "../library/LibraryClient.h"
#include "../player/AudioOptions.h"

#include <utility>
#include <QRandomGenerator>
#include <QSettings>
#include <QTimer>
#include <algorithm>
#include <mpv/client.h>
#include <vector>

namespace {
enum Observed : quint64 { TimePos = 1, Duration, Pause, Idle, NowOnAir };

QString text(const QVariantMap &m, const char *key) { return m.value(QLatin1String(key)).toString(); }
// From an app (radio, a podcast): not from the music server, so it gets
// none of the server's sign-in and isn't told about it.
bool outside(const QVariantMap &track) { return track.value(QStringLiteral("outside")).toBool(); }
} // namespace

MusicPlayer::MusicPlayer(QObject *parent)
    : QObject(parent)
{
    connect(&m_covers, &CoverArt::found, this, [this](const QString &artist, const QString &album, const QString &url) {
        emit coverFound(artist, album, url);
        if (text(track(), "album") == album)
            emit trackChanged();         // the phone's picture
    });
    connect(this, &MusicPlayer::playingChanged, this, [this] { SleepBlocker::instance()->hold(this, playing()); });
}

MusicPlayer::~MusicPlayer()
{
    SleepBlocker::instance()->hold(this, false);
    m_spectrum.cancel();
    if (m_mpv) {
        mpv_set_wakeup_callback(m_mpv, nullptr, nullptr);
        mpv_terminate_destroy(m_mpv);
    }
}

void MusicPlayer::setLibrary(LibraryClient *library)
{
    m_library = library;
    m_ownServer = QSettings().value(QStringLiteral("music/server")).toString();
    m_usedServer = serverId();
    connect(library, &LibraryClient::sessionChanged, this, &MusicPlayer::checkServer);
    connect(library, &LibraryClient::serversChanged, this, &MusicPlayer::checkServer);
}

// ---------------------------------------------------------------------------
// Which server

QString MusicPlayer::serverId() const
{
    if (!m_library)
        return {};
    // A server that was removed: the films' one again (the choice stays, for
    // when it's added back).
    return !m_ownServer.isEmpty() && m_library->backendFor(m_ownServer) ? m_ownServer : m_library->activeId();
}

Backend *MusicPlayer::backend() const { return m_library ? m_library->backendFor(serverId()) : nullptr; }

void MusicPlayer::checkServer()
{
    const QString now = serverId();
    const bool other = now != m_usedServer;
    m_usedServer = now;
    if (other)
        stop();                          // its songs belong to the other one
    emit serversChanged();
    if (other)
        emit serverSwitched();
}

void MusicPlayer::useServer(const QString &id)
{
    if (!id.isEmpty() && (!m_library || !m_library->backendFor(id)))
        return;
    m_ownServer = id;
    QSettings().setValue(QStringLiteral("music/server"), id);
    checkServer();
}

QVariantList MusicPlayer::servers() const
{
    QVariantList out;
    const QVariantList all = m_library ? m_library->servers() : QVariantList();
    for (const QVariant &v : all) {
        const QVariantMap s = v.toMap();
        const QString id = text(s, "id");
        QString detail = text(s, "kind") == QLatin1String("plex") ? QStringLiteral("Plex") : QStringLiteral("Jellyfin");
        if (!text(s, "userName").isEmpty())
            detail += QStringLiteral(" · ") + text(s, "userName");
        out.append(QVariantMap{{"id", id}, {"name", text(s, "name")}, {"detail", detail},
                               {"films", s.value(QStringLiteral("active"))}, {"chosen", id == m_ownServer}});
    }
    return out;
}

QString MusicPlayer::serverName() const
{
    const QString id = serverId();
    for (const QVariant &v : servers())
        if (text(v.toMap(), "id") == id)
            return text(v.toMap(), "name");
    return {};
}

double MusicPlayer::duration() const
{
    return m_duration > 0 ? m_duration : track().value(QStringLiteral("durationSec")).toDouble();
}

QString MusicPlayer::title() const
{
    const QVariantMap t = track();
    return text(t, "artist").isEmpty() ? text(t, "title") : text(t, "title") + QStringLiteral(" · ") + text(t, "artist");
}

QString MusicPlayer::artwork() const
{
    return const_cast<MusicPlayer *>(this)->cover(track());
}

// ---------------------------------------------------------------------------
// What there is

int MusicPlayer::load(const QString &page, const QString &id)
{
    const int ticket = ++m_ticket;
    Backend *backend = this->backend();
    if (!backend) {
        QTimer::singleShot(0, this, [this, ticket] { emit loaded(ticket, {}, tr("Sign in to Plex or Jellyfin first: open TV on the home screen.")); });
        return ticket;
    }
    struct Part { QString title, kind; };
    QList<Part> parts;
    if (page == QLatin1String("albums"))
        parts = {{tr("Recently played"), QStringLiteral("played")}, {tr("Recently added"), QStringLiteral("added")},
                 {tr("All albums"), QStringLiteral("albums")}};
    else if (page == QLatin1String("search"))
        parts = {{tr("Artists"), QStringLiteral("search-artist")}, {tr("Albums"), QStringLiteral("search-album")},
                 {tr("Songs"), QStringLiteral("search-track")}};
    else
        parts = {{QString(), page}};
    auto sections = std::make_shared<QVariantList>(parts.size());
    auto left = std::make_shared<int>(int(parts.size()));
    auto answered = std::make_shared<bool>(false);
    for (qsizetype i = 0; i < parts.size(); ++i) {
        const QString title = parts[i].title;
        backend->music(parts[i].kind, id, [this, ticket, sections, left, answered, i, title](const QVariantList &items, bool ok) {
            *answered = *answered || ok;
            if (!items.isEmpty())
                (*sections)[i] = QVariantMap{{"title", title}, {"items", items}};
            if (--*left > 0)
                return;
            sections->removeIf([](const QVariant &s) { return s.toMap().isEmpty(); });
            if (!*answered && m_library)
                m_library->checkServers();   // it may have another address now
            emit loaded(ticket, *sections, *answered ? QString() : tr("%1 didn't answer. Is it on?").arg(serverName()));
        });
    }
    return ticket;
}

QString MusicPlayer::cover(const QVariantMap &item)
{
    const QString art = text(item, "artUrl");
    if (!art.isEmpty() || item.isEmpty())
        return art;
    const QString kind = text(item, "kind");
    if (kind == QLatin1String("album"))
        return m_covers.cover(text(item, "artist"), text(item, "title"));
    if (kind == QLatin1String("track"))
        return m_covers.cover(text(item, "albumArtist").isEmpty() ? text(item, "artist") : text(item, "albumArtist"), text(item, "album"));
    return {};
}

// ---------------------------------------------------------------------------
// The player

void MusicPlayer::ensurePlayer()
{
    if (m_mpv)
        return;
    m_mpv = mpv_create();
    if (!m_mpv)
        qFatal("reely: mpv_create failed");
    const auto opt = [this](const char *name, const char *value) { mpv_set_option_string(m_mpv, name, value); };
    opt("config", "no");
    opt("terminal", "no");
    opt("ytdl", "no");
    opt("load-scripts", "no");
    opt("input-default-bindings", "no");
    opt("video", "no");
    opt("audio-display", "no");
    opt("idle", "yes");
    opt("gapless-audio", "yes");
    opt("prefetch-playlist", "yes");
    opt("cache", "yes");
    opt("demuxer-max-bytes", "64MiB");
    applyAudioOptions(m_mpv);
    // Never raw to a receiver: music is always decoded here.
    opt("audio-spdif", "");
    // Tests, and a box without a sound card.
    if (const QByteArray ao = qgetenv("REEL_MUSIC_AO"); !ao.isEmpty())
        opt("ao", ao.constData());
    if (mpv_initialize(m_mpv) < 0)
        qFatal("reely: mpv_initialize failed");
    mpv_observe_property(m_mpv, TimePos, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(m_mpv, Duration, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(m_mpv, Pause, "pause", MPV_FORMAT_FLAG);
    mpv_observe_property(m_mpv, Idle, "idle-active", MPV_FORMAT_FLAG);
    // What a radio station says it plays now.
    mpv_observe_property(m_mpv, NowOnAir, "metadata/by-key/icy-title", MPV_FORMAT_STRING);
    mpv_set_wakeup_callback(m_mpv, [](void *self) {
        QMetaObject::invokeMethod(static_cast<MusicPlayer *>(self), "processEvents", Qt::QueuedConnection);
    }, this);
    applyAudioLevel();
    connect(AudioLevel::instance(), &AudioLevel::changed, this, &MusicPlayer::applyAudioLevel);
}

void MusicPlayer::applyAudioLevel()
{
    double volume = AudioLevel::instance()->heard();
    // Without waiting for mpv, which can be busy opening the sound.
    const char *mute = AudioLevel::instance()->muted() ? "yes" : "no";
    mpv_set_property_async(m_mpv, 0, "volume", MPV_FORMAT_DOUBLE, &volume);
    mpv_set_property_async(m_mpv, 0, "mute", MPV_FORMAT_STRING, &mute);
}

void MusicPlayer::command(std::initializer_list<QByteArray> args)
{
    if (!m_mpv)
        return;
    std::vector<const char *> argv;
    for (const QByteArray &a : args)
        argv.push_back(a.constData());
    argv.push_back(nullptr);
    mpv_command(m_mpv, argv.data());
}

qint64 MusicPlayer::loadFile(int index, const char *mode)
{
    const QByteArray url = text(m_queue.value(index).toMap(), "url").toUtf8();
    const char *args[] = {"loadfile", url.constData(), mode, nullptr};
    mpv_node result{};
    qint64 entry = -1;
    if (mpv_command_ret(m_mpv, args, &result) >= 0) {
        if (result.format == MPV_FORMAT_NODE_MAP)
            for (int i = 0; i < result.u.list->num; ++i)
                if (qstrcmp(result.u.list->keys[i], "playlist_entry_id") == 0)
                    entry = result.u.list->values[i].u.int64;
        mpv_free_node_contents(&result);
    }
    if (entry >= 0)
        m_entries.insert(entry, index);
    return entry;
}

void MusicPlayer::setActive(bool on)
{
    if (m_active == on)
        return;
    m_active = on;
    emit activeChanged();
    emit playingChanged();
}

void MusicPlayer::open(int index)
{
    if (index < 0 || index >= m_queue.size())
        return;
    ensurePlayer();
    Backend *backend = outside(m_queue.value(index).toMap()) ? nullptr : this->backend();
    const QByteArray headers = backend ? backend->streamHeaders().toUtf8() : QByteArray();
    // One header per entry (they hold commas), as in MpvItem.
    QList<QByteArray> lines = headers.split('\n');
    lines.removeAll(QByteArray());
    std::vector<mpv_node> entries(size_t(lines.size()));
    for (qsizetype i = 0; i < lines.size(); ++i) {
        entries[size_t(i)].format = MPV_FORMAT_STRING;
        entries[size_t(i)].u.string = lines[i].data();
    }
    mpv_node_list list{int(entries.size()), entries.data(), nullptr};
    mpv_node node;
    node.format = MPV_FORMAT_NODE_ARRAY;
    node.u.list = &list;
    mpv_set_property(m_mpv, "http-header-fields", MPV_FORMAT_NODE, &node);

    m_entries.clear();
    m_started = false;
    NowPlaying::player() = this;
    loadFile(index, "replace");
    mpv_set_property_string(m_mpv, "pause", "no");
    onTrack(index);
    setActive(true);
    lineUpNext();
}

void MusicPlayer::onTrack(int index)
{
    m_index = index;
    m_position = 0;
    m_duration = 0;
    m_reported = false;
    m_startAt = track().value(QStringLiteral("start")).toDouble();
    Backend *backend = outside(track()) ? nullptr : this->backend();
    QByteArray headers = backend ? backend->streamHeaders().toUtf8() : QByteArray();
    // A string list: commas inside an entry need escaping.
    headers.replace('\\', "\\\\").replace(',', "\\,").replace('\n', ',');
    m_spectrum.start(text(track(), "url"), headers);
    emit trackChanged();
    emit positionChanged();
    emit durationChanged();
}

int MusicPlayer::nextIndex() const
{
    if (m_repeat == QLatin1String("one"))
        return m_index;
    if (m_index + 1 < m_queue.size())
        return m_index + 1;
    return m_repeat == QLatin1String("all") && !m_queue.isEmpty() ? 0 : -1;
}

void MusicPlayer::lineUpNext()
{
    if (!m_mpv || !m_active)
        return;
    command({"playlist-clear"});         // all but the playing one
    const int n = nextIndex();
    if (n >= 0)
        loadFile(n, "append");
}

void MusicPlayer::processEvents()
{
    while (m_mpv) {
        const mpv_event *e = mpv_wait_event(m_mpv, 0);
        if (e->event_id == MPV_EVENT_NONE)
            return;
        if (e->event_id == MPV_EVENT_START_FILE) {
            const auto it = m_entries.constFind(static_cast<mpv_event_start_file *>(e->data)->playlist_entry_id);
            if (it == m_entries.cend())
                continue;                // a queue that's gone
            const bool first = !m_started;
            const int index = *it;
            m_started = true;
            if (!first) {                // went on to the next by itself
                onTrack(index);
                lineUpNext();
            }
        } else if (e->event_id == MPV_EVENT_PLAYBACK_RESTART) {
            m_failures = 0;
            if (const double at = std::exchange(m_startAt, 0.0); at > 0)
                seekTo(at);
        } else if (e->event_id == MPV_EVENT_END_FILE) {
            const auto *end = static_cast<mpv_event_end_file *>(e->data);
            const auto it = m_entries.constFind(end->playlist_entry_id);
            if (end->reason != MPV_END_FILE_REASON_ERROR || it == m_entries.cend())
                continue;
            qWarning("reely: music: %s didn't play: %s", qPrintable(text(m_queue.value(*it).toMap(), "title")),
                     mpv_error_string(end->error));
            if (++m_failures == 1)
                emit failed(tr("“%1” didn't play").arg(text(m_queue.value(*it).toMap(), "title")));
            if (m_failures >= 3)         // the server is gone, not the song
                stop();
        } else if (e->event_id == MPV_EVENT_PROPERTY_CHANGE) {
            const auto *p = static_cast<mpv_event_property *>(e->data);
            if (p->format == MPV_FORMAT_NONE)
                continue;
            if (e->reply_userdata == TimePos) {
                m_position = *static_cast<double *>(p->data);
                emit positionChanged();
                // Half heard: played, for the server's "recently played".
                if (!m_reported && m_active && duration() > 0 && m_position > duration() / 2) {
                    m_reported = true;
                    if (Backend *backend = outside(track()) ? nullptr : this->backend())
                        backend->setPlayed(text(track(), "id"), true, [] {});
                }
            } else if (e->reply_userdata == NowOnAir && m_index >= 0 && m_index < m_queue.size()) {
                // "Artist - Song" under the station's name; its own words go below.
                QVariantMap t = m_queue[m_index].toMap();
                const QString now = QString::fromUtf8(*static_cast<char **>(p->data)).simplified().left(200);
                if (!t.value(QStringLiteral("live")).toBool() || now.isEmpty() || now == text(t, "artist"))
                    continue;
                if (!t.contains(QStringLiteral("about")))
                    t.insert(QStringLiteral("about"), text(t, "artist"));
                t.insert(QStringLiteral("artist"), now);
                t.insert(QStringLiteral("album"), text(t, "about"));
                m_queue[m_index] = t;
                emit trackChanged();
                emit queueChanged();
            } else if (e->reply_userdata == Duration) {
                m_duration = *static_cast<double *>(p->data);
                emit durationChanged();
            } else if (e->reply_userdata == Pause) {
                const bool paused = *static_cast<int *>(p->data);
                if (paused != m_paused) {
                    m_paused = paused;
                    emit pausedChanged();
                    emit playingChanged();
                }
            } else if (e->reply_userdata == Idle && *static_cast<int *>(p->data) && m_active && m_started) {
                stop();                  // the queue is over
            }
        }
    }
}

// ---------------------------------------------------------------------------
// The queue

void MusicPlayer::play(const QVariantList &tracks, int index, bool shuffle)
{
    QVariantList playable;
    for (qsizetype i = 0; i < tracks.size(); ++i) {
        if (text(tracks[i].toMap(), "url").isEmpty()) {
            if (i < index)
                --index;
            continue;
        }
        playable.append(tracks[i]);
    }
    if (playable.isEmpty()) {
        emit failed(tr("There's nothing to play there"));
        return;
    }
    m_failures = 0;
    m_unshuffled.clear();
    m_queue = playable;
    m_index = shuffle ? QRandomGenerator::global()->bounded(int(playable.size())) : qBound(0, index, int(playable.size()) - 1);
    if (shuffle)
        setShuffled(true);
    emit queueChanged();
    open(m_index);
}

void MusicPlayer::playAll(const QVariantMap &item, const QString &what)
{
    Backend *backend = this->backend();
    if (!backend)
        return;
    const QString kind = text(item, "kind");
    if (kind == QLatin1String("track")) {
        if (what == QLatin1String("next") || what == QLatin1String("last"))
            add({item}, what == QLatin1String("next"));
        else
            play({item});
        return;
    }
    QPointer<MusicPlayer> self(this);
    backend->music(kind == QLatin1String("artist") ? QStringLiteral("artist-songs") : kind, text(item, "id"),
                   [self, what](const QVariantList &tracks, bool) {
        if (!self)
            return;
        if (what == QLatin1String("next") || what == QLatin1String("last"))
            self->add(tracks, what == QLatin1String("next"));
        else
            self->play(tracks, 0, what == QLatin1String("shuffle"));
    });
}

void MusicPlayer::add(const QVariantList &tracks, bool next)
{
    if (!m_active) {
        play(tracks);
        return;
    }
    QVariantList playable = tracks;
    playable.removeIf([](const QVariant &t) { return text(t.toMap(), "url").isEmpty(); });
    const qsizetype at = next ? m_index + 1 : m_queue.size();
    for (qsizetype i = 0; i < playable.size(); ++i)
        m_queue.insert(at + i, playable[i]);
    if (shuffled())
        m_unshuffled += playable;
    emit queueChanged();
    lineUpNext();
}

void MusicPlayer::setShuffled(bool on)
{
    if (on == shuffled() || m_queue.isEmpty())
        return;
    const QVariant now = m_queue.value(m_index);
    if (on) {
        m_unshuffled = m_queue;
        m_queue.removeAt(m_index);
        std::shuffle(m_queue.begin(), m_queue.end(), *QRandomGenerator::global());
        m_queue.prepend(now);
        m_index = 0;
    } else {
        m_queue = m_unshuffled;
        m_unshuffled.clear();
        m_index = std::max(0, int(m_queue.indexOf(now)));
    }
    emit queueChanged();
    emit trackChanged();
    lineUpNext();
}

void MusicPlayer::cycleRepeat()
{
    m_repeat = m_repeat.isEmpty() ? QStringLiteral("all") : m_repeat == QLatin1String("all") ? QStringLiteral("one") : QString();
    emit queueChanged();
    lineUpNext();
}

void MusicPlayer::jumpTo(int index)
{
    m_failures = 0;
    open(index);
}

void MusicPlayer::next()
{
    if (!m_active)
        return;
    // The button always goes on, also when this song repeats.
    const int n = m_index + 1 < m_queue.size() ? m_index + 1 : m_repeat.isEmpty() ? -1 : 0;
    if (n >= 0)
        jumpTo(n);
    else
        stop();
}

void MusicPlayer::previous()
{
    if (!m_active)
        return;
    if (m_position > 4 || m_index == 0)
        seekTo(0);
    else
        jumpTo(m_index - 1);
}

void MusicPlayer::togglePause() { setPaused(!m_paused); }

void MusicPlayer::setPaused(bool paused)
{
    if (!m_active)
        return;
    const char *value = paused ? "yes" : "no";
    mpv_set_property_async(m_mpv, 0, "pause", MPV_FORMAT_STRING, &value);
}

void MusicPlayer::seek(double relativeSeconds)
{
    if (m_active)
        command({"seek", QByteArray::number(relativeSeconds, 'f', 2), "relative"});
}

void MusicPlayer::seekTo(double seconds)
{
    if (m_active)
        command({"seek", QByteArray::number(std::max(0.0, seconds), 'f', 2), "absolute"});
}

void MusicPlayer::stop()
{
    if (!m_active)
        return;
    m_entries.clear();
    m_started = false;
    command({"stop"});
    m_spectrum.cancel();
    m_queue.clear();
    m_unshuffled.clear();
    m_index = -1;
    m_position = m_duration = 0;
    setActive(false);
    emit queueChanged();
    emit trackChanged();
}

QList<qreal> MusicPlayer::levels()
{
    return playing() && !AudioLevel::instance()->muted() ? m_spectrum.levels(m_position) : QList<qreal>(Spectrum::kBands, 0.0);
}
