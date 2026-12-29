#pragma once

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QThreadPool>
#include <functional>
#include <memory>

class QNetworkAccessManager;

// Box art for the games, from the libretro thumbnails project (the pictures
// RetroArch itself shows): https://thumbnails.libretro.com/<system>/Named_Boxarts/
// (REEL_BOXART_URL in tests).
//
// For each ROM without a picture, the console's list of pictures is fetched
// once (kept a week) and the ROM looked up in it:
//   1. by exactly its file name;
//   2. by what it is, whatever the file is called: its checksum in the
//      libretro database (REEL_GAMEDB_URL in tests) gives the official name;
//   3. by its name, loosely: "Pokemon Red" is "Pokemon - Red Version", "Zelda
//      - Links Awakening" is "Legend of Zelda, The - Link's Awakening".
// Preferring the ROM's own region, then USA, World, Europe, Japan. Nothing
// close enough: no picture (the TV shows a name tile), tried again after two
// weeks, or chosen on the phone (search, or a photo).
//
// When the thumbnails server doesn't answer, the same pictures come from
// the project on GitHub (REEL_BOXART_GITHUB in tests).
//
// The looking up is heavy for a small box (tens of thousands of names, whole
// ROMs, pictures to scale), so all of it is done by one thread of its own,
// with the lowest priority, and none of it while a video or a game plays
// (setPaused): it held up the thread that draws the screen before.
//
// Pictures live in ~/.local/share/reely/boxart/<system>/<rom file>.png
// (REEL_BOXART_DIR in tests); beside them <rom file>.none (none found) or
// .keep (the name tile on purpose).
class BoxArt : public QObject
{
    Q_OBJECT
public:
    explicit BoxArt(QObject *parent = nullptr);
    ~BoxArt() override;

    void setPaused(bool paused);

    static QString dir();
    static QString pathFor(const QString &system, const QString &romFile);
    // "found", "none" (looked, nothing; or the name tile chosen), "pending"
    static QString state(const QString &system, const QString &romFile);
    // A picture from the game itself, for the big area above the rows: the
    // project's Named_Snaps, else its title screen (Named_Titles). Looked
    // for after every box, kept as <rom file>.snap.png; "" without one.
    static QString snapPathFor(const QString &system, const QString &romFile);
    static QString snapOf(const QString &system, const QString &romFile);   // its address, or ""
    void wantSnap(const QString &system, const QString &romFile, const QString &path = {}, const QString &pictureName = {});

    // Look for a picture for this ROM (no-op when it has one or was looked for).
    void want(const QString &system, const QString &romFile, const QString &path = {});
    // The phone: the closest picture names to a search, best first. While
    // a console's list of pictures is still being fetched, *loading is set
    // (ask again in a moment).
    QStringList search(const QString &system, const QString &query, int count = 6, bool *loading = nullptr);
    // A picture's address on the thumbnails server (the phone shows them).
    static QString urlFor(const QString &system, const QString &pictureName);
    // The phone chose: a picture by its name / an image of its own / the name tile.
    bool useName(const QString &system, const QString &romFile, const QString &pictureName);
    bool useImage(const QString &system, const QString &romFile, const QByteArray &image);
    void keepNameTile(const QString &system, const QString &romFile);
    void forget(const QString &system, const QString &romFile);   // the ROM was deleted

    // The name for matching: lower case, no (brackets) or [brackets], no
    // punctuation, "Zelda, The" as "the zelda". Public for the tests.
    static QString normalized(const QString &name);
    // Which of these names fits the ROM best; empty when none does.
    static QString bestMatch(const QString &romFile, const QStringList &names);
    // The checksums this ROM may be listed under (without a copier's or
    // an iNES header too).
    static QStringList checksums(const QString &path);

    // A list of names, made ready for many look-ups (GameDetails too).
    struct Names {
        explicit Names(const QStringList &names);
        QString find(const QString &romFile) const;
        QStringList names;
        QList<QStringList> words;
        QStringList joined;
        QSet<QString> all;
    };
    // The libretro folders a console's games are in (Game Boy: two).
    static QStringList folders(const QString &system, const QString &romFile);

signals:
    void artChanged(const QString &system, const QString &romFile);
    void snapChanged(const QString &system, const QString &romFile);

private:
    struct Job { QString system, romFile, pictureName, path; bool link = false; bool snap = false; };
    using Lists = QHash<QString, std::shared_ptr<Names>>;     // by folder; the worker's
    static const Names &names(Lists &lists, const QString &folder);
    static QString officialName(const Job &job, const QStringList &folders);
    // Which picture, and from where (on the worker).
    struct Choice {
        QString name;
        QStringList from;
        bool wantsDatabase = false;        // not by its name: get the list of games first
    };
    static Choice choose(Lists &lists, const Job &job, const QStringList &order, bool databaseMayCome);
    // `heavy` on the worker, then `then` back here.
    void work(std::function<void()> heavy, std::function<void()> then);
    static QStringList index(const QString &folder);  // cached list, maybe empty
    bool needsIndex(const QString &folder) const;      // missing or old, and not tried just now
    void fetchIndex(const QString &folder, const std::function<void()> &then = {}, bool github = false);
    bool needsDatabase(const QString &folder) const;
    void fetchDatabase(const QString &folder, const std::function<void()> &then);
    void next();
    // From these addresses, the first that has it.
    void download(const Job &job, const QStringList &urls);
    static bool savePicture(const QString &system, const QString &romFile, const QByteArray &data);

    QNetworkAccessManager *m_nam;
    QList<Job> m_queue;
    QList<Job> m_snaps;                       // when there's no box to look for
    void noSnap(const Job &job);
    static bool saveSnap(const QString &system, const QString &romFile, const QByteArray &data);
    bool m_busy = false;
    QHash<QString, QDateTime> m_indexTried;   // folder -> last fetch try (failed or not)
    QHash<QString, QDateTime> m_databaseTried;
    std::shared_ptr<Lists> m_lists = std::make_shared<Lists>();   // while there's something to look up
    QThreadPool m_worker;
    QSet<QString> m_queued;
    QHash<QString, QDateTime> m_failed;       // couldn't be fetched: not at every look again
    bool m_paused = false;
};
