#include "HighlightsProvider.h"
#include "HighlightCore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkReply>
#include <QPointer>
#include <QProcess>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

namespace {

constexpr auto kFetchTimeoutMs = 30000;     // a stream lookup
constexpr auto kUpdateTimeoutMs = 120000;
constexpr auto kDownloadTimeoutMs = 120000;
constexpr auto kYtdlpDownload = "https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp";

} // namespace

HighlightsProvider::HighlightsProvider(QObject *parent)
    : QObject(parent)
{
    // A box can boot without network: keep trying the managed copy's
    // download until it lands. Tests shrink the interval.
    m_retryMs = qEnvironmentVariableIntValue("REEL_YTDLP_RETRY_MS");
    if (m_retryMs <= 0)
        m_retryMs = 5 * 60 * 1000;
    connect(&m_retryTimer, &QTimer::timeout, this, [this] {
        if (available()) {
            m_retryTimer.stop();
            return;
        }
        bootstrap();
    });

    resolveProgram();
    scheduleUpdates();

    // Since late 2025 yt-dlp needs a JavaScript runtime for YouTube; Deno is
    // the one it uses by default (deploy/install.sh puts it in place).
    if (qEnvironmentVariableIsEmpty("REEL_YTDLP")
        && QStandardPaths::findExecutable(QStringLiteral("deno")).isEmpty())
        qWarning("reely: no deno found: yt-dlp may not be able to play YouTube videos "
                 "(deploy/install.sh installs it)");
}

void HighlightsProvider::startRetry()
{
    if (available() || m_retryTimer.isActive())
        return;
    m_retryTimer.setInterval(m_retryMs);
    m_retryTimer.start();
}

QString HighlightsProvider::userCopyPath() const
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + QStringLiteral("/yt-dlp");
}

void HighlightsProvider::resolveProgram()
{
    const QByteArray overridePath = qgetenv("REEL_YTDLP");
    if (!overridePath.isEmpty()) {
        // Explicit override (tests, debugging): used exactly as given.
        m_program = QString::fromUtf8(overridePath);
        return;
    }
    const QString user = userCopyPath();
    if (QFileInfo(user).isExecutable()) {
        m_program = user;
        m_updatesManaged = true;
        return;
    }
    m_program = QStandardPaths::findExecutable(QStringLiteral("yt-dlp"));
    if (m_program.isEmpty()) {
        bootstrap(); // downloads the user copy; takes over when done
    } else {
        // A distro/package-manager yt-dlp: fine for playing, but its -U is
        // disabled by design and it may not be writable. The status line
        // nudges towards letting reely own the copy (delete the system one).
        m_status = tr("Using the system yt-dlp; auto-update needs reely's own "
                      "copy (%1)").arg(user);
        qInfo("reely: %s", qPrintable(m_status));
    }
}

void HighlightsProvider::bootstrap()
{
    QUrl url(QString::fromUtf8(qgetenv("REEL_YTDLP_DOWNLOAD")));
    if (url.isEmpty())
        url = QUrl(QString::fromLatin1(kYtdlpDownload));
    qInfo("reely: no yt-dlp found; downloading %s", qPrintable(url.toString()));

    QNetworkRequest request(url);
    request.setTransferTimeout(kDownloadTimeoutMs); // a stalled download fails, then retries
    QNetworkReply *reply = m_nam.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const QVariant httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        const QByteArray data = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
        if (reply->error() != QNetworkReply::NoError
            || (httpStatus.isValid() && httpStatus.toInt() != 200) || !data.startsWith("#!")) {
            // Not yt-dlp (an error, or a captive portal's page): not installed.
            m_status = tr("Couldn't download yt-dlp: %1")
                           .arg(reply->error() != QNetworkReply::NoError ? reply->errorString()
                                                                         : tr("not a program"));
            emit statusChanged(m_status);
            startRetry();
            return;
        }
        const QString path = userCopyPath();
        QDir().mkpath(QFileInfo(path).absolutePath()); // QSaveFile doesn't
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(data) < 0 || !f.commit()) {
            m_status = tr("Couldn't install yt-dlp to %1").arg(path);
            emit statusChanged(m_status);
            startRetry();
            return;
        }
        QFile::setPermissions(path, QFile::permissions(path) | QFile::ExeOwner
                                       | QFile::ExeGroup | QFile::ExeOther);
        m_program = path;
        m_updatesManaged = true;
        qInfo("reely: installed its own yt-dlp at %s (auto-updated every updateMinutes)",
              qPrintable(path));
        emit availabilityChanged();
        m_retryTimer.stop();
        scheduleUpdates();
        checkForUpdate(); // bring a fresh download current right away
    });
}

void HighlightsProvider::scheduleUpdates()
{
    if (m_updateTimer.isActive() || !m_updatesManaged)
        return;
    const int minutes = QSettings().value(QStringLiteral("highlights/updateMinutes"), 15).toInt();
    if (minutes <= 0) {
        qInfo("reely: yt-dlp auto-update is off (highlights/updateMinutes=0)");
        return;
    }
    m_updateTimer.setInterval(minutes * 60 * 1000);
    connect(&m_updateTimer, &QTimer::timeout, this, &HighlightsProvider::checkForUpdate);
    m_updateTimer.start();
    // The first check waits one interval: no GitHub hammering on startup.
}

void HighlightsProvider::checkForUpdate()
{
    if (!m_updatesManaged || m_updateRunning || m_program.isEmpty())
        return;
    m_updateRunning = true;
    auto *p = new QProcess(this);
    p->setProgram(m_program);
    p->setArguments({QStringLiteral("-U")});
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return; // finished() follows and cleans up
        m_updateRunning = false;
        qWarning("reely: couldn't run yt-dlp -U: %s", qPrintable(p->errorString()));
        p->deleteLater();
    });
    const QPointer<QProcess> guard(p);
    QTimer::singleShot(kUpdateTimeoutMs, this, [guard] {
        if (guard && guard->state() != QProcess::NotRunning)
            guard->kill(); // a hung update must not block the next one
    });
    connect(p, &QProcess::finished, this, [this, p](int exitCode, QProcess::ExitStatus) {
        m_updateRunning = false;
        const QString out = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
        if (exitCode == 0) {
            if (!out.startsWith(QLatin1String("yt-dlp is up to date")))
                qInfo("reely: %s", qPrintable(out.section(QLatin1Char('\n'), 0, 0)));
        } else {
            qWarning("reely: yt-dlp update failed: %s",
                     qPrintable(QString::fromUtf8(p->readAllStandardError()).trimmed()));
        }
        p->deleteLater();
    });
    p->start();
}

void HighlightsProvider::cancelResolve()
{
    if (!m_resolve)
        return;
    QProcess *old = m_resolve;
    m_resolve = nullptr;
    old->setProperty("reelyHandled", true); // its handlers stay quiet
    if (old->state() != QProcess::NotRunning)
        old->kill();
    old->deleteLater();
}

void HighlightsProvider::resolve(const QString &watchUrl, bool simple)
{
    // A new choice replaces one still being looked up: only the latest plays.
    cancelResolve();
    if (watchUrl.isEmpty()) {
        emit streamResolveFailed(watchUrl, tr("This video can't be found."));
        return;
    }
    if (!available()) {
        emit streamResolveFailed(watchUrl, tr("yt-dlp isn't ready yet."));
        return;
    }
    auto *p = new QProcess(this);
    m_resolve = p;
    p->setProgram(m_program);
    // YouTube serves video and audio as separate streams; ask for the best
    // <=1080p video plus best audio, H.264 first (every box decodes it in
    // hardware; AV1 often isn't), or a single combined stream as fallback.
    // The second try (simple) asks for one stream with sound in it.
    // --dump-json rather than --get-url: the headers YouTube expects come
    // with the URLs. "--" so the address can't be read as an option.
    p->setArguments({QStringLiteral("--no-warnings"), QStringLiteral("-f"),
                     simple ? QStringLiteral("b[vcodec^=avc1]/b")
                            : QStringLiteral("bv*[height<=1080][vcodec^=avc1]+ba/bv*[height<=1080]+ba/b"),
                     QStringLiteral("--dump-json"), QStringLiteral("--no-playlist"),
                     QStringLiteral("--"), watchUrl});
    connect(p, &QProcess::finished, this, [this, p, watchUrl](int exitCode, QProcess::ExitStatus status) {
        if (p->property("reelyHandled").toBool())
            return;
        p->setProperty("reelyHandled", true);
        if (m_resolve == p)
            m_resolve = nullptr;
        const QString out = QString::fromUtf8(p->readAllStandardOutput());
        if (status != QProcess::NormalExit || exitCode != 0) {
            const QString err = QString::fromUtf8(p->readAllStandardError()).trimmed();
            emit streamResolveFailed(watchUrl, !err.isEmpty() ? err
                                     : status != QProcess::NormalExit ? tr("YouTube took too long to answer.")
                                                                      : tr("Couldn't resolve the video."));
        } else {
            const QVariantMap streams = Highlights::parseStreams(out.toUtf8());
            if (streams.isEmpty()) {
                emit streamResolveFailed(watchUrl, tr("No stream URLs came back."));
            } else {
                qInfo("reely: yt-dlp returned %s (%d header(s))",
                      streams.value("audioUrl").toString().isEmpty() ? "one stream" : "video and audio",
                      int(streams.value("headers").toString().count(QLatin1Char('\n')))
                          + (streams.value("headers").toString().isEmpty() ? 0 : 1));
                emit streamResolved(watchUrl, streams);
            }
        }
        p->deleteLater();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p, watchUrl](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart || p->property("reelyHandled").toBool())
            return; // a crash or our kill: finished() reports it
        p->setProperty("reelyHandled", true);
        if (m_resolve == p)
            m_resolve = nullptr;
        emit streamResolveFailed(watchUrl, tr("Couldn't run yt-dlp."));
        p->deleteLater();
    });
    const QPointer<QProcess> guard(p);
    QTimer::singleShot(kFetchTimeoutMs, this, [guard] {
        if (guard && guard->state() == QProcess::Running)
            guard->kill(); // finished() then reports the failure
    });
    p->start();
}
