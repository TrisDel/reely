#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// reely's own yt-dlp: where it is, keeping it up to date, and finding the
// streams of a YouTube video. One instance, in QML the singleton `Highlights`
// (it once listed the NBA and MLB games too; those apps are in the store now).
//
//   [highlights]
//   updateMinutes=15                   (0 = never)
//
// Without network at startup, the managed copy's download retries every few
// minutes until it succeeds (REEL_YTDLP_RETRY_MS overrides the interval in
// tests).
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

    Q_PROPERTY(bool available READ available NOTIFY availabilityChanged)
    Q_PROPERTY(bool updatesManaged READ updatesManaged CONSTANT)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)

public:
    explicit HighlightsProvider(QObject *parent = nullptr);

    bool available() const { return !m_program.isEmpty(); }
    QString program() const { return m_program; }   // yt-dlp ("" until there is one)
    bool updatesManaged() const { return m_updatesManaged; }
    QString statusText() const { return m_status; }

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
    QString userCopyPath() const;
    void resolveProgram();
    void bootstrap();
    void scheduleUpdates();

    QNetworkAccessManager m_nam;
    QString m_program;
    bool m_updatesManaged = false;
    QString m_status;
    void startRetry();
    QTimer m_updateTimer;
    QTimer m_retryTimer;
    int m_retryMs = 5 * 60 * 1000;   // bootstrap retry cadence
    bool m_updateRunning = false;
    QPointer<QProcess> m_resolve;     // the stream lookup running now
};
