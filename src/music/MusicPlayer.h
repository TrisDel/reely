#pragma once

#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <memory>

#include "CoverArt.h"
#include "Spectrum.h"

struct mpv_handle;
class Backend;
class LibraryClient;

// reely's music player, QML singleton `Music`: the music on a media server
// (the one the films come from, or one chosen for music only: [music]
// server), a queue, and a player of its own without a
// picture, so it plays on while you browse. Songs follow each other without
// a gap. While it plays it is NowPlaying::player(), so the phone controls it
// like a film.
//
// Things in lists are maps: kind (album, artist, playlist, track), id, title,
// artist, artistId, album, albumId, artUrl, durationSec, index, disc, year,
// count, and url for a track.
class MusicPlayer : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Music)
    QML_SINGLETON

    Q_PROPERTY(bool active READ active NOTIFY activeChanged)        // a song is loaded (playing or paused)
    Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    Q_PROPERTY(QVariantMap track READ track NOTIFY trackChanged)
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(double duration READ duration NOTIFY durationChanged)
    Q_PROPERTY(QVariantList queue READ queue NOTIFY queueChanged)
    Q_PROPERTY(int index READ index NOTIFY trackChanged)
    Q_PROPERTY(bool shuffled READ shuffled NOTIFY queueChanged)
    Q_PROPERTY(QString repeat READ repeat NOTIFY queueChanged)      // "", "all", "one"
    // For the phone (NowPlaying).
    Q_PROPERTY(QString title READ title NOTIFY trackChanged)
    Q_PROPERTY(QString artwork READ artwork NOTIFY trackChanged)
    Q_PROPERTY(bool isMusic READ isMusic CONSTANT)
    // Where the music comes from. servers: [{id, name, detail, chosen}], the
    // signed-in ones; followsFilms: whichever the TV tile uses.
    Q_PROPERTY(QVariantList servers READ servers NOTIFY serversChanged)
    Q_PROPERTY(QString serverName READ serverName NOTIFY serversChanged)
    Q_PROPERTY(bool followsFilms READ followsFilms NOTIFY serversChanged)
    // The search page: up and typing (the phone offers its keyboard), up,
    // and what's typed.
    Q_PROPERTY(bool searchActive MEMBER m_searchActive NOTIFY searchActiveChanged)
    Q_PROPERTY(bool searchOpen MEMBER m_searchOpen NOTIFY searchActiveChanged)
    Q_PROPERTY(QString searchText MEMBER m_searchText NOTIFY searchActiveChanged)

public:
    explicit MusicPlayer(QObject *parent = nullptr);
    ~MusicPlayer() override;

    void setLibrary(LibraryClient *library);
    CoverArt *covers() { return &m_covers; }

    bool active() const { return m_active; }
    bool paused() const { return m_paused; }
    bool playing() const { return m_active && !m_paused; }
    bool isMusic() const { return true; }
    QVariantMap track() const { return m_queue.value(m_index).toMap(); }
    double position() const { return m_position; }
    double duration() const;
    QVariantList queue() const { return m_queue; }
    int index() const { return m_index; }
    bool shuffled() const { return !m_unshuffled.isEmpty(); }
    QString repeat() const { return m_repeat; }
    QString title() const;
    QString artwork() const;

    QVariantList servers() const;
    QString serverName() const;
    bool followsFilms() const { return m_ownServer.isEmpty(); }
    Q_INVOKABLE void useServer(const QString &id);   // "": the films' one

    // ---- What there is ----------------------------------------------------
    // page: albums, artists, songs, playlists, album, artist, playlist (with
    // id), search (id: the text). Answers with loaded(ticket, sections, error);
    // sections: [{title, items}], empty ones left out.
    Q_INVOKABLE int load(const QString &page, const QString &id = {});
    // The cover of an album, artist or song: the server's, else one kept or
    // looked up (coverFound follows); "" for none (yet).
    Q_INVOKABLE QString cover(const QVariantMap &item);

    // ---- Playing ------------------------------------------------------------
    Q_INVOKABLE void play(const QVariantList &tracks, int index = 0, bool shuffle = false);
    // An album, artist or playlist: all its songs. what: "play", "shuffle",
    // "next" (after this song) or "last" (at the end of the queue).
    Q_INVOKABLE void playAll(const QVariantMap &item, const QString &what = QStringLiteral("play"));
    Q_INVOKABLE void add(const QVariantList &tracks, bool next);
    Q_INVOKABLE void jumpTo(int index);
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();        // the start of this song first
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void setPaused(bool paused);
    Q_INVOKABLE void seek(double relativeSeconds);
    Q_INVOKABLE void seekTo(double seconds);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void setShuffled(bool on);
    Q_INVOKABLE void cycleRepeat();

    // The equalizer's bars right now (Spectrum::kBands numbers, 0..1).
    Q_INVOKABLE QList<qreal> levels();

signals:
    void activeChanged();
    void pausedChanged();
    void playingChanged();
    void trackChanged();
    void positionChanged();
    void durationChanged();
    void queueChanged();
    void loaded(int ticket, const QVariantList &sections, const QString &error);
    void coverFound(const QString &artist, const QString &album, const QString &url);
    void failed(const QString &message);
    void serversChanged();
    void serverSwitched();               // other music: load again
    void searchActiveChanged();
    void searchSubmitted();              // the search key on the phone's keyboard

private slots:
    void processEvents();
    void applyAudioLevel();

private:
    void ensurePlayer();
    void command(std::initializer_list<QByteArray> args);
    void open(int index);                // plays the queue from here
    void lineUpNext();                   // tells mpv what comes after this song
    int nextIndex() const;               // -1: nothing
    qint64 loadFile(int index, const char *mode);
    void onTrack(int index);
    void setActive(bool on);
    QString serverId() const;            // the one in use for music
    Backend *backend() const;
    void checkServer();                  // another one now?

    QPointer<LibraryClient> m_library;
    QString m_ownServer, m_usedServer;
    CoverArt m_covers;
    Spectrum m_spectrum;
    mpv_handle *m_mpv = nullptr;

    QVariantList m_queue, m_unshuffled;
    int m_index = -1;
    QString m_repeat;
    QHash<qint64, int> m_entries;        // mpv's playlist entry -> place in the queue
    bool m_active = false, m_paused = false;
    bool m_started = false;              // mpv began a song of this queue
    bool m_reported = false;             // told the server it was played
    int m_failures = 0;                  // in a row
    double m_position = 0, m_duration = 0;
    double m_startAt = 0;                // where a podcast was left: once it plays
    int m_ticket = 0;
    bool m_searchActive = false, m_searchOpen = false;
    QString m_searchText;
};
