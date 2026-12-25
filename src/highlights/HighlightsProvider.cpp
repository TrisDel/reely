#include "HighlightsProvider.h"

#include <QDir>
#include <QSet>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QPointer>
#include <QProcess>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>

namespace {

constexpr auto kCacheMinutes = 15;
constexpr auto kFetchTimeoutMs = 30000;     // a stream lookup
constexpr auto kListTimeoutMs = 90000;      // a channel listing (150 entries, slower on a Pi)
constexpr auto kUpdateTimeoutMs = 120000;
constexpr auto kDownloadTimeoutMs = 120000;
// Enough to cover the window on a busy channel (@MLB posts dozens a day in
// the postseason); a flat listing of this many is still a few seconds.
constexpr auto kPlaylistLimit = "150";
// A refresh with a list already kept: the newest few are enough to see
// what's new (a channel posts a handful per evening).
constexpr auto kQuickLimit = "30";
constexpr auto kKeptExtraDays = 2;        // kept a little past the window shown
constexpr auto kSeenMax = 400;

constexpr auto kNbaUrl = "https://www.youtube.com/@TheGametimeHighlights/videos";
constexpr auto kMlbUrl = "https://www.youtube.com/@MLB/videos";
constexpr auto kYtdlpDownload = "https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp";

// The GameTime channel covers every sport, so the NBA feed needs a filter:
// whole words, case-insensitive, and in "A vs B" both sides must match
// (Highlights::matchesKeywords). Tune via highlights/nbaKeywords. No
// "Wolves": the Timberwolves are always written out, and Wolverhampton
// would let "Spurs vs Wolves" (football) through.
const QStringList kNbaKeywords = {
    "NBA", "Lakers", "Celtics", "Warriors", "Bucks", "76ers", "Sixers", "Knicks",
    "Nets", "Heat", "Bulls", "Spurs", "Mavericks", "Mavs", "Rockets", "Clippers",
    "Suns", "Nuggets", "Thunder", "Blazers", "Trail Blazers", "Jazz", "Kings",
    "Pacers", "Cavaliers", "Cavs", "Pistons", "Hawks", "Hornets", "Magic",
    "Wizards", "Raptors", "Grizzlies", "Pelicans", "Timberwolves",
};

// Settings can come from the web page: only web addresses count as a
// channel, so nothing in them can turn into a yt-dlp option.
bool isWebUrl(const QString &url)
{
    return url.startsWith(QLatin1String("https://"), Qt::CaseInsensitive)
        || url.startsWith(QLatin1String("http://"), Qt::CaseInsensitive);
}

// "a, b, c" in reely.conf: QSettings reads an unquoted list as a string
// list, a quoted one as one string. Either way: the trimmed items.
QStringList listSetting(const QVariant &v)
{
    QStringList items = v.typeId() == QMetaType::QStringList
        ? v.toStringList() : v.toString().split(QLatin1Char(','));
    for (QString &item : items)
        item = item.trimmed();
    items.removeAll(QString());
    return items;
}

} // namespace

HighlightsProvider::HighlightsProvider(QObject *parent)
    : QObject(parent)
    , m_nba(new HighlightListModel(this))
    , m_mlb(new HighlightListModel(this))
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
    loadConfig();
    // What was listed last time, straight away: no waiting for YouTube.
    for (Feed &f : m_feeds) {
        if (f.url.isEmpty())
            continue;
        loadCache(f);
        if (!f.kept.isEmpty())
            show(f);
    }
    scheduleUpdates();

    // Since late 2025 yt-dlp needs a JavaScript runtime for YouTube; Deno is
    // the one it uses by default (deploy/install.sh puts it in place).
    if (qEnvironmentVariableIsEmpty("REEL_YTDLP")
        && QStandardPaths::findExecutable(QStringLiteral("deno")).isEmpty())
        qWarning("reely: no deno found: yt-dlp may not be able to play YouTube highlights "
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
        refresh();        // ...and fill the apps without waiting for a revisit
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
        emit streamResolveFailed(watchUrl, tr("This video has no address."));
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

bool HighlightsProvider::nbaEnabled() const
{
    for (const Feed &f : m_feeds)
        if (f.key == QLatin1String("nba"))
            return !f.url.isEmpty();
    return false;
}

bool HighlightsProvider::mlbEnabled() const
{
    for (const Feed &f : m_feeds)
        if (f.key == QLatin1String("mlb"))
            return !f.url.isEmpty();
    return false;
}

void HighlightsProvider::loadConfig()
{
    QSettings s;
    m_days = s.value(QStringLiteral("highlights/days"), 3).toInt();
    // Shorts are at most 3 minutes; a real game recap never is. Entries
    // without a known duration are kept (better a clip than a lost game).
    m_minDurationSec = s.value(QStringLiteral("highlights/minDurationSec"), 180).toInt();

    auto feed = [this, &s](const QString &key, HighlightListModel *model, const QString &urlDefault,
                           const QStringList &keywordsDefault) {
        Feed f;
        f.key = key;
        f.model = model;
        f.url = s.value(QStringLiteral("highlights/") + key + QStringLiteral("Url"), urlDefault)
                    .toString().trimmed();
        if (!f.url.isEmpty() && !isWebUrl(f.url)) {
            qWarning("reely: highlights/%sUrl isn't a web address; that app is off", qPrintable(key));
            f.url.clear();
        }
        const QString kwKey = QStringLiteral("highlights/") + key + QStringLiteral("Keywords");
        f.keywords = s.contains(kwKey) ? listSetting(s.value(kwKey)) : keywordsDefault;
        // The channels post interviews, top plays, studio shows and
        // headlines ("Celtics take 3-1 series lead") next to their recaps;
        // only matchup-shaped titles are recaps. Set
        // highlights/<key>RequireMatchup=false in reely.conf to disable.
        f.requireMatchup = s.value(QStringLiteral("highlights/") + key
                                       + QStringLiteral("RequireMatchup"), true).toBool();
        m_feeds << f;
    };
    // The MLB channel is all-MLB, so its keyword list is empty (accept all).
    feed(QStringLiteral("nba"), m_nba, QString::fromLatin1(kNbaUrl), kNbaKeywords);
    feed(QStringLiteral("mlb"), m_mlb, QString::fromLatin1(kMlbUrl), {});
}

void HighlightsProvider::setFeedOn(const QString &key, bool on)
{
    m_off.removeAll(key);
    if (!on)
        m_off.append(key);
}

void HighlightsProvider::forget(const QString &key)
{
    for (Feed &f : m_feeds) {
        if (f.key != key)
            continue;
        f.kept.clear();
        f.seen.clear();
        f.fetchedAt = {};
        f.failed = false;
        f.model->setEntries({});
        QFile::remove(cachePath(f));
    }
}

void HighlightsProvider::refresh(bool force)
{
    if (!available() || m_pending > 0)
        return;
    const QDateTime now = QDateTime::currentDateTime();
    int started = 0;
    for (int i = 0; i < m_feeds.size(); ++i) {
        Feed &f = m_feeds[i];
        if (f.url.isEmpty()) {
            f.model->setEntries({});
            f.model->setLoading(false);
            continue;
        }
        if (m_off.contains(f.key))
            continue;
        if (!force && !f.failed && f.fetchedAt.isValid() && f.fetchedAt.secsTo(now) < kCacheMinutes * 60)
            continue;   // asked a moment ago (also before a restart)
        // "Loading" only with nothing to show; otherwise the list stays put
        // and changes once the new videos are in.
        if (f.model->rowCount() == 0)
            f.model->setLoading(true);
        // The short listing only reaches back so far: with nothing kept, or
        // a list older than the window, ask for the whole lot.
        const bool quick = !f.kept.isEmpty() && f.fetchedAt.isValid()
                           && f.fetchedAt.daysTo(now) <= m_days;
        runFeed(i, quick);
        ++started;
    }
    m_pending = started;
}

void HighlightsProvider::runFeed(int index, bool quick)
{
    Feed &f = m_feeds[index];
    f.quick = quick;
    auto *p = new QProcess(this);
    p->setProgram(m_program);
    // --flat-playlist: one line per video, no slow per-video extraction.
    // youtubetab:approximate_date: flat listings carry no exact dates, this
    // adds approximate ones (good enough for a 3-day window).
    p->setArguments({QStringLiteral("--flat-playlist"), QStringLiteral("--skip-download"),
                     QStringLiteral("--no-warnings"), QStringLiteral("--dump-json"),
                     QStringLiteral("--extractor-args"), QStringLiteral("youtubetab:approximate_date"),
                     QStringLiteral("--playlist-end"),
                     QString::fromLatin1(quick ? kQuickLimit : kPlaylistLimit),
                     QStringLiteral("--"), f.url});

    connect(p, &QProcess::finished, this, [this, p, index](int exitCode, QProcess::ExitStatus status) {
        if (p->property("reelyHandled").toBool())
            return;
        QString err;
        if (status != QProcess::NormalExit)
            err = tr("yt-dlp took too long for %1.").arg(m_feeds.at(index).key);
        else if (exitCode != 0)
            err = QString::fromUtf8(p->readAllStandardError()).trimmed();
        if (exitCode != 0 && err.isEmpty())
            err = tr("yt-dlp failed for %1.").arg(m_feeds.at(index).key);
        feedFinished(index, QString::fromUtf8(p->readAllStandardOutput()), err);
        p->deleteLater();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p, index](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return; // a crash or the timeout's kill: finished() reports it
        p->setProperty("reelyHandled", true);
        feedFinished(index, {}, tr("Couldn't run yt-dlp for %1.").arg(m_feeds.at(index).key));
        p->deleteLater();
    });

    const QPointer<QProcess> guard(p);
    QTimer::singleShot(kListTimeoutMs, this, [guard] {
        if (guard && guard->state() == QProcess::Running)
            guard->kill(); // the finished handler reports the (empty) result
    });
    p->start();
}

// ---------------------------------------------------------------------------
// The lists kept on disk

QString HighlightsProvider::cachePath(const Feed &f) const
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
        + QStringLiteral("/reely/highlights-") + f.key + QStringLiteral(".json");
}

void HighlightsProvider::loadCache(Feed &f)
{
    QFile file(cachePath(f));
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject o = QJsonDocument::fromJson(file.readAll()).object();
    if (o.value("url").toString() != f.url)
        return;   // another channel now: start over
    f.fetchedAt = QDateTime::fromString(o.value("fetchedAt").toString(), Qt::ISODate);
    for (const QJsonValue &v : o.value("seen").toArray())
        f.seen << v.toString();
    for (const QJsonValue &v : o.value("videos").toArray()) {
        const QJsonObject e = v.toObject();
        Highlights::Entry x;
        x.videoId = e.value("id").toString();
        x.rawTitle = e.value("rawTitle").toString();
        x.title = Highlights::cleanTitle(x.rawTitle);
        x.date = QDate::fromString(e.value("date").toString(), Qt::ISODate);
        x.watchUrl = e.value("url").toString();
        x.durationSec = e.value("duration").toInt();
        if (!x.videoId.isEmpty() && !x.title.isEmpty() && x.date.isValid() && x.watchUrl.startsWith("https://"))
            f.kept << x;
    }
}

void HighlightsProvider::saveCache(const Feed &f) const
{
    QJsonArray videos;
    for (const Highlights::Entry &e : f.kept)
        videos.append(QJsonObject{{"id", e.videoId}, {"rawTitle", e.rawTitle},
                                  {"date", e.date.toString(Qt::ISODate)}, {"url", e.watchUrl},
                                  {"duration", e.durationSec}});
    const QJsonObject o{{"url", f.url}, {"fetchedAt", f.fetchedAt.toString(Qt::ISODate)},
                        {"seen", QJsonArray::fromStringList(f.seen)}, {"videos", videos}};
    QDir().mkpath(QFileInfo(cachePath(f)).absolutePath());
    QSaveFile file(cachePath(f));
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
        file.commit();
    }
}

void HighlightsProvider::show(Feed &f)
{
    // "Today" on the same clock as the games' dates: the US game day.
    const QDate today = Highlights::gameDay(QDateTime::currentSecsSinceEpoch());
    const QDate local = QDate::currentDate();
    const QDate utc = QDateTime::currentDateTimeUtc().date();
    const QDate latest = local > utc ? local : utc;
    QList<Highlights::Entry> entries;
    for (const Highlights::Entry &e : std::as_const(f.kept))
        if (Highlights::isRecent(e.date, m_days, today, latest)
            && Highlights::matchesKeywords(e.rawTitle, f.keywords)
            && (!f.requireMatchup || Highlights::isMatchup(e.title))
            && !Highlights::isShorts(e.watchUrl)
            && (m_minDurationSec <= 0 || e.durationSec <= 0 || e.durationSec >= m_minDurationSec))
            entries << e;
    entries = Highlights::finalize(entries);
    // The same games as on screen: no reset (the focus stays where it is).
    if (f.model->rowCount() == entries.size()) {
        bool same = true;
        for (int i = 0; i < entries.size() && same; ++i)
            same = f.model->index(i).data(HighlightListModel::VideoIdRole).toString() == entries.at(i).videoId
                && f.model->index(i).data(HighlightListModel::TitleRole).toString() == entries.at(i).title;
        if (same)
            return;
    }
    f.model->setEntries(entries);
}

void HighlightsProvider::feedFinished(int index, const QString &output, const QString &error)
{
    Feed &f = m_feeds[index];
    if (m_off.contains(f.key)) {
        // Taken off the home screen while it was looking: nothing is kept.
    } else if (error.isEmpty()) {
        QList<Highlights::Entry> fetched;
        QStringList ids;
        for (const QString &line : output.split('\n')) {
            const QString id = QJsonDocument::fromJson(line.toUtf8()).object().value("id").toString();
            if (!id.isEmpty())
                ids << id;
            if (const auto e = Highlights::parseEntry(line))
                fetched << *e;
        }
        // The newest few don't reach anything seen before: more is new
        // than they cover. Ask for the whole listing instead.
        const bool reached = std::any_of(ids.cbegin(), ids.cend(),
                                         [&f](const QString &id) { return f.seen.contains(id); });
        if (f.quick && !reached && !ids.isEmpty()) {
            qInfo("reely: highlights %s: many new videos, listing them all", qPrintable(f.key));
            runFeed(index, false);
            return;   // still pending
        }
        // New and known together (a newer listing wins for the same video),
        // without what's older than the window and a little margin.
        QList<Highlights::Entry> merged = fetched;
        QSet<QString> have;
        for (const Highlights::Entry &e : std::as_const(fetched))
            have.insert(e.videoId);
        const QDate oldest = QDate::currentDate().addDays(-(m_days + kKeptExtraDays));
        if (f.quick)
            for (const Highlights::Entry &e : std::as_const(f.kept))
                if (!have.contains(e.videoId))
                    merged << e;
        f.kept.clear();
        for (const Highlights::Entry &e : std::as_const(merged))
            if (e.date >= oldest)
                f.kept << e;
        QStringList seen = ids;
        if (f.quick)
            for (const QString &id : std::as_const(f.seen))
                if (seen.size() < kSeenMax && !seen.contains(id))
                    seen << id;
        f.seen = seen;
        f.fetchedAt = QDateTime::currentDateTime();
        f.failed = false;
        saveCache(f);
        show(f);
    } else {
        // Keep what was listed before (offline for a moment, a yt-dlp
        // hiccup) and try again on the next visit instead of caching nothing.
        m_status = error;
        m_statusIsFeedError = true;
        emit statusChanged(m_status);
        qWarning("reely: highlights %s: %s", qPrintable(f.key), qPrintable(error));
        f.failed = true;
        m_refreshFailed = true;
    }
    f.model->setLoading(false);
    if (--m_pending == 0) {
        if (!m_refreshFailed && m_statusIsFeedError) { // the trouble is over
            m_status.clear();
            m_statusIsFeedError = false;
            emit statusChanged(m_status);
        }
        m_refreshFailed = false;
    }
}
