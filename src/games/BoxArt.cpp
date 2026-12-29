#include "BoxArt.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>
#include <array>

#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace {

QString baseUrl()
{
    const QByteArray u = qgetenv("REEL_BOXART_URL");
    return u.isEmpty() ? QStringLiteral("https://thumbnails.libretro.com") : QString::fromUtf8(u);
}

// The same project on GitHub, for when that server is away ("": none).
QString githubUrl(const QString &rest, bool api)
{
    const QByteArray u = qgetenv("REEL_BOXART_GITHUB");
    if (!u.isEmpty())
        return QString::fromUtf8(u) + rest;
    if (qEnvironmentVariableIsSet("REEL_BOXART_URL"))
        return {};
    return (api ? QStringLiteral("https://api.github.com") : QStringLiteral("https://raw.githubusercontent.com")) + rest;
}

QString repoOf(const QString &folder)
{
    return QStringLiteral("libretro-thumbnails/") + QString(folder).replace(QLatin1Char(' '), QLatin1Char('_'));
}

QString databaseUrl(const QString &folder)
{
    const QByteArray u = qgetenv("REEL_GAMEDB_URL");
    const QString base = !u.isEmpty() ? QString::fromUtf8(u)
                       : qEnvironmentVariableIsSet("REEL_BOXART_URL") ? baseUrl() + QStringLiteral("/db")
                       : QStringLiteral("https://raw.githubusercontent.com/libretro/libretro-database/master/metadat/no-intro");
    return base + QLatin1Char('/') + QString::fromUtf8(QUrl::toPercentEncoding(folder)) + QStringLiteral(".dat");
}

QString indexDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/reely/boxart-index");
}

// The thumbnails' own rule: these characters become "_" in file names.
QString fileSafe(QString name)
{
    static const QRegularExpression bad(QStringLiteral("[&*/:`<>?\\\\|\"]"));
    return name.replace(bad, QStringLiteral("_"));
}

constexpr qint64 kIndexDays = 7;
constexpr qint64 kDatabaseDays = 30;
constexpr qint64 kRetryDays = 14;
// In a .none file: which version of the looking up found nothing. Another
// one (or an older reely's empty file) is looked up again.
constexpr char kLooked[] = "2", kLookedByNameOnly[] = "2 by name";
constexpr int kMaxPicture = 4 * 1024 * 1024;

QString regionOf(const QString &name)
{
    const QString tags = name.mid(name.indexOf(QLatin1Char('(')));     // not Super Mario World's
    for (const char *r : {"USA", "World", "Europe", "Japan"})
        if (name.contains(QLatin1Char('(')) && tags.contains(QLatin1String(r)))
            return QString::fromLatin1(r);
    return {};
}

// Looked for, found nothing, and too soon to look again.
bool lookedLately(const QString &noneFile)
{
    QFile f(noneFile);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QByteArray how = f.readAll();
    const qint64 days = QFileInfo(noneFile).lastModified().daysTo(QDateTime::currentDateTime());
    return (how == kLooked && days < kRetryDays) || (how == kLookedByNameOnly && days < 1);
}

// The words of a name that say which game it is: small letters without
// accents, no brackets, articles, "and" or "version", and II as 2.
QStringList gameWords(QString s)
{
    static const QRegularExpression ext(QStringLiteral("\\.(nes|fds|sfc|smc|gb|gbc|gba|md|bin|gen|smd|png)$"),
                                        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression brackets(QStringLiteral("\\([^)]*\\)|\\[[^\\]]*\\]"));
    static const QRegularExpression number(QStringLiteral("^\\d{3,4}\\s*-\\s*"));      // "0001 - Name"
    static const QRegularExpression release(QStringLiteral("^v\\d+$"));
    static const QSet<QString> small{QStringLiteral("the"), QStringLiteral("a"), QStringLiteral("an"),
                                     QStringLiteral("and"), QStringLiteral("version")};
    static const QHash<QString, QString> roman{{"ii", "2"}, {"iii", "3"}, {"iv", "4"}, {"v", "5"}, {"vi", "6"},
                                               {"vii", "7"}, {"viii", "8"}, {"ix", "9"}};
    s.remove(ext).remove(brackets).remove(number);
    QString flat;
    const QString apart = s.normalized(QString::NormalizationForm_KD);
    for (const QChar c : apart) {
        if (c == QLatin1Char('\'') || c == QChar(0x2019) || c.category() == QChar::Mark_NonSpacing)
            continue;                                // Link's = Links, é = e
        flat += c.unicode() < 128 && c.isLetterOrNumber() ? c.toLower() : QLatin1Char(' ');
    }
    QStringList out;
    for (const QString &w : flat.split(QLatin1Char(' '), Qt::SkipEmptyParts))
        if (!small.contains(w) && !release.match(w).hasMatch())
            out << roman.value(w, w);
    return out;
}

bool isNumber(const QString &w)
{
    bool ok = false;
    w.toInt(&ok);
    return ok;
}

// How well a picture's name fits what's wanted: 0 not at all, 1000 the same.
int fit(const QStringList &want, const QString &wantJoined, const QStringList &have, const QString &haveJoined)
{
    if (want == have)
        return 1000;
    if (wantJoined == haveJoined)
        return 950;                                  // Fire Red, FireRed
    // Everything wanted is there, in order, with more around it.
    int at = 0, extra = 0;
    for (int i = 0; i < have.size(); ++i) {
        if (at < want.size() && have.at(i) == want.at(at)) {
            ++at;
            continue;
        }
        // Another number is another game: Mega Man isn't Mega Man 2, or X.
        if ((isNumber(have.at(i)) || have.at(i) == QLatin1String("x")) && (at < want.size() || (i > 0 && have.at(i - 1) == want.last() && !isNumber(want.last()))))
            return 0;
        ++extra;
    }
    if (at == want.size()) {
        if (want.size() == 1) {                      // one word says little; "Zelda" will do
            for (const QString &w : have)
                if (w != want.first() && w != QLatin1String("legend") && w != QLatin1String("of"))
                    return 0;
        }
        return extra <= 6 ? 800 - 40 * extra : 0;
    }
    if (wantJoined.size() >= 8 && haveJoined.startsWith(wantJoined) && !haveJoined.at(wantJoined.size()).isDigit())
        return qMax(0, 700 - 10 * int(haveJoined.size() - wantJoined.size()));
    return 0;
}

quint32 crc32(const QByteArray &data, qsizetype from)
{
    static const auto table = [] {
        std::array<quint32, 256> t{};
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k)
                c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    quint32 c = 0xFFFFFFFFu;
    for (qsizetype i = from; i < data.size(); ++i)
        c = table[(c ^ quint8(data.at(i))) & 0xFF] ^ (c >> 8);
    return ~c;
}

} // namespace

BoxArt::BoxArt(QObject *parent)
    : QObject(parent), m_nam(new QNetworkAccessManager(this))
{
    m_nam->setTransferTimeout(30000);
    m_worker.setMaxThreadCount(1);
}

BoxArt::~BoxArt()
{
    m_worker.waitForDone();
}

void BoxArt::work(std::function<void()> heavy, std::function<void()> then)
{
    m_worker.start([this, heavy = std::move(heavy), then = std::move(then)] {
        // Whatever else wants the processor goes first.
        static thread_local const int nice = ::setpriority(PRIO_PROCESS, id_t(::syscall(SYS_gettid)), 19);
        Q_UNUSED(nice)
        heavy();
        QMetaObject::invokeMethod(this, then, Qt::QueuedConnection);
    });
}

void BoxArt::setPaused(bool paused)
{
    if (m_paused == paused)
        return;
    m_paused = paused;
    if (!paused)
        QMetaObject::invokeMethod(this, &BoxArt::next, Qt::QueuedConnection);
}

QString BoxArt::dir()
{
    const QByteArray d = qgetenv("REEL_BOXART_DIR");
    if (!d.isEmpty())
        return QString::fromUtf8(d);
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/reely/boxart");
}

QString BoxArt::pathFor(const QString &system, const QString &romFile)
{
    return dir() + QLatin1Char('/') + system + QLatin1Char('/') + romFile + QStringLiteral(".png");
}

QString BoxArt::state(const QString &system, const QString &romFile)
{
    const QString png = pathFor(system, romFile);
    if (QFile::exists(png))
        return QStringLiteral("found");
    if (QFile::exists(png.chopped(4) + QStringLiteral(".keep")) || lookedLately(png.chopped(4) + QStringLiteral(".none")))
        return QStringLiteral("none");
    return QStringLiteral("pending");
}

QString BoxArt::snapPathFor(const QString &system, const QString &romFile)
{
    return dir() + QLatin1Char('/') + system + QLatin1Char('/') + romFile + QStringLiteral(".snap.png");
}

QString BoxArt::snapOf(const QString &system, const QString &romFile)
{
    const QFileInfo png(snapPathFor(system, romFile));
    return png.exists() ? QUrl::fromLocalFile(png.filePath()).toString() + QStringLiteral("?v=")
                              + QString::number(png.lastModified().toSecsSinceEpoch())
                        : QString();
}

void BoxArt::wantSnap(const QString &system, const QString &romFile, const QString &path, const QString &pictureName)
{
    if (folders(system, romFile).isEmpty())
        return;
    const QString png = snapPathFor(system, romFile);
    const QFileInfo none(png.chopped(9) + QStringLiteral(".nosnap"));
    if (QFile::exists(png) || (none.exists() && none.lastModified().daysTo(QDateTime::currentDateTime()) < kRetryDays))
        return;
    const QString key = QStringLiteral("snap:") + system + QLatin1Char('/') + romFile;
    if (m_queued.contains(key)
        || (m_failed.contains(key) && m_failed.value(key).secsTo(QDateTime::currentDateTimeUtc()) < 3600))
        return;
    m_queued.insert(key);
    Job job{system, romFile, pictureName, path};
    job.snap = true;
    m_snaps.append(job);
    if (!m_busy)
        QMetaObject::invokeMethod(this, &BoxArt::next, Qt::QueuedConnection);
}

QStringList BoxArt::folders(const QString &system, const QString &romFile)
{
    const bool color = romFile.endsWith(QLatin1String(".gbc"), Qt::CaseInsensitive);
    if (system == QLatin1String("nes"))
        return {QStringLiteral("Nintendo - Nintendo Entertainment System")};
    if (system == QLatin1String("snes"))
        return {QStringLiteral("Nintendo - Super Nintendo Entertainment System")};
    if (system == QLatin1String("gb"))
        return color ? QStringList{QStringLiteral("Nintendo - Game Boy Color"), QStringLiteral("Nintendo - Game Boy")}
                     : QStringList{QStringLiteral("Nintendo - Game Boy"), QStringLiteral("Nintendo - Game Boy Color")};
    if (system == QLatin1String("gba"))
        return {QStringLiteral("Nintendo - Game Boy Advance")};
    if (system == QLatin1String("genesis"))
        return {QStringLiteral("Sega - Mega Drive - Genesis")};
    return {};
}

QString BoxArt::urlFor(const QString &system, const QString &pictureName)
{
    // The first folder that lists it (Game Boy names can be in either).
    for (const QString &folder : folders(system, QString())) {
        if (index(folder).contains(pictureName) || folder == folders(system, QString()).constLast())
            return baseUrl() + QLatin1Char('/') + QString::fromUtf8(QUrl::toPercentEncoding(folder))
                 + QStringLiteral("/Named_Boxarts/") + QString::fromUtf8(QUrl::toPercentEncoding(fileSafe(pictureName)))
                 + QStringLiteral(".png");
    }
    return {};
}

QString BoxArt::normalized(const QString &name)
{
    QString s = name;
    static const QRegularExpression ext(QStringLiteral("\\.(nes|fds|sfc|smc|gb|gbc|gba|md|bin|gen|smd|png)$"),
                                        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression brackets(QStringLiteral("\\([^)]*\\)|\\[[^\\]]*\\]"));
    static const QRegularExpression article(QStringLiteral("^(.*), (the|a|an)\\b(.*)$"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression other(QStringLiteral("[^a-z0-9]+"));
    s.remove(ext).remove(brackets);
    s = s.trimmed();
    if (const auto m = article.match(s); m.hasMatch())
        s = m.captured(2) + QLatin1Char(' ') + m.captured(1) + m.captured(3);
    s = s.toLower().replace(QLatin1Char('&'), QStringLiteral(" and ")).replace(other, QStringLiteral(" "));
    return s.simplified();
}

BoxArt::Names::Names(const QStringList &list)
    : names(list)
    , all(list.cbegin(), list.cend())
{
    words.reserve(names.size());
    joined.reserve(names.size());
    for (const QString &name : names) {
        words << gameWords(name);
        joined << words.constLast().join(QString());
    }
}

QString BoxArt::Names::find(const QString &romFile) const
{
    const QString base = QFileInfo(romFile).completeBaseName();
    if (all.contains(base))
        return base;
    if (all.contains(fileSafe(base)))
        return fileSafe(base);
    const QStringList want = gameWords(base);
    if (want.isEmpty())
        return {};
    const QString wantJoined = want.join(QString()), ownRegion = regionOf(base);
    static const QRegularExpression unfinished(QStringLiteral("\\((Beta|Proto|Demo|Sample|Pirate|Hack)[^)]*\\)"),
                                               QRegularExpression::CaseInsensitiveOption);
    qsizetype best = -1;
    int bestScore = 0;
    for (qsizetype i = 0; i < names.size(); ++i) {
        int fits = fit(want, wantJoined, words.at(i), joined.at(i));
        const QString &name = names.at(i);
        // Fans' hacks and translations have [remarks], or no region at all:
        // only when there's nothing official.
        if (fits > 0 && (name.contains(QLatin1Char('[')) || !name.contains(QLatin1Char('('))))
            fits = qMax(1, fits - 400);
        if (fits == 0 || unfinished.match(name).hasMatch())
            continue;       // a beta's box for the real game: never
        const QString region = regionOf(name);
        const int score = fits * 1000 + (!ownRegion.isEmpty() && region == ownRegion ? 500 : 0)
            + (region == QLatin1String("USA") ? 400 : region == QLatin1String("World") ? 300
               : region == QLatin1String("Europe") ? 200 : region == QLatin1String("Japan") ? 100 : 0)
            - (name.contains(QLatin1String("(Unl")) ? 90 : 0) - int(name.size() / 4);   // fewer extra tags
        if (score > bestScore) {
            bestScore = score;
            best = i;
        }
    }
    return best < 0 ? QString() : names.at(best);
}

QString BoxArt::bestMatch(const QString &romFile, const QStringList &names)
{
    return Names(names).find(romFile);
}

const BoxArt::Names &BoxArt::names(Lists &lists, const QString &folder)
{
    std::shared_ptr<Names> &n = lists[folder];
    if (!n)
        n = std::make_shared<Names>(index(folder));
    return *n;
}

QStringList BoxArt::checksums(const QString &path)
{
    QFile f(path);
    if (f.size() > 64 * 1024 * 1024 || !f.open(QIODevice::ReadOnly))
        return {};
    const QByteArray data = f.readAll();
    const auto text = [&data](qsizetype from) {
        return QStringLiteral("%1").arg(crc32(data, from), 8, 16, QLatin1Char('0')).toUpper();
    };
    QStringList out{text(0)};
    if (data.startsWith("NES\x1a"))
        out << text(16);
    else if (data.size() % 1024 == 512)          // a copier's header (.smc)
        out << text(512);
    return out;
}

// What this ROM officially is, by its contents.
QString BoxArt::officialName(const Job &job, const QStringList &folders)
{
    const QStringList sums = checksums(job.path);
    for (const QString &folder : sums.isEmpty() ? QStringList() : folders) {
        QFile f(indexDir() + QLatin1Char('/') + folder + QStringLiteral(".crc"));
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const QByteArray list = '\n' + f.readAll();
        for (const QString &sum : sums) {
            const qsizetype at = list.indexOf('\n' + sum.toLatin1() + '\t');
            if (at >= 0)
                return QString::fromUtf8(list.mid(at + 10, list.indexOf('\n', at + 10) - at - 10));
        }
    }
    return {};
}

QStringList BoxArt::search(const QString &system, const QString &query, int count, bool *loading)
{
    if (loading)
        *loading = false;
    for (const QString &folder : folders(system, QString())) {
        if (index(folder).isEmpty()) {
            if (loading)
                *loading = true;
            if (needsIndex(folder))
                fetchIndex(folder);
        }
    }
    const QStringList words = normalized(query).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (words.isEmpty())
        return {};
    struct Hit { QString name; double score; };
    QList<Hit> hits;
    for (const QString &folder : folders(system, QString())) {
        for (const QString &name : index(folder)) {
            const QStringList have = normalized(name).split(QLatin1Char(' '), Qt::SkipEmptyParts);
            int matched = 0;
            for (const QString &w : words)
                for (const QString &h : have)
                    if (h == w || (w.size() >= 3 && h.startsWith(w))) {
                        ++matched;
                        break;
                    }
            if (matched == 0)
                continue;
            const double score = double(matched) / words.size() + double(matched) / (have.size() + 1) * 0.5
                               + (regionOf(name) == QLatin1String("USA") ? 0.01 : 0);
            hits.append({name, score});
        }
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.score > b.score; });
    QStringList out;
    for (const Hit &h : std::as_const(hits)) {
        if (!out.contains(h.name))
            out << h.name;
        if (out.size() >= count)
            break;
    }
    return out;
}

QStringList BoxArt::index(const QString &folder)
{
    QFile f(indexDir() + QLatin1Char('/') + folder + QStringLiteral(".txt"));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
}

bool BoxArt::needsIndex(const QString &folder) const
{
    const QFileInfo cache(indexDir() + QLatin1Char('/') + folder + QStringLiteral(".txt"));
    if (cache.exists() && cache.lastModified().daysTo(QDateTime::currentDateTime()) < kIndexDays)
        return false;
    // Tried in the last ten minutes (offline?): not again yet.
    return !(m_indexTried.contains(folder) && m_indexTried.value(folder).secsTo(QDateTime::currentDateTimeUtc()) < 600);
}

// The folder's listing (an HTML index of .png files), boiled down to names
// and kept a week: a few thousand names per console.
void BoxArt::fetchIndex(const QString &folder, const std::function<void()> &then, bool github)
{
    m_indexTried.insert(folder, QDateTime::currentDateTimeUtc());
    const QString other = githubUrl(QStringLiteral("/repos/") + repoOf(folder) + QStringLiteral("/git/trees/master:Named_Boxarts"), true);
    QNetworkRequest req(QUrl(github ? other : baseUrl() + QLatin1Char('/') + QString::fromUtf8(QUrl::toPercentEncoding(folder))
                                              + QStringLiteral("/Named_Boxarts/")));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("reely"));   // GitHub wants one
    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, folder, then, github, other] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError)
            qInfo("reely: box art: couldn't list %s: %s", qPrintable(folder), qPrintable(reply->errorString()));
        const QByteArray data = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
        auto count = std::make_shared<qsizetype>(0);
        work([data, github, folder, count, lists = m_lists] {
            QStringList names;
            if (github) {
                for (const QJsonValue &v : QJsonDocument::fromJson(data).object().value(QStringLiteral("tree")).toArray())
                    if (const QString path = v.toObject().value(QStringLiteral("path")).toString(); path.endsWith(QLatin1String(".png")))
                        names << path.chopped(4);
            } else {
                static const QRegularExpression href(QStringLiteral("href=\"([^\"/?]+)\\.png\""),
                                                     QRegularExpression::CaseInsensitiveOption);
                auto it = href.globalMatch(QString::fromUtf8(data));
                while (it.hasNext())
                    names << QUrl::fromPercentEncoding(it.next().captured(1).toUtf8())
                                 .replace(QStringLiteral("&amp;"), QStringLiteral("&"));
            }
            names.removeDuplicates();
            *count = names.size();
            if (names.isEmpty())
                return;
            QDir().mkpath(indexDir());
            QSaveFile f(indexDir() + QLatin1Char('/') + folder + QStringLiteral(".txt"));
            if (f.open(QIODevice::WriteOnly)) {
                f.write(names.join(QLatin1Char('\n')).toUtf8());
                f.commit();
            }
            lists->remove(folder);
        }, [this, count, github, other, folder, then] {
            if (*count == 0 && !github && !other.isEmpty()) {
                fetchIndex(folder, then, true);
                return;
            }
            if (*count > 0)
                qInfo("reely: box art: %lld pictures listed for %s%s", qlonglong(*count), qPrintable(folder), github ? " (GitHub)" : "");
            if (then)
                then();
        });
    });
}

bool BoxArt::needsDatabase(const QString &folder) const
{
    const QFileInfo kept(indexDir() + QLatin1Char('/') + folder + QStringLiteral(".crc"));
    if (kept.exists() && kept.lastModified().daysTo(QDateTime::currentDateTime()) < kDatabaseDays)
        return false;
    return !(m_databaseTried.contains(folder) && m_databaseTried.value(folder).secsTo(QDateTime::currentDateTimeUtc()) < 600);
}

// The console's games by checksum, boiled down to "checksum<tab>name".
void BoxArt::fetchDatabase(const QString &folder, const std::function<void()> &then)
{
    m_databaseTried.insert(folder, QDateTime::currentDateTimeUtc());
    QNetworkReply *reply = m_nam->get(QNetworkRequest(QUrl(databaseUrl(folder))));
    connect(reply, &QNetworkReply::finished, this, [this, reply, folder, then] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            qInfo("reely: box art: no list of games for %s: %s", qPrintable(folder), qPrintable(reply->errorString()));
            then();
            return;
        }
        work([data = reply->readAll(), folder] {
            QByteArray out, name;
            for (QByteArray line : data.split('\n')) {
                line = line.trimmed();
                if (line.startsWith("name \"")) {
                    name = line.mid(6, line.lastIndexOf('"') - 6);
                } else if (line.startsWith("rom (")) {
                    const qsizetype at = line.lastIndexOf(" crc ");
                    if (at > 0 && !name.isEmpty())
                        out += line.mid(at + 5, 8).toUpper() + '\t' + name + '\n';
                }
            }
            if (out.isEmpty())
                return;
            QDir().mkpath(indexDir());
            QSaveFile f(indexDir() + QLatin1Char('/') + folder + QStringLiteral(".crc"));
            if (f.open(QIODevice::WriteOnly)) {
                f.write(out);
                f.commit();
            }
        }, then);
    });
}

void BoxArt::want(const QString &system, const QString &romFile, const QString &path)
{
    if (folders(system, romFile).isEmpty())
        return;
    const QString png = pathFor(system, romFile);
    if (QFile::exists(png) || QFile::exists(png.chopped(4) + QStringLiteral(".keep")))
        return;
    if (lookedLately(png.chopped(4) + QStringLiteral(".none")))
        return;
    const QString key = system + QLatin1Char('/') + romFile;
    if (m_queued.contains(key)
        || (m_failed.contains(key) && m_failed.value(key).secsTo(QDateTime::currentDateTimeUtc()) < 3600))
        return;
    m_queued.insert(key);
    m_queue.append({system, romFile, QString(), path});
    if (!m_busy)
        QMetaObject::invokeMethod(this, &BoxArt::next, Qt::QueuedConnection);
}

void BoxArt::next()
{
    if (m_busy || m_paused)
        return;
    if (m_queue.isEmpty() && !m_snaps.isEmpty())
        m_queue.append(m_snaps.takeFirst());      // the boxes first, then the pictures from the games
    if (m_queue.isEmpty()) {
        m_lists = std::make_shared<Lists>();     // a few megabytes, until the next time
        return;
    }
    const QStringList order = folders(m_queue.constFirst().system, m_queue.constFirst().romFile);
    // The console's list of pictures first (fetched once a week).
    for (const QString &folder : order) {
        if (needsIndex(folder)) {
            m_busy = true;
            fetchIndex(folder, [this] {
                m_busy = false;
                next();
            });
            return;
        }
    }
    QStringList missing;
    for (const QString &folder : order)
        if (needsDatabase(folder))
            missing << folder;
    m_busy = true;
    const Job job = m_queue.constFirst();
    auto choice = std::make_shared<Choice>();
    work([choice, job, order, missing, lists = m_lists] { *choice = choose(*lists, job, order, !missing.isEmpty()); },
         [this, choice, job, order, missing] {
        if (choice->wantsDatabase) {             // that first, then this one again
            fetchDatabase(missing.constFirst(), [this] {
                m_busy = false;
                next();
            });
            return;
        }
        m_queue.removeIf([&job](const Job &j) {
            return j.system == job.system && j.romFile == job.romFile && j.pictureName == job.pictureName && j.snap == job.snap;
        });
        if (choice->name.isEmpty()) {
            if (job.snap)
                noSnap(job);
            m_queued.remove((job.snap ? QStringLiteral("snap:") : QString()) + job.system + QLatin1Char('/') + job.romFile);
            m_busy = false;
            next();
            return;
        }
        QStringList urls;
        const QString file = QString::fromUtf8(QUrl::toPercentEncoding(fileSafe(choice->name))) + QStringLiteral(".png");
        const QStringList kinds = job.snap ? QStringList{QStringLiteral("Named_Snaps"), QStringLiteral("Named_Titles")}
                                           : QStringList{QStringLiteral("Named_Boxarts")};
        for (const QString &kind : kinds)
            for (const QString &folder : choice->from.isEmpty() ? order : choice->from) {
                urls << baseUrl() + QLatin1Char('/') + QString::fromUtf8(QUrl::toPercentEncoding(folder)) + QLatin1Char('/') + kind + QLatin1Char('/') + file;
                if (const QString other = githubUrl(QLatin1Char('/') + repoOf(folder) + QStringLiteral("/master/") + kind + QLatin1Char('/') + file, false); !other.isEmpty())
                    urls << other;
            }
        Job get{job.system, job.romFile, choice->name, job.path};
        get.snap = job.snap;
        download(get, urls);
    });
}

BoxArt::Choice BoxArt::choose(Lists &lists, const Job &job, const QStringList &order, bool databaseMayCome)
{
    Choice out;
    if (!job.pictureName.isEmpty()) {            // chosen on the phone
        out.name = job.pictureName;
        for (const QString &folder : order)
            if (names(lists, folder).all.contains(out.name))
                out.from << folder;
        return out;
    }
    const QString base = QFileInfo(job.romFile).completeBaseName();
    bool listed = false, named = false;
    for (const QString &folder : order) {
        const Names &n = names(lists, folder);
        listed = listed || !n.names.isEmpty();
        named = named || n.all.contains(base) || n.all.contains(fileSafe(base));
    }
    // Not by exactly its name: then by what's in it.
    QString official;
    if (!named && !job.path.isEmpty()) {
        if (databaseMayCome) {
            out.wantsDatabase = true;
            return out;
        }
        official = officialName(job, order);
    }
    for (const QString &name : {official.isEmpty() ? QString() : official + QStringLiteral(".rom"), job.romFile})
        for (const QString &folder : order)
            if (out.name.isEmpty() && !name.isEmpty()) {
                out.name = names(lists, folder).find(name);
                if (!out.name.isEmpty())
                    out.from = {folder};
            }
    if (out.name.isEmpty() && listed && !job.snap) {   // nothing fits: remember for a while
        const QString none = pathFor(job.system, job.romFile).chopped(4) + QStringLiteral(".none");
        QDir().mkpath(QFileInfo(none).absolutePath());
        const bool contents = std::any_of(order.cbegin(), order.cend(), [](const QString &folder) {
            return QFile::exists(indexDir() + QLatin1Char('/') + folder + QStringLiteral(".crc"));
        });
        QFile f(none);
        if (f.open(QIODevice::WriteOnly))
            f.write(contents ? kLooked : kLookedByNameOnly);
        qInfo("reely: box art for %s: nothing fits%s%s", qPrintable(job.romFile), official.isEmpty() ? "" : ", it is ", qPrintable(official));
    }
    return out;
}

void BoxArt::download(const Job &job, const QStringList &urls)
{
    m_busy = true;
    const QString url = urls.constFirst();
    QNetworkRequest req{QUrl(url)};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, job, urls, url] {
        reply->deleteLater();
        const QByteArray data = reply->error() == QNetworkReply::NoError ? reply->read(kMaxPicture + 1) : QByteArray();
        // On GitHub a second name for a picture is a file with the first one in it.
        if (data.size() < 300 && data.endsWith(".png") && !data.contains('/') && !data.contains('\n') && !job.link) {
            Job target = job;
            target.link = true;
            download(target, QStringList{url.left(url.lastIndexOf(QLatin1Char('/')) + 1)
                                         + QString::fromUtf8(QUrl::toPercentEncoding(QString::fromUtf8(data)))} + urls.mid(1));
            return;
        }
        const QString why = reply->errorString();
        auto saved = std::make_shared<bool>(false);
        work([saved, data, job] {
            *saved = !data.isEmpty() && data.size() <= kMaxPicture
                && (job.snap ? saveSnap(job.system, job.romFile, data) : savePicture(job.system, job.romFile, data));
        }, [this, saved, job, urls, why] {
            if (!*saved && urls.size() > 1) {
                download(job, urls.mid(1));
                return;
            }
            const QString key = (job.snap ? QStringLiteral("snap:") : QString()) + job.system + QLatin1Char('/') + job.romFile;
            m_queued.remove(key);
            if (*saved && job.snap) {
                emit snapChanged(job.system, job.romFile);
            } else if (*saved) {
                emit artChanged(job.system, job.romFile);
                wantSnap(job.system, job.romFile, job.path, job.pictureName);
            } else if (job.snap) {
                noSnap(job);
                m_failed.insert(key, QDateTime::currentDateTimeUtc());
            } else {
                m_failed.insert(key, QDateTime::currentDateTimeUtc());
                qInfo("reely: box art for %s: download failed (%s)", qPrintable(job.romFile), qPrintable(why));
            }
            m_busy = false;
            next();
        });
    });
}

bool BoxArt::savePicture(const QString &system, const QString &romFile, const QByteArray &data)
{
    QImage image = QImage::fromData(data);
    if (image.isNull() || image.width() < 16 || image.height() < 16)
        return false;
    // At most 600x800: plenty for a card on a 4K TV, small on disk.
    if (image.width() > 600 || image.height() > 800)
        image = image.scaled(600, 800, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    const QString png = pathFor(system, romFile);
    QDir().mkpath(QFileInfo(png).absolutePath());
    QSaveFile f(png);
    if (!f.open(QIODevice::WriteOnly) || !image.save(&f, "PNG") || !f.commit())
        return false;
    QFile::remove(png.chopped(4) + QStringLiteral(".none"));
    QFile::remove(png.chopped(4) + QStringLiteral(".keep"));
    return true;
}

bool BoxArt::saveSnap(const QString &system, const QString &romFile, const QByteArray &data)
{
    QImage image = QImage::fromData(data);
    if (image.isNull() || image.width() < 64 || image.height() < 64)
        return false;
    if (image.width() > 1280)
        image = image.scaledToWidth(1280, Qt::SmoothTransformation);
    const QString png = snapPathFor(system, romFile);
    QDir().mkpath(QFileInfo(png).absolutePath());
    QSaveFile f(png);
    if (!f.open(QIODevice::WriteOnly) || !image.save(&f, "PNG") || !f.commit())
        return false;
    QFile::remove(png.chopped(9) + QStringLiteral(".nosnap"));
    return true;
}

void BoxArt::noSnap(const Job &job)
{
    const QString none = snapPathFor(job.system, job.romFile).chopped(9) + QStringLiteral(".nosnap");
    QDir().mkpath(QFileInfo(none).absolutePath());
    QFile f(none);
    if (f.open(QIODevice::WriteOnly))
        f.write("1");
}

bool BoxArt::useName(const QString &system, const QString &romFile, const QString &pictureName)
{
    if (folders(system, romFile).isEmpty() || pictureName.isEmpty() || pictureName.size() > 200)
        return false;
    m_queue.prepend({system, romFile, pictureName, QString()});
    QMetaObject::invokeMethod(this, &BoxArt::next, Qt::QueuedConnection);
    return true;
}

bool BoxArt::useImage(const QString &system, const QString &romFile, const QByteArray &image)
{
    if (image.size() > 4 * kMaxPicture || !savePicture(system, romFile, image))
        return false;
    emit artChanged(system, romFile);
    return true;
}

void BoxArt::keepNameTile(const QString &system, const QString &romFile)
{
    const QString png = pathFor(system, romFile);
    QFile::remove(png);
    QDir().mkpath(QFileInfo(png).absolutePath());
    QFile f(png.chopped(4) + QStringLiteral(".keep"));
    if (f.open(QIODevice::WriteOnly))
        f.close();
    emit artChanged(system, romFile);
}

void BoxArt::forget(const QString &system, const QString &romFile)
{
    const QString png = pathFor(system, romFile);
    QFile::remove(png);
    QFile::remove(png.chopped(4) + QStringLiteral(".none"));
    QFile::remove(png.chopped(4) + QStringLiteral(".keep"));
    QFile::remove(snapPathFor(system, romFile));
    QFile::remove(png.chopped(4) + QStringLiteral(".nosnap"));
}
