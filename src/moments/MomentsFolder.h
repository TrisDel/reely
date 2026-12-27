#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <atomic>
#include <functional>

// Photos and videos in a folder (the shared folder on the NAS, which
// reely-share-helper connects at /var/lib/reely-share/folder), for Moments:
// when and where each was taken, read from the file itself (EXIF in a
// photo, the movie header in a video), a small picture of it, and two
// fingerprints: the file's SHA-1, which Immich knows too, and a tiny picture
// hash that recognises a copy in another size.
//
// Reading every file once takes a while; what's known is kept in
// ~/.cache/reely/moments/folder.json, so after that only new files are read.
namespace MomentsFolder {

struct Found {
    QString path;          // inside the folder
    qint64 size = 0, modified = 0;
    QString sha1 = {};          // hex
    double at = 0;         // local time as the camera had it, seconds (as Moments' index)
    bool video = false;
    int seconds = 0;
    double lat = 0, lon = 0;
    bool located = false;
    double ratio = 0;
    QString camera = {};
    quint64 dhash = 0;
};

// What a photo says about itself (JPEG with EXIF). Empty fields when it doesn't.
struct Exif {
    QDateTime taken = {};       // local time, no zone
    double lat = 0, lon = 0;
    bool located = false;
    QString camera = {};
    int orientation = 1;
};
Exif readExif(const QByteArray &jpegStart);
// A video's own header (MP4, MOV): when it was made (UTC), how long it is,
// and where (Apple's and Android's ©xyz).
struct Movie {
    QDateTime made = {};
    int seconds = 0;
    double lat = 0, lon = 0;
    bool located = false;
};
Movie readMovie(const QString &file);
// 64 bits: brighter or darker than the next pixel, on a picture of 9 × 8.
quint64 dhash(const QImage &image);
int distance(quint64 a, quint64 b);

QString root();                                   // REEL_SHARE_FOLDER, or the helper's folder
QString cacheFile();
QString pictureFile(const QString &sha1, bool big);

// Every photo and video under root, read (or from the cache). progress:
// (done, all). Runs on its own thread; stop makes it end soon.
QList<Found> scan(const QString &root, const std::function<void(int, int)> &progress, const std::atomic_bool &stop);

// Copies: the same photo twice in the folder, in another size or format.
// Keeps the biggest file of each; what's left out goes in `copies`.
QList<Found> withoutCopies(const QList<Found> &all, QList<Found> *copies = nullptr);

} // namespace MomentsFolder
