#include "BoxArt.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

namespace {

QString baseUrl()
{
    const QByteArray u = qgetenv("REEL_BOXART_URL");
    return u.isEmpty() ? QStringLiteral("https://thumbnails.libretro.com") : QString::fromUtf8(u);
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
constexpr qint64 kRetryDays = 14;
constexpr int kMaxPicture = 4 * 1024 * 1024;

QString regionOf(const QString &name)
{
    for (const char *r : {"USA", "World", "Europe", "Japan"})
        if (name.contains(QLatin1String(r)))
            return QString::fromLatin1(r);
    return {};
}

} // namespace

BoxArt::BoxArt(QObject *parent)
    : QObject(parent), m_nam(new QNetworkAccessManager(this))
{
    m_nam->setTransferTimeout(30000);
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
    if (QFile::exists(png.chopped(4) + QStringLiteral(".keep")) || QFile::exists(png.chopped(4) + QStringLiteral(".none")))
        return QStringLiteral("none");
    return QStringLiteral("pending");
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

QString BoxArt::bestMatch(const QString &romFile, const QStringList &names)
{
    const QString base = QFileInfo(romFile).completeBaseName();
    if (names.contains(base))
        return base;
    if (names.contains(fileSafe(base)))
        return fileSafe(base);
    const QString want = normalized(base);
    if (want.isEmpty())
        return {};
    const QString ownRegion = regionOf(base);
    static const QRegularExpression unwanted(QStringLiteral("\\((Beta|Proto|Demo|Sample|Pirate|Unl|Hack)[^)]*\\)"),
                                             QRegularExpression::CaseInsensitiveOption);
    QString best;
    int bestScore = -1;
    for (const QString &name : names) {
        if (normalized(name) != want)
            continue;
        int score = 0;
        const QString region = regionOf(name);
        if (!ownRegion.isEmpty() && region == ownRegion)
            score += 100;
        score += region == QLatin1String("USA") ? 40 : region == QLatin1String("World") ? 30
               : region == QLatin1String("Europe") ? 20 : region == QLatin1String("Japan") ? 10 : 0;
        if (unwanted.match(name).hasMatch())
            score -= 200;   // a beta's box for the real game: never
        score -= int(name.size() / 8);   // fewer extra tags
        if (score > bestScore) {
            bestScore = score;
            best = name;
        }
    }
    return best;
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
void BoxArt::fetchIndex(const QString &folder, const std::function<void()> &then)
{
    m_indexTried.insert(folder, QDateTime::currentDateTimeUtc());
    QNetworkRequest req(QUrl(baseUrl() + QLatin1Char('/') + QString::fromUtf8(QUrl::toPercentEncoding(folder))
                             + QStringLiteral("/Named_Boxarts/")));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [reply, folder, then] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            qInfo("reely: box art: couldn't list %s: %s", qPrintable(folder), qPrintable(reply->errorString()));
        } else {
            static const QRegularExpression href(QStringLiteral("href=\"([^\"/?]+)\\.png\""),
                                                 QRegularExpression::CaseInsensitiveOption);
            QStringList names;
            auto it = href.globalMatch(QString::fromUtf8(reply->readAll()));
            while (it.hasNext())
                names << QUrl::fromPercentEncoding(it.next().captured(1).toUtf8())
                             .replace(QStringLiteral("&amp;"), QStringLiteral("&"));
            names.removeDuplicates();
            if (!names.isEmpty()) {
                QDir().mkpath(indexDir());
                QSaveFile f(indexDir() + QLatin1Char('/') + folder + QStringLiteral(".txt"));
                if (f.open(QIODevice::WriteOnly)) {
                    f.write(names.join(QLatin1Char('\n')).toUtf8());
                    f.commit();
                }
                qInfo("reely: box art: %lld pictures listed for %s", qlonglong(names.size()), qPrintable(folder));
            }
        }
        if (then)
            then();
    });
}

void BoxArt::want(const QString &system, const QString &romFile)
{
    if (folders(system, romFile).isEmpty())
        return;
    const QString png = pathFor(system, romFile);
    if (QFile::exists(png) || QFile::exists(png.chopped(4) + QStringLiteral(".keep")))
        return;
    const QFileInfo none(png.chopped(4) + QStringLiteral(".none"));
    if (none.exists() && none.lastModified().daysTo(QDateTime::currentDateTime()) < kRetryDays)
        return;
    for (const Job &j : std::as_const(m_queue))
        if (j.system == system && j.romFile == romFile)
            return;
    m_queue.append({system, romFile, QString()});
    if (!m_busy)
        QMetaObject::invokeMethod(this, &BoxArt::next, Qt::QueuedConnection);
}

void BoxArt::next()
{
    if (m_busy || m_queue.isEmpty())
        return;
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
    const Job job = m_queue.takeFirst();
    QStringList candidates;
    QString chosen = job.pictureName;
    QStringList folderOrder;
    for (const QString &folder : order) {
        const QStringList names = index(folder);
        if (chosen.isEmpty()) {
            const QString m = bestMatch(job.romFile, names);
            if (!m.isEmpty()) {
                chosen = m;
                folderOrder = {folder};
            }
        } else if (names.contains(chosen)) {
            folderOrder = {folder};
        }
        candidates << names;
    }
    if (chosen.isEmpty()) {
        if (!candidates.isEmpty()) {   // listed, and nothing fits: remember for a while
            const QString none = pathFor(job.system, job.romFile).chopped(4) + QStringLiteral(".none");
            QDir().mkpath(QFileInfo(none).absolutePath());
            QFile f(none);
            if (f.open(QIODevice::WriteOnly))
                f.close();
            emit artChanged(job.system, job.romFile);
        }
        QMetaObject::invokeMethod(this, &BoxArt::next, Qt::QueuedConnection);
        return;
    }
    if (folderOrder.isEmpty())
        folderOrder = order;
    download({job.system, job.romFile, chosen}, folderOrder);
}

void BoxArt::download(const Job &job, const QStringList &folderOrder)
{
    m_busy = true;
    const QString url = baseUrl() + QLatin1Char('/') + QString::fromUtf8(QUrl::toPercentEncoding(folderOrder.constFirst()))
                      + QStringLiteral("/Named_Boxarts/") + QString::fromUtf8(QUrl::toPercentEncoding(fileSafe(job.pictureName)))
                      + QStringLiteral(".png");
    QNetworkRequest req{QUrl(url)};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, job, folderOrder] {
        reply->deleteLater();
        m_busy = false;
        const QByteArray data = reply->error() == QNetworkReply::NoError ? reply->read(kMaxPicture + 1) : QByteArray();
        if (!data.isEmpty() && data.size() <= kMaxPicture && savePicture(job.system, job.romFile, data)) {
            qInfo("reely: box art for %s: %s", qPrintable(job.romFile), qPrintable(job.pictureName));
            emit artChanged(job.system, job.romFile);
        } else if (folderOrder.size() > 1) {
            download(job, folderOrder.mid(1));
            return;
        } else {
            qInfo("reely: box art for %s: download failed (%s)", qPrintable(job.romFile), qPrintable(reply->errorString()));
        }
        next();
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

bool BoxArt::useName(const QString &system, const QString &romFile, const QString &pictureName)
{
    if (folders(system, romFile).isEmpty() || pictureName.isEmpty() || pictureName.size() > 200)
        return false;
    m_queue.prepend({system, romFile, pictureName});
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
}
