#pragma once

#include <QDateTime>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "HighlightListModel.h"

// The NBA/MLB highlights apps: the latest videos of the last few days from
// configured YouTube channels, listed with `yt-dlp --flat-playlist` and shown
// without scores. One instance, exposed to QML as the singleton `Highlights`.
//
// The channel URLs live in reely.conf, not in code:
//   [highlights]
//   nbaUrl=https://www.youtube.com/@TheGametimeHighlights/videos
//   mlbUrl=https://www.youtube.com/@MLB/videos
//   days=3
//   minDurationSec=180        (0 = keep clips of any length)
//   nbaKeywords=Lakers, Celtics, ...   (whole words; in "A vs B" both sides
//                                       must match; empty = no filter; the
//                                       MLB channel needs none, it's all MLB)
//   nbaRequireMatchup=true             (only "A vs B" titles; same for mlb)
//   updateMinutes=15                   (0 = never)
//
// Without network at startup, the managed copy's download retries every few
// minutes until it succeeds (REEL_YTDLP_RETRY_MS overrides the interval in
// tests), and the listings then refresh on their own.
//
// Which yt-dlp is used, and who keeps it current:
//   1. REEL_YTDLP environment variable — explicit override, never updated.
//   2. reely's own copy in ~/.local/share/reely/yt-dlp — auto-updated (this
//      is what "check every 15 minutes" runs against).
//   3. A system yt-dlp found on PATH — used read-only; when it's the only
//      one, statusText hints that auto-update needs the reely-owned copy.
// When none exists, the copy is downloaded once (REEL_YTDLP_DOWNLOAD
// overrides the URL in tests).
class HighlightsProvider : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Highlights)
    QML_SINGLETON

    Q_PROPERTY(HighlightListModel *nba READ nba CONSTANT)
    Q_PROPERTY(HighlightListModel *mlb READ mlb CONSTANT)
    Q_PROPERTY(bool available READ available NOTIFY availabilityChanged)
    Q_PROPERTY(bool updatesManaged READ updatesManaged CONSTANT)
    Q_PROPERTY(bool nbaEnabled READ nbaEnabled CONSTANT)
    Q_PROPERTY(bool mlbEnabled READ mlbEnabled CONSTANT)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)

public:
    explicit HighlightsProvider(QObject *parent = nullptr);

    HighlightListModel *nba() const { return m_nba; }
    HighlightListModel *mlb() const { return m_mlb; }
    bool available() const { return !m_program.isEmpty(); }
    QString program() const { return m_program; }   // yt-dlp ("" until there is one)
    bool updatesManaged() const { return m_updatesManaged; }
    bool nbaEnabled() const;
    bool mlbEnabled() const;
    QString statusText() const { return m_status; }

    // The lists are kept on disk (~/.cache/reely/highlights-<feed>.json)
    // and shown at once when reely starts. A refresh, at most every 15
    // minutes per feed (force=true: now), asks YouTube only for the newest
    // few videos and adds what's new; the whole listing only when there's
    // nothing kept yet or the newest few don't reach what is.
    Q_INVOKABLE void refresh(bool force = false);
    // Its app is off the home screen ("nba", "mlb"): not asked for any more.
    void setFeedOn(const QString &key, bool on);
    // Removed completely: its list goes, here and on disk.
    void forget(const QString &key);
    // Runs `yt-dlp -U` on the reely-owned copy. Called on a timer (every
    // updateMinutes) and once after a fresh bootstrap; harmless no-op when
    // updates aren't managed here.
    Q_INVOKABLE void checkForUpdate();
    // Turns a watch page into direct stream URLs via `yt-dlp --dump-json`;
    // answers with streamResolved({url, audioUrl, headers}) - audioUrl empty
    // when the chosen format already carries audio (YouTube serves them
    // apart), headers what to send with them (see Highlights::parseStreams).
    // simple: one stream with sound in it, for a second try when the first
    // didn't open. A new call replaces one still running; failures always
    // answer with streamResolveFailed, so the player never waits for nothing.
    Q_INVOKABLE void resolve(const QString &watchUrl, bool simple = false);
    // The viewer went back before the video opened: stop looking it up.
    Q_INVOKABLE void cancelResolve();

signals:
    void availabilityChanged();
    void statusChanged(const QString &message);
    void streamResolved(const QString &watchUrl, const QVariantMap &streams);
    void streamResolveFailed(const QString &watchUrl, const QString &message);

private:
    struct Feed {
        QString key;                    // "nba" / "mlb": settings key prefix
        QString url;                    // empty: app hidden
        QStringList keywords;           // empty: everything on the channel qualifies
        bool requireMatchup = false;    // only "Team A vs Team B" titles (game recaps)
        HighlightListModel *model = nullptr;
        // Kept on disk: every video listed lately, before this feed's
        // filters (so a changed filter needs no new listing), the ids seen
        // in recent listings (to tell whether a short listing reached
        // them), and when the channel was last asked.
        QList<Highlights::Entry> kept;
        QStringList seen;
        QDateTime fetchedAt;
        bool quick = false;             // the listing running now is the short one
        bool failed = false;            // the last try failed: the next visit tries again
    };

    QString userCopyPath() const;
    void resolveProgram();
    void bootstrap();
    void scheduleUpdates();
    void loadConfig();
    void runFeed(int index, bool quick);
    QString cachePath(const Feed &f) const;
    void loadCache(Feed &f);
    void saveCache(const Feed &f) const;
    void show(Feed &f);
    void feedFinished(int index, const QString &output, const QString &error);

    QNetworkAccessManager m_nam;
    QString m_program;
    bool m_updatesManaged = false;
    QList<Feed> m_feeds;
    QStringList m_off;
    int m_days = 3;
    int m_minDurationSec = 180;   // shorts/vertical clips: real recaps are longer
    int m_pending = 0; // feeds still being fetched
    QString m_status;
    HighlightListModel *m_nba = nullptr;
    HighlightListModel *m_mlb = nullptr;
    void startRetry();
    QTimer m_updateTimer;
    QTimer m_retryTimer;
    int m_retryMs = 5 * 60 * 1000;   // bootstrap retry cadence
    bool m_updateRunning = false;
    bool m_refreshFailed = false;
    bool m_statusIsFeedError = false; // m_status says why a listing failed      // a feed failed in this round: don't cache it
    QPointer<QProcess> m_resolve;     // the stream lookup running now
};
