#include "GameDetails.h"

#include "BoxArt.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <memory>

#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace {

constexpr qint64 kListDays = 30;
constexpr qint64 kRetryDays = 30;
const char *const kLists[] = {"genre", "releaseyear", "maxusers", "developer"};

QString listUrl(const char *list, const QString &folder)
{
    const QByteArray u = qgetenv("REEL_GAMEINFO_URL");
    const QByteArray boxes = qgetenv("REEL_BOXART_URL");     // tests: the same stand-in, or nowhere
    const QString base = !u.isEmpty() ? QString::fromUtf8(u)
                       : !boxes.isEmpty() ? QString::fromUtf8(boxes) + QStringLiteral("/metadat")
                       : QStringLiteral("https://raw.githubusercontent.com/libretro/libretro-database/master/metadat");
    return base + QLatin1Char('/') + QLatin1String(list) + QLatin1Char('/')
        + QString::fromUtf8(QUrl::toPercentEncoding(folder)) + QStringLiteral(".dat");
}

QString quoted(const QByteArray &line)
{
    const qsizetype a = line.indexOf('"'), b = line.lastIndexOf('"');
    return b > a ? QString::fromUtf8(line.mid(a + 1, b - a - 1)).trimmed() : QString();
}

// One console's games: checksum -> name, genre, year, players, maker.
struct Entry { QString name, genre, year, players, maker; };
using Table = QHash<QString, Entry>;

void readDat(const QByteArray &data, Table &table)
{
    Entry e;
    for (QByteArray line : data.split('\n')) {
        line = line.trimmed();
        if (line.startsWith("game (")) {
            e = {};
        } else if (line.startsWith("comment \"")) {
            e.name = quoted(line);
        } else if (line.startsWith("genre \"")) {
            e.genre = quoted(line);
        } else if (line.startsWith("releaseyear \"")) {
            e.year = quoted(line);
        } else if (line.startsWith("users ")) {
            e.players = QString::fromLatin1(line.mid(6).trimmed());
        } else if (line.startsWith("developer \"")) {
            e.maker = quoted(line);
        } else if (line.startsWith("rom (")) {
            const qsizetype at = line.indexOf(" crc ");
            if (at < 0)
                continue;
            Entry &t = table[QString::fromLatin1(line.mid(at + 5, 8)).toUpper()];
            for (auto [to, from] : {std::pair{&t.name, &e.name}, {&t.genre, &e.genre}, {&t.year, &e.year},
                                    {&t.players, &e.players}, {&t.maker, &e.maker}})
                if (to->isEmpty() && !from->isEmpty())
                    *to = *from;
        }
    }
}

Table readList(const QString &path)
{
    Table table;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return table;
    for (const QByteArray &line : f.readAll().split('\n')) {
        const QList<QByteArray> c = line.split('\t');
        if (c.size() >= 6)
            table.insert(QString::fromLatin1(c[0]), {QString::fromUtf8(c[1]), QString::fromUtf8(c[2]), QString::fromUtf8(c[3]),
                                                     QString::fromUtf8(c[4]), QString::fromUtf8(c[5])});
    }
    return table;
}

QString clean(QString s)
{
    return s.replace(QLatin1Char('\t'), QLatin1Char(' ')).replace(QLatin1Char('\n'), QLatin1Char(' '));
}

struct Cached { QDateTime when; QVariantMap details; };
QMutex cacheLock;
QHash<QString, Cached> &cache()
{
    static QHash<QString, Cached> c;
    return c;
}

} // namespace

GameDetails::GameDetails(QObject *parent)
    : QObject(parent), m_nam(new QNetworkAccessManager(this))
{
    m_nam->setTransferTimeout(60000);
    m_worker.setMaxThreadCount(1);
}

GameDetails::~GameDetails()
{
    m_worker.waitForDone();
}

QString GameDetails::detailsPath(const QString &system, const QString &romFile)
{
    return BoxArt::dir() + QLatin1Char('/') + system + QLatin1Char('/') + romFile + QStringLiteral(".details");
}

QString GameDetails::listPath(const QString &folder)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/reely/game-details/")
        + folder + QStringLiteral(".tsv");
}

QString GameDetails::kindOf(const QString &genre)
{
    const QString g = genre.toLower();
    if (g.isEmpty())
        return {};
    const auto has = [&g](std::initializer_list<const char *> words) {
        for (const char *w : words)
            if (g.contains(QLatin1String(w)))
                return true;
        return false;
    };
    if (has({"platform"}))
        return tr("Platformers");
    if (has({"role-playing", "rpg"}))
        return tr("Role-playing");
    if (has({"shoot", "lightgun"}))
        return tr("Shooters");
    if (has({"fight", "beat"}))
        return tr("Fighting");
    if (has({"racing", "driving"}))
        return tr("Racing");
    if (has({"sport", "hunting", "fishing"}))
        return tr("Sports");
    if (has({"puzzle"}))
        return tr("Puzzle");
    if (has({"adventure"}))
        return tr("Adventure");
    if (has({"strategy", "simulation"}))
        return tr("Strategy and simulation");
    if (has({"board", "gambling", "pinball", "quiz", "music", "casual", "educational"}))
        return tr("Board, cards and party");
    if (has({"action"}))
        return tr("Action");
    return tr("More games");      // Compilation, Various
}

QVariantMap GameDetails::of(const QString &system, const QString &romFile)
{
    const QString path = detailsPath(system, romFile);
    const QFileInfo info(path);
    if (!info.exists())
        return {};
    QMutexLocker lock(&cacheLock);
    auto it = cache().constFind(path);
    if (it != cache().constEnd() && it->when == info.lastModified())
        return it->details;
    QVariantMap out;
    QFile f(path);
    if (f.open(QIODevice::ReadOnly)) {
        QByteArray line = f.readAll();
        if (line.endsWith('\n'))
            line.chop(1);                                  // (empty fields at the end stay)
        const QList<QByteArray> c = line.split('\t');
        if (c.size() >= 4) {
            const QString genre = QString::fromUtf8(c[0]);
            if (!genre.isEmpty()) {
                out.insert(QStringLiteral("genre"), genre);
                out.insert(QStringLiteral("kind"), kindOf(genre));
            }
            if (const int year = c[1].toInt(); year > 1970 && year < 2100)
                out.insert(QStringLiteral("year"), year);
            if (const int players = c[2].toInt(); players > 0 && players < 100)
                out.insert(QStringLiteral("players"), players);
            if (!c[3].isEmpty())
                out.insert(QStringLiteral("maker"), QString::fromUtf8(c[3]));
        }
    }
    cache().insert(path, {info.lastModified(), out});
    return out;
}

void GameDetails::forget(const QString &system, const QString &romFile)
{
    QFile::remove(detailsPath(system, romFile));
}

void GameDetails::setPaused(bool paused)
{
    if (m_paused == paused)
        return;
    m_paused = paused;
    if (!paused)
        QMetaObject::invokeMethod(this, &GameDetails::next, Qt::QueuedConnection);
}

void GameDetails::want(const QList<Rom> &roms)
{
    for (const Rom &rom : roms) {
        if (BoxArt::folders(rom.system, rom.file).isEmpty())
            continue;
        const QFileInfo kept(detailsPath(rom.system, rom.file));
        // Looked and nothing found ("-"): again after a month.
        if (kept.exists() && (kept.size() > 2 || kept.lastModified().daysTo(QDateTime::currentDateTime()) < kRetryDays))
            continue;
        const QString key = rom.system + QLatin1Char('/') + rom.file;
        if (m_queued.contains(key))
            continue;
        m_queued.insert(key);
        m_queue.append(rom);
    }
    if (!m_busy && !m_queue.isEmpty())
        QMetaObject::invokeMethod(this, &GameDetails::next, Qt::QueuedConnection);
}

bool GameDetails::needsList(const QString &folder) const
{
    const QFileInfo kept(listPath(folder));
    if (kept.exists() && kept.lastModified().daysTo(QDateTime::currentDateTime()) < kListDays)
        return false;
    return !(m_listTried.contains(folder) && m_listTried.value(folder).secsTo(QDateTime::currentDateTimeUtc()) < 600);
}

// The four lists of a console, one after another, boiled down to one table.
void GameDetails::fetchList(const QString &folder, const std::function<void()> &then)
{
    m_listTried.insert(folder, QDateTime::currentDateTimeUtc());
    auto got = std::make_shared<QList<QByteArray>>();
    // Each answer asks for the next list; the last one lets go of the chain.
    auto step = std::make_shared<std::function<void(int)>>();
    std::weak_ptr<std::function<void(int)>> self = step;
    *step = [this, folder, then, got, self](int i) {
        const auto keep = self.lock();
        if (!keep)
            return;
        if (i < int(std::size(kLists))) {
            QNetworkRequest req{QUrl(listUrl(kLists[i], folder))};
            req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
            QNetworkReply *reply = m_nam->get(req);
            connect(reply, &QNetworkReply::finished, this, [reply, step = keep, i, folder, got] {
                reply->deleteLater();
                if (reply->error() == QNetworkReply::NoError)
                    *got << reply->readAll();
                else
                    qInfo("reely: game details: no %s list for %s: %s", kLists[i], qPrintable(folder), qPrintable(reply->errorString()));
                (*step)(i + 1);
            });
            return;
        }
        m_worker.start([this, folder, then, got] {
            static thread_local const int nice = ::setpriority(PRIO_PROCESS, id_t(::syscall(SYS_gettid)), 19);
            Q_UNUSED(nice)
            Table table;
            for (const QByteArray &data : std::as_const(*got))
                readDat(data, table);
            if (!table.isEmpty()) {
                QByteArray out;
                for (auto it = table.cbegin(); it != table.cend(); ++it)
                    out += it.key().toLatin1() + '\t' + clean(it->name).toUtf8() + '\t' + clean(it->genre).toUtf8() + '\t'
                        + clean(it->year).toUtf8() + '\t' + clean(it->players).toUtf8() + '\t' + clean(it->maker).toUtf8() + '\n';
                QDir().mkpath(QFileInfo(listPath(folder)).absolutePath());
                QSaveFile f(listPath(folder));
                if (f.open(QIODevice::WriteOnly)) {
                    f.write(out);
                    f.commit();
                }
            }
            QMetaObject::invokeMethod(this, then, Qt::QueuedConnection);
        });
    };
    (*step)(0);
}

void GameDetails::next()
{
    if (m_busy || m_paused || m_queue.isEmpty())
        return;
    const QString system = m_queue.constFirst().system;
    const QStringList folders = BoxArt::folders(system, QString());
    for (const QString &folder : folders) {
        if (needsList(folder)) {
            m_busy = true;
            fetchList(folder, [this] {
                m_busy = false;
                next();
            });
            return;
        }
    }
    // Every ROM of this console that's waiting, in one go.
    QList<Rom> roms;
    for (qsizetype i = m_queue.size() - 1; i >= 0; --i)
        if (m_queue.at(i).system == system)
            roms.prepend(m_queue.takeAt(i));
    m_busy = true;
    auto looked = std::make_shared<bool>(false);
    m_worker.start([this, roms, folders, looked] {
        static thread_local const int nice = ::setpriority(PRIO_PROCESS, id_t(::syscall(SYS_gettid)), 19);
        Q_UNUSED(nice)
        Table table;
        for (const QString &folder : folders)
            for (const auto &[sum, e] : readList(listPath(folder)).asKeyValueRange())
                if (!table.contains(sum))
                    table.insert(sum, e);
        QHash<QString, QString> byName;               // the database's name -> a checksum
        for (const auto &[sum, e] : table.asKeyValueRange())
            byName.insert(e.name, sum);
        *looked = !table.isEmpty();
        std::unique_ptr<BoxArt::Names> names;
        for (const Rom &rom : roms) {
            if (m_paused)
                break;                                  // the rest again later
            const Entry *found = nullptr;
            for (const QString &sum : BoxArt::checksums(rom.path))
                if (auto it = table.constFind(sum); it != table.constEnd() && !found)
                    found = &*it;
            if (!found && !table.isEmpty()) {
                if (!names)
                    names = std::make_unique<BoxArt::Names>(byName.keys());
                const QString name = names->find(rom.file);
                if (!name.isEmpty())
                    found = &*table.constFind(byName.value(name));
            }
            if (table.isEmpty())
                continue;                               // nothing to look in: not "none"
            const QString path = detailsPath(rom.system, rom.file);
            QDir().mkpath(QFileInfo(path).absolutePath());
            QSaveFile f(path);
            if (!f.open(QIODevice::WriteOnly))
                continue;
            f.write(found ? (clean(found->genre) + QLatin1Char('\t') + found->year + QLatin1Char('\t') + found->players
                             + QLatin1Char('\t') + clean(found->maker) + QLatin1Char('\n')).toUtf8()
                          : QByteArray("-"));
            f.commit();
        }
        QMetaObject::invokeMethod(this, [this, roms, looked] {
            const auto letGo = [this, roms] {
                for (const Rom &rom : roms)
                    m_queued.remove(rom.system + QLatin1Char('/') + rom.file);
            };
            m_busy = false;
            if (!*looked) {                             // no lists to look in: in a while
                QTimer::singleShot(std::chrono::minutes(11), this, letGo);
                next();
                return;
            }
            letGo();
            if (m_paused)                               // not all done: again when it may
                want(roms);
            emit found();
            next();
        }, Qt::QueuedConnection);
    });
}
