#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>
#include <functional>
#include <optional>

#include "HomeModel.h"
#include "MediaItem.h"

class LibraryClient;
class QNetworkReply;

// One sign-in on one media server. Kept in reely.conf under [servers].
struct Account
{
    QString id;          // stable, from kind + address + user
    QString kind;        // "jellyfin" or "plex"
    QString name;        // the server's own name
    QString url;         // the address reely uses
    QString userId, userName, token;
    // Plex only.
    QString machineId;   // the server's id on plex.tv
    QString owner;       // a friend's server: who shares it; empty: yours
    QStringList addresses;   // every address plex.tv knows for it
    QString plexToken;       // the user's own plex.tv token (token: this server's)

    bool isPlex() const { return kind == QLatin1String("plex"); }
};

// What one kind of server does for reely. LibraryClient owns one per
// signed-in account and talks to the one in use; the screens never see
// which kind it is.
//
// Lists are described by a HomeRowSource (a request a list can be loaded
// and reloaded from); `fetch` turns one into items. The fields mean what
// the backend wants them to mean: Jellyfin keeps its REST path and query.
class Backend : public QObject
{
    Q_OBJECT

public:
    using Items = QList<MediaItem>;
    using Source = HomeRowSource;

    Backend(LibraryClient *client, const Account &account);

    const Account &account() const { return m_account; }
    void setAccount(const Account &account) { m_account = account; }

    // ---- Lists ------------------------------------------------------------
    virtual void fetch(const Source &source, std::function<void(Items)> done) = 0;
    // Adds the home rows (filled through LibraryClient::fillModel).
    virtual void buildHome(HomeModel *home) = 0;
    virtual Source librarySource(const QString &libraryId) const = 0;
    virtual Source personSource(const QString &personId) const = 0;
    virtual Source screensaverSource() const = 0;   // random items with backdrops
    // Where the screensaver's own videos are ("Screensaver" library or
    // collection); nullopt when there are none.
    virtual void findScreensaverVideos(std::function<void(std::optional<Source>)> done) = 0;
    // type: "Movie", "Series" or "Episode".
    virtual Source searchSource(const QString &text, const QString &type, int limit) const = 0;

    // The name of every film and series, for voice control: only id, type and
    // name are filled in. In parts, so a large library doesn't hold up the TV.
    virtual void titles(std::function<void(Items)> done) = 0;

    // ---- One item -----------------------------------------------------------
    virtual void fetchItem(const QString &id, std::function<void(MediaItem item, Items people)> done) = 0;
    virtual Source similarSource(const QString &id) const = 0;
    virtual Source seasonsSource(const QString &seriesId) const = 0;
    virtual Source episodesSource(const QString &seriesId, const QString &seasonId) const = 0;
    // The episode to play next (first one for an unstarted series); an
    // empty item when there's none.
    virtual void nextUp(const QString &seriesId, std::function<void(MediaItem)> done) = 0;

    // ---- User data ----------------------------------------------------------
    virtual bool canFavorite() const { return true; }
    virtual void setPlayed(const QString &id, bool played, std::function<void()> done) = 0;
    virtual void setFavorite(const QString &id, bool favorite, std::function<void()> done) = 0;
    // Audio/subtitle settings of the user (see TrackPreferences).
    virtual void fetchPreferences(std::function<void(QVariantMap)> done) = 0;

    // ---- Playback -----------------------------------------------------------
    // {url, method ("DirectPlay"/"Transcode"), externalSubtitles: [{url, title, lang}],
    //  playSessionId}
    virtual void playbackInfo(const QString &id, bool forceTranscode, std::function<void(QVariantMap)> done) = 0;
    // For a browser (WebWatch): always HLS with H.264 and AAC, which they all
    // play; a film that is that already is only repacked. wish: {audio: an id
    // from the last answer}. {url, method, playSessionId, mediaSourceId,
    // duration, audio: [{id, label, selected}], subtitles: [{label, lang, url}]}
    // or {error}.
    virtual void webInfo(const QString &id, const QVariantMap &wish, std::function<void(QVariantMap)> done)
    {
        Q_UNUSED(id) Q_UNUSED(wish)
        done({});
    }
    virtual void stopTranscode(const QString &playSessionId) = 0;
    // HTTP header lines mpv sends with the stream ("Name: value", one per line).
    virtual QString streamHeaders() const = 0;
    virtual QString directUrl(const QString &id) const = 0;   // the original file
    // A playback session: started, still going, stopped. `opened` tells
    // which session (playbackInfo's answer) the reports belong to.
    virtual void reportStart(const QString &id, double seconds) = 0;
    virtual void reportProgress(const QString &id, double seconds, bool paused) = 0;
    virtual void reportStopped(const QString &id, double seconds, std::function<void()> done) = 0;
    virtual void setPlaying(const QString &id, const QVariantMap &info) { Q_UNUSED(id) Q_UNUSED(info) }

    // ---- Music ----------------------------------------------------------------
    // Music lists, as MusicPlayer describes them. kind: albums, artists,
    // songs, playlists, played, added (albums); with an id: album, playlist,
    // artist-songs (tracks), artist (albums); with a text: search-artist,
    // search-album, search-track. ok: the server answered.
    virtual void music(const QString &kind, const QString &id, std::function<void(QVariantList items, bool ok)> done) = 0;

    // ---- The account --------------------------------------------------------
    // Is the server there right now, and what does it call itself.
    virtual void check(std::function<void(bool online, QString name)> done) = 0;
    virtual void signOut() = 0;   // best effort

protected:
    static constexpr int kTitles = 400, kMostTitles = 12000;      // at once, and in all
    struct Reply { bool ok = false; int status = 0; QByteArray body; QString error; };
    using Headers = QList<std::pair<QByteArray, QByteArray>>;
    // A request with the client's network access. With `quiet`, errors are
    // only handed to `done`; otherwise they are shown (errorOccurred) and
    // a 401 on the account in use signs out of it.
    void call(const QByteArray &verb, const QUrl &url, const Headers &headers, const QByteArray &body,
              std::function<void(const Reply &)> done, bool quiet = false, int timeoutMs = 15000);

    QPointer<LibraryClient> m_client;
    Account m_account;
};
