#pragma once

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QThreadPool>
#include <QVariantMap>
#include <atomic>
#include <functional>

class QNetworkAccessManager;

// What each game is: its genre, the year it came out, how many can play it
// at once and who made it. From the libretro database, the one RetroArch
// itself uses (https://github.com/libretro/libretro-database, metadat/):
// for each console, four lists keyed by the ROM's checksum, fetched once
// and kept a month (REEL_GAMEINFO_URL in tests).
//
// A ROM is found by its checksum, and when that isn't listed (a trimmed or
// patched file), by its name, as the box art is. Each ROM's details are kept
// beside its box art, <rom file>.details, so they're looked up once.
//
// All the reading of ROMs and lists is done by one thread of its own, with
// the lowest priority, and none of it while a video or a game plays.
class GameDetails : public QObject
{
    Q_OBJECT
public:
    explicit GameDetails(QObject *parent = nullptr);
    ~GameDetails() override;

    struct Rom { QString system, file, path; };
    // Look these up (the ones without details yet).
    void want(const QList<Rom> &roms);
    void setPaused(bool paused);

    // {genre, kind, year, players, maker}; empty when not known (yet).
    static QVariantMap of(const QString &system, const QString &romFile);
    static void forget(const QString &system, const QString &romFile);
    // The database's many genres in a few kinds that make good rows:
    // "Shoot'em Up" and "Shooter" are both Shooters.
    static QString kindOf(const QString &genre);

signals:
    // Some games have details now.
    void found();

private:
    static QString detailsPath(const QString &system, const QString &romFile);
    static QString listPath(const QString &folder);
    bool needsList(const QString &folder) const;
    void fetchList(const QString &folder, const std::function<void()> &then);
    void next();

    QNetworkAccessManager *m_nam;
    QList<Rom> m_queue;
    QSet<QString> m_queued;
    QHash<QString, QDateTime> m_listTried;
    QThreadPool m_worker;
    bool m_busy = false;
    std::atomic_bool m_paused = false;     // the worker looks too
};
