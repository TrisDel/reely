#pragma once

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QStringList>
#include <functional>

class QNetworkAccessManager;

// Box art for the games, from the libretro thumbnails project (the pictures
// RetroArch itself shows): https://thumbnails.libretro.com/<system>/Named_Boxarts/
// (REEL_BOXART_URL in tests).
//
// For each ROM without a picture, the system's list of pictures is fetched
// once (cached a week) and the ROM's name looked up in it: by the exact
// name first, then by the name without its brackets and punctuation
// ("super mario world" for "Super Mario World (USA).sfc"), preferring the
// ROM's own region, then USA, World, Europe, Japan. Nothing close enough:
// no picture (the TV shows a name tile), tried again after two weeks, or
// chosen on the phone (search, or a photo).
//
// Pictures live in ~/.local/share/reely/boxart/<system>/<rom file>.png
// (REEL_BOXART_DIR in tests); beside them <rom file>.none (none found) or
// .keep (the name tile on purpose).
class BoxArt : public QObject
{
    Q_OBJECT
public:
    explicit BoxArt(QObject *parent = nullptr);

    static QString dir();
    static QString pathFor(const QString &system, const QString &romFile);
    // "found", "none" (looked, nothing; or the name tile chosen), "pending"
    static QString state(const QString &system, const QString &romFile);

    // Look for a picture for this ROM (no-op when it has one or was looked for).
    void want(const QString &system, const QString &romFile);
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

signals:
    void artChanged(const QString &system, const QString &romFile);

private:
    struct Job { QString system, romFile, pictureName; };
    static QStringList folders(const QString &system, const QString &romFile);
    static QStringList index(const QString &folder);  // cached list, maybe empty
    bool needsIndex(const QString &folder) const;      // missing or old, and not tried just now
    void fetchIndex(const QString &folder, const std::function<void()> &then = {});
    void next();
    void download(const Job &job, const QStringList &folderOrder);
    bool savePicture(const QString &system, const QString &romFile, const QByteArray &data);

    QNetworkAccessManager *m_nam;
    QList<Job> m_queue;
    bool m_busy = false;
    QHash<QString, QDateTime> m_indexTried;   // folder -> last fetch try (failed or not)
};
