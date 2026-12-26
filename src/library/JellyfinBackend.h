#pragma once

#include <QJsonDocument>
#include <QJsonObject>
#include <QUrlQuery>

#include "Backend.h"

// A Jellyfin server (its REST API, with a MediaBrowser token).
class JellyfinBackend : public Backend
{
    Q_OBJECT

public:
    using Backend::Backend;

    // "Authorization" header value for a token (none: signing in).
    static QString authorization(const LibraryClient *client, const QString &token);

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

    void setPlayed(const QString &id, bool played, std::function<void()> done) override;
    void setFavorite(const QString &id, bool favorite, std::function<void()> done) override;
    void fetchPreferences(std::function<void(QVariantMap)> done) override;
    static QVariantMap preferencesFrom(const QJsonObject &user);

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
    void signOut() override;

private:
    void moreTitles(Items have, std::function<void(Items)> done);
    Headers headers() const;
    void getJson(const QString &path, const QUrlQuery &query, std::function<void(const QJsonDocument &)> done);
    void sendJson(const QByteArray &verb, const QString &path, const QUrlQuery &query, const QJsonObject &body,
                  std::function<void(const QJsonDocument &)> done = {});
    QUrl url(const QString &path, const QUrlQuery &query = {}) const;
    QUrlQuery userQuery() const;
    QJsonObject sessionReport(const QString &itemId, double seconds) const;

    // The playback session Jellyfin opened, for reports and stopping transcodes.
    struct Session { QString itemId, playSessionId, mediaSourceId, method; } m_session;
};
