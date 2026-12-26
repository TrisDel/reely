#pragma once

#include <QJsonArray>

#include <QJsonObject>
#include <QUrlQuery>

#include "Backend.h"

// A Plex Media Server, through its HTTP API (JSON, X-Plex-Token).
//
// Lists are described like Jellyfin's: a path on the server and a query.
// Query items starting with "reely." aren't sent; they filter the answer
// here (Plex has no single call for, say, "on deck, films only"):
//   reely.type=movie|episode|show   only items of that type
//   reely.started=1|0               only items with / without a resume point
//   reely.hub=movie|show|episode    search: the hub of that type
//   reely.backdrop=1                only items with a background picture
// Two paths are reely's own, gathered from every film and show library:
//   reely:person (actor=<id>)  and  reely:random.
class PlexBackend : public Backend
{
    Q_OBJECT

public:
    using Backend::Backend;

    // The headers plex.tv and every server want from a client.
    static Headers clientHeaders(const LibraryClient *client, const QString &token = {});
    // Plex metadata (one entry of MediaContainer.Metadata) as reely's item.
    static MediaItem itemFrom(const QJsonObject &m, const QString &server, const QString &token);

    void fetch(const Source &source, std::function<void(Items)> done) override;
    void buildHome(HomeModel *home) override;
    Source librarySource(const QString &libraryId) const override;
    Source personSource(const QString &personId) const override;
    Source screensaverSource() const override;
    void findScreensaverVideos(std::function<void(std::optional<Source>)> done) override;
    Source searchSource(const QString &text, const QString &type, int limit) const override;
    void titles(std::function<void(Items)> done) override;

    void fetchItem(const QString &id, std::function<void(MediaItem, Items)> done) override;
    Source similarSource(const QString &id) const override;
    Source seasonsSource(const QString &seriesId) const override;
    Source episodesSource(const QString &seriesId, const QString &seasonId) const override;
    void nextUp(const QString &seriesId, std::function<void(MediaItem)> done) override;
    // Which of a series' episodes (Plex's allLeaves, in order) to go on with:
    // the one you were in the middle of, or the one after the last you saw;
    // the first when you've seen none, or all. -1: there are none.
    static int whereYouWere(const QJsonArray &episodes);

    bool canFavorite() const override { return false; }
    void setPlayed(const QString &id, bool played, std::function<void()> done) override;
    void setFavorite(const QString &, bool, std::function<void()> done) override { done(); }
    void fetchPreferences(std::function<void(QVariantMap)> done) override;

    void playbackInfo(const QString &id, bool forceTranscode, std::function<void(QVariantMap)> done) override;
    void webInfo(const QString &id, const QVariantMap &wish, std::function<void(QVariantMap)> done) override;
    void stopTranscode(const QString &playSessionId) override;
    QString streamHeaders() const override;
    QString directUrl(const QString &id) const override;
    void setPlaying(const QString &id, const QVariantMap &info) override;
    void reportStart(const QString &id, double seconds) override;
    void reportProgress(const QString &id, double seconds, bool paused) override;
    void reportStopped(const QString &id, double seconds, std::function<void()> done) override;

    void music(const QString &kind, const QString &id, std::function<void(QVariantList, bool)> done) override;
    void check(std::function<void(bool, QString)> done) override;
    void signOut() override {}   // a Plex token is the whole account's: nothing to end here

private:
    void moreTitles(QStringList sections, int start, Items have, std::function<void(Items)> done);
    QUrl url(const QString &path, const QUrlQuery &query = {}) const;
    Headers headers() const { return clientHeaders(m_client, m_account.token); }
    // GET a path; hands over MediaContainer (empty on a failure that was shown).
    void container(const QString &path, const QUrlQuery &query, std::function<void(const QJsonObject &)> done);
    // The film and show libraries: [{key, type, title}].
    void sections(std::function<void(QList<QJsonObject>)> done);
    void gather(const QString &kind, const QUrlQuery &query, std::function<void(Items)> done);
    void timeline(const QString &id, const char *state, double seconds, std::function<void()> done = {});
    void tryAddresses(QStringList left, std::function<void(bool, QString)> done);

    struct Session { QString itemId, transcodeSession, method; double duration = 0; } m_session;
};
