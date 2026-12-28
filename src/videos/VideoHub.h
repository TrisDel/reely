#pragma once

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <functional>

#include "VideoSource.h"

// The video apps (YouTube, ...), QML singleton `Videos`: what they share.
// Followed channels and their newest videos, Watch later, how far each video
// was watched, searching, and which apps have a tile. Also behind the web
// page (/api/videos).
//
// Kept in ~/.local/share/reely/videos.json (part of a backup); the
// channels' newest videos in ~/.cache/reely/videos-feeds.json.
class VideoHub : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Videos)
    QML_SINGLETON

    // The apps with a tile: [{id, name}].
    Q_PROPERTY(QVariantList apps READ apps NOTIFY appsChanged)
    Q_PROPERTY(bool refreshing READ refreshing NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)       // why nothing new came
    // The TV's search page (searchActive: it's open, the phone offers its keyboard).
    Q_PROPERTY(bool searchActive MEMBER m_searchActive NOTIFY searchActiveChanged)
    Q_PROPERTY(bool searchOpen MEMBER m_searchOpen NOTIFY searchActiveChanged)   // also when typing is done
    Q_PROPERTY(QString searchText READ searchText NOTIFY searchChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchChanged)
    Q_PROPERTY(QString searchError READ searchError NOTIFY searchChanged)
    Q_PROPERTY(QVariantList results READ results NOTIFY searchChanged)

public:
    explicit VideoHub(QObject *parent = nullptr);

    // Takes it over. One with the same id is replaced (a new version).
    void addSource(VideoSource *source);
    void removeSource(const QString &app);
    void setPulled(const QString &app, bool pulled);
    static QString storePath();
    static QString cachePath();
    static QString homesPath();

    QVariantList apps() const;
    QVariantList allApps() const;            // [{id, name, follow, on}]
    bool setAppOn(const QString &app, bool on);
    Q_INVOKABLE QString appName(const QString &app) const;
    // An app from outside reely: {key, name, about, more, version, sites,
    // icon}; empty for one of reely's own.
    Q_INVOKABLE QVariantMap about(const QString &app) const;
    // What people can choose for an app, and choosing (its first page is asked again).
    Q_INVOKABLE QVariantList settings(const QString &app) const;
    // Short messages over what plays: only from an app on the home screen
    // that was allowed to, at most 3 an hour, each once.
    Q_INVOKABLE bool notesAllowed(const QString &app) const;
    Q_INVOKABLE void setNotesAllowed(const QString &app, bool on);
    Q_INVOKABLE void lookForNotes();                       // every minute by itself; now, for tests
    Q_INVOKABLE bool setSetting(const QString &app, const QString &id, const QVariant &value);
    // What the box keeps for an app: {channels, later, started}, how many of
    // each. forget: all of it goes, for good.
    QVariantMap kept(const QString &app) const;
    void forget(const QString &app);
    // Its first page: being asked for, or why it isn't there.
    Q_INVOKABLE bool homeLoading(const QString &app) const { return m_homes.value(app).loading; }
    Q_INVOKABLE QString homeError(const QString &app) const { return m_homes.value(app).error; }
    // The page about one of its videos: pageLoaded answers.
    Q_INVOKABLE void openPage(const QString &app, const QString &videoId);

    bool refreshing() const { return !m_feedJobs.isEmpty() || !m_feedQueue.isEmpty(); }
    QString error() const { return m_error; }

    // The rows of an app's pages: [{id, title, videos}], empty ones left out.
    Q_INVOKABLE QVariantList homeRows(const QString &app) const;
    Q_INVOKABLE QVariantList channelRows(const QString &app) const;   // one per followed channel
    Q_INVOKABLE QVariantList laterRows(const QString &app) const;
    // Ask the followed channels for new videos: those not asked in the last
    // half hour (force: all).
    Q_INVOKABLE void refresh(const QString &app, bool force = false);
    // The first pages of the apps from outside, one app after another: while
    // the home screen shows, so a page is there when it's opened.
    Q_INVOKABLE void lookAhead();

    // One channel's page: channelLoaded answers.
    Q_INVOKABLE void openChannel(const QString &app, const QString &channelId);

    Q_INVOKABLE void search(const QString &app, const QString &text);
    QString searchText() const { return m_searchText; }
    bool searching() const { return m_searching; }
    QString searchError() const { return m_searchError; }
    QVariantList results() const { return withProgress(m_results); }

    QVariantList channels(const QString &app = {}) const;             // [{app, id, name}]
    Q_INVOKABLE bool isFollowed(const QString &app, const QString &channelId) const;
    Q_INVOKABLE void setFollowed(const QString &app, const QString &channelId, const QString &name, bool on);
    // Many at once, such as subscriptions brought from YouTube: [{id, name}].
    // {added, already, full: no room left for these, wrong: not channels}.
    QVariantMap followMany(const QString &app, const QVariantList &channels);
    // From "@name" or an address: looked up first; done(name, error).
    void followText(const QString &app, const QString &text, std::function<void(QString, QString)> done);

    Q_INVOKABLE bool isLater(const QString &key) const;
    Q_INVOKABLE void setLater(const QVariantMap &video, bool on);

    // Continue watching: from half a minute in until nearly the end.
    Q_INVOKABLE int position(const QString &key) const;
    Q_INVOKABLE void savePosition(const QVariantMap &video, double position, double duration);
    Q_INVOKABLE void forgetPosition(const QString &key);
    // The same videos, with how far each was watched (progress, 0..1).
    Q_INVOKABLE QVariantList withProgress(const QVariantList &videos) const;

    // A video's streams, when its app finds them itself: streamResolved or
    // streamResolveFailed answers. false: ask yt-dlp (Highlights.resolve).
    Q_INVOKABLE bool resolve(const QVariantMap &video, bool simple = false);
    // Something to listen to (a card with sound): soundReady with a track for
    // the music player, {kind: "track", outside: true, url, title, artist,
    // album, artUrl, live}, or soundFailed.
    Q_INVOKABLE void listen(const QVariantMap &video);
    // An app's own screen: what is "start" (of: the card's id), "key" or
    // "tick"; sceneReady answers with what to draw, or sceneFailed.
    Q_INVOKABLE void screen(const QString &app, const QString &what, const QString &of);
    // Spoken to an app: voiceAnswered with { say, open, play, search }.
    Q_INVOKABLE bool listens(const QString &app) const;
    Q_INVOKABLE void ask(const QString &app, const QString &words);

    // For the web page.
    QVariantMap status() const;
    void webSearch(const QString &app, const QString &text, VideoSource::Reply reply);
    // Searching beside the search page (Finder); the job is for cancelFind.
    QObject *find(const QString &app, const QString &text, VideoSource::Reply reply);
    void cancelFind(const QString &app, QObject *job);
    QVariantMap known(const QString &key) const { return m_known.value(key); }  // handed out before
    bool playOnTv(const QString &key);

signals:
    void appsChanged();
    void changed();
    void searchChanged();
    void searchActiveChanged();
    void searchSubmitted();              // the search key on the phone's keyboard: on to the results
    void channelLoaded(const QString &app, const QString &channelId, const QVariantList &videos, const QString &error);
    void pageLoaded(const QString &app, const QString &videoId, const QVariantMap &page, const QString &error);
    void voiceAnswered(const QString &app, const QVariantMap &answer, const QString &error);
    void playRequested(const QVariantMap &video);
    void streamResolved(const QString &watchUrl, const QVariantMap &streams);
    void settingsChanged(const QString &app);
    void note(const QString &app, const QVariantMap &note);   // {id, text, sub, art, name, icon}
    void sceneReady(const QString &app, const QVariantMap &scene);
    void sceneFailed(const QString &app, const QString &message);
    void soundReady(const QString &key, const QVariantMap &track);
    void soundFailed(const QString &key, const QString &message);
    void streamResolveFailed(const QString &watchUrl, const QString &message);

private:
    QHash<QString, qint64> m_looked;                         // when each app last looked for messages
    QHash<QString, QList<qint64>> m_shown;                   // when its messages were shown, this last hour
    class QTimer *m_watch = nullptr;
    struct Feed { QDateTime at; QVariantList videos; };
    struct Home { QDateTime at; QVariantList rows; bool loading = false, partly = false; QString error; };
    struct Watched { double position = 0, duration = 0; qint64 at = 0; QVariantMap video; };

    VideoSource *source(const QString &app) const;
    void load();
    void save() const;
    void loadFeeds();
    void saveFeeds() const;
    void saveHomes() const;                  // the first pages of the apps from outside
    void refreshChannels(const QString &app, bool force);
    void nextFeed();
    void nextAhead();
    void remember(const QVariantList &videos);
    static QVariantMap clean(const QVariantMap &video);

    QList<VideoSource *> m_sources;
    QStringList m_off;                       // of reely's own
    QStringList m_added;                     // from outside
    QHash<QString, Home> m_homes;
    QStringList m_ahead;                     // still to look at
    QVariantList m_channels;                 // newest followed first
    QVariantList m_later;                    // newest first
    QHash<QString, Watched> m_watched;
    QHash<QString, Feed> m_feeds;            // "<app>:<channel>"
    QHash<QString, QVariantMap> m_known;

    QVariantList m_feedQueue;
    QList<QObject *> m_feedJobs;
    int m_feedFailed = 0, m_feedAsked = 0;
    QString m_error;

    QPointer<QObject> m_searchJob;
    int m_searchGen = 0;
    bool m_searchActive = false;
    bool m_searchOpen = false;
    bool m_searching = false;
    QString m_searchText, m_searchError;
    QVariantList m_results;
};
