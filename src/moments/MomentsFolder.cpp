#include "MomentsFolder.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QHash>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimeZone>
#include <QtEndian>
#include <algorithm>
#include <bit>

namespace MomentsFolder {

namespace {
const QStringList kPhotos{QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"), QStringLiteral("webp")};
const QStringList kVideos{QStringLiteral("mp4"), QStringLiteral("mov"), QStringLiteral("m4v")};

// A reader of TIFF data (the inside of EXIF), little- or big-endian.
struct Tiff {
    const QByteArray &d;
    qsizetype base;
    bool little;
    quint16 u16(qsizetype at) const
    {
        if (at < 0 || base + at + 2 > d.size())
            return 0;
        const auto *p = reinterpret_cast<const uchar *>(d.constData() + base + at);
        return little ? qFromLittleEndian<quint16>(p) : qFromBigEndian<quint16>(p);
    }
    quint32 u32(qsizetype at) const
    {
        if (at < 0 || base + at + 4 > d.size())
            return 0;
        const auto *p = reinterpret_cast<const uchar *>(d.constData() + base + at);
        return little ? qFromLittleEndian<quint32>(p) : qFromBigEndian<quint32>(p);
    }
    QByteArray bytes(qsizetype at, qsizetype n) const
    {
        return at < 0 || base + at + n > d.size() ? QByteArray() : d.mid(base + at, n);
    }
    // An entry's value: inline when it fits in four bytes, else at its offset.
    qsizetype valueAt(qsizetype entry, qsizetype size) const { return size <= 4 ? entry + 8 : qsizetype(u32(entry + 8)); }
    QString text(qsizetype entry) const
    {
        const quint32 n = u32(entry + 4);
        if (n == 0 || n > 200)
            return {};
        return QString::fromLatin1(bytes(valueAt(entry, n), n)).section(QChar(0), 0, 0).trimmed();
    }
    double rational(qsizetype at) const
    {
        const quint32 a = u32(at), b = u32(at + 4);
        return b ? double(a) / b : 0;
    }
    // Every entry of an IFD: tag, where the entry is.
    template<typename F>
    void each(qsizetype ifd, F f) const
    {
        const quint16 n = u16(ifd);
        for (quint16 i = 0; i < n && i < 500; ++i)
            f(u16(ifd + 2 + i * 12), ifd + 2 + i * 12);
    }
};
} // namespace

Exif readExif(const QByteArray &d)
{
    Exif e;
    if (d.size() < 4 || uchar(d[0]) != 0xFF || uchar(d[1]) != 0xD8)
        return e;
    // The APP1 segment with "Exif\0\0".
    qsizetype at = 2;
    while (at + 4 < d.size() && uchar(d[at]) == 0xFF) {
        const int marker = uchar(d[at + 1]);
        const int length = (uchar(d[at + 2]) << 8) | uchar(d[at + 3]);
        if (marker == 0xE1 && d.mid(at + 4, 6) == QByteArray("Exif\0\0", 6)) {
            const qsizetype base = at + 10;
            if (base + 8 > d.size())
                return e;
            const Tiff t{d, base, d.mid(base, 2) == "II"};
            qsizetype exif = 0, gps = 0;
            QString make, model;
            t.each(qsizetype(t.u32(4)), [&](quint16 tag, qsizetype entry) {
                if (tag == 0x010F) make = t.text(entry);
                else if (tag == 0x0110) model = t.text(entry);
                else if (tag == 0x0112) e.orientation = t.u16(entry + 8);
                else if (tag == 0x8769) exif = t.u32(entry + 8);
                else if (tag == 0x8825) gps = t.u32(entry + 8);
            });
            e.camera = model.startsWith(make, Qt::CaseInsensitive) || make.isEmpty() ? model : make + QLatin1Char(' ') + model;
            if (exif)
                t.each(exif, [&](quint16 tag, qsizetype entry) {
                    if (tag == 0x9003 || (tag == 0x9004 && !e.taken.isValid())) {
                        // "2026:08:04 10:30:00", sometimes with odd spacing or one digit.
                        static const QRegularExpression when(QStringLiteral("^(\\d{4})[:-](\\d{1,2})[:-](\\d{1,2})[ T]+(\\d{1,2}):(\\d{1,2}):(\\d{1,2})"));
                        if (const auto m = when.match(t.text(entry)); m.hasMatch()) {
                            const QDateTime when2(QDate(m.captured(1).toInt(), m.captured(2).toInt(), m.captured(3).toInt()),
                                              QTime(m.captured(4).toInt(), m.captured(5).toInt(), m.captured(6).toInt()));
                            if (when2.isValid() && when2.date().year() > 1900)
                                e.taken = when2;
                        }
                    }
                });
            if (gps) {
                QByteArray latRef, lonRef;
                double lat = 0, lon = 0;
                bool hasLat = false, hasLon = false;
                t.each(gps, [&](quint16 tag, qsizetype entry) {
                    if (tag == 1) latRef = t.bytes(entry + 8, 1);
                    else if (tag == 3) lonRef = t.bytes(entry + 8, 1);
                    else if (tag == 2 || tag == 4) {
                        const qsizetype v = t.u32(entry + 8);
                        const double deg = t.rational(v) + t.rational(v + 8) / 60 + t.rational(v + 16) / 3600;
                        (tag == 2 ? lat : lon) = deg;
                        (tag == 2 ? hasLat : hasLon) = true;
                    }
                });
                if (hasLat && hasLon && (lat != 0 || lon != 0)) {
                    e.lat = latRef == "S" ? -lat : lat;
                    e.lon = lonRef == "W" ? -lon : lon;
                    e.located = true;
                }
            }
            return e;
        }
        if (marker == 0xDA || length < 2)
            break;
        at += 2 + length;
    }
    return e;
}

Movie readMovie(const QString &file)
{
    Movie m;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return m;
    // Atoms: size (4), type (4). moov holds mvhd and udta; only those are read.
    const std::function<void(qint64, qint64, int)> walk = [&](qint64 from, qint64 to, int depth) {
        qint64 at = from;
        while (at + 8 <= to && depth < 5) {
            f.seek(at);
            const QByteArray head = f.read(16);
            if (head.size() < 8)
                return;
            qint64 size = qFromBigEndian<quint32>(reinterpret_cast<const uchar *>(head.constData()));
            const QByteArray type = head.mid(4, 4);
            int header = 8;
            if (size == 1 && head.size() == 16) {
                size = qint64(qFromBigEndian<quint64>(reinterpret_cast<const uchar *>(head.constData() + 8)));
                header = 16;
            } else if (size == 0) {
                size = to - at;
            }
            if (size < header)
                return;
            if (type == "moov" || type == "udta" || type == "meta")
                walk(at + header + (type == "meta" ? 4 : 0), qMin(to, at + size), depth + 1);
            else if (type == "mvhd") {
                f.seek(at + header);
                const QByteArray v = f.read(32);
                const bool wide = !v.isEmpty() && v[0] == 1;
                const auto *p = reinterpret_cast<const uchar *>(v.constData());
                if (v.size() >= 32) {
                    const quint64 created = wide ? qFromBigEndian<quint64>(p + 4) : qFromBigEndian<quint32>(p + 4);
                    const quint32 scale = wide ? qFromBigEndian<quint32>(p + 20) : qFromBigEndian<quint32>(p + 12);
                    const quint64 length = wide ? qFromBigEndian<quint64>(p + 24) : qFromBigEndian<quint32>(p + 16);
                    if (created > 2082844800ULL)                                  // seconds since 1904
                        m.made = QDateTime::fromSecsSinceEpoch(qint64(created - 2082844800ULL), QTimeZone::UTC);
                    if (scale)
                        m.seconds = int(length / scale);
                }
            } else if (type == QByteArray("\xA9xyz", 4)) {
                // "+52.0907+005.1214/": after a size (2) and a language (2).
                f.seek(at + header + 4);
                static const QRegularExpression where(QStringLiteral("([+-]\\d+(?:\\.\\d+)?)([+-]\\d+(?:\\.\\d+)?)"));
                const auto match = where.match(QString::fromLatin1(f.read(qMin<qint64>(size - header - 4, 64))));
                if (match.hasMatch()) {
                    m.lat = match.captured(1).toDouble();
                    m.lon = match.captured(2).toDouble();
                    m.located = m.lat != 0 || m.lon != 0;
                }
            }
            at += size;
        }
    };
    walk(0, f.size(), 0);
    return m;
}

quint64 dhash(const QImage &image)
{
    const QImage small = image.convertToFormat(QImage::Format_Grayscale8).scaled(9, 8, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    quint64 h = 0;
    for (int y = 0; y < 8; ++y) {
        const uchar *row = small.constScanLine(y);
        for (int x = 0; x < 8; ++x)
            h = (h << 1) | (row[x] < row[x + 1] ? 1 : 0);
    }
    return h;
}

int distance(quint64 a, quint64 b) { return std::popcount(a ^ b); }

QString root()
{
    const QString set = qEnvironmentVariable("REEL_SHARE_FOLDER");
    return set.isEmpty() ? QStringLiteral("/var/lib/reely-share/folder") : set;
}

QString cacheFile() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/reely/moments/folder.json"); }

QString pictureFile(const QString &sha1, bool big)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/reely/moments/pictures/nas-%1-%2.jpg")
        .arg(sha1, big ? QStringLiteral("preview") : QStringLiteral("thumbnail"));
}

namespace {
QJsonObject toJson(const Found &f)
{
    return {{"path", f.path}, {"size", double(f.size)}, {"modified", double(f.modified)}, {"sha1", f.sha1}, {"at", f.at}, {"video", f.video},
            {"seconds", f.seconds}, {"lat", f.lat}, {"lon", f.lon}, {"located", f.located}, {"ratio", f.ratio}, {"camera", f.camera},
            {"dhash", QString::number(f.dhash, 16)}};
}
Found fromJson(const QJsonObject &o)
{
    Found f;
    f.path = o.value(QStringLiteral("path")).toString();
    f.size = qint64(o.value(QStringLiteral("size")).toDouble());
    f.modified = qint64(o.value(QStringLiteral("modified")).toDouble());
    f.sha1 = o.value(QStringLiteral("sha1")).toString();
    f.at = o.value(QStringLiteral("at")).toDouble();
    f.video = o.value(QStringLiteral("video")).toBool();
    f.seconds = o.value(QStringLiteral("seconds")).toInt();
    f.lat = o.value(QStringLiteral("lat")).toDouble();
    f.lon = o.value(QStringLiteral("lon")).toDouble();
    f.located = o.value(QStringLiteral("located")).toBool();
    f.ratio = o.value(QStringLiteral("ratio")).toDouble();
    f.camera = o.value(QStringLiteral("camera")).toString();
    f.dhash = o.value(QStringLiteral("dhash")).toString().toULongLong(nullptr, 16);
    return f;
}

// The whole file once: its SHA-1, and the first part for EXIF.
QByteArray read(const QString &file, QByteArray *start)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash sha(QCryptographicHash::Sha1);
    bool first = true;
    while (!f.atEnd()) {
        const QByteArray part = f.read(1 << 20);
        if (part.isEmpty())
            break;
        if (first)
            *start = part.left(256 * 1024);
        first = false;
        sha.addData(part);
    }
    return sha.result().toHex();
}

// The small and the big picture, made once from the photo itself.
bool pictures(const QString &file, Found &found)
{
    QImageReader reader(file);
    reader.setAutoTransform(true);
    const QSize full = reader.size();
    if (!full.isValid())
        return false;
    // JPEG decodes at a fraction of its size much faster: ask for that.
    const QSize big = full.scaled(1920, 1920, Qt::KeepAspectRatio);
    reader.setScaledSize(full.width() > big.width() ? big : full);
    QImage image = reader.read();
    if (image.isNull())
        return false;
    found.ratio = double(image.width()) / qMax(1, image.height());
    found.dhash = dhash(image);
    QDir().mkpath(QFileInfo(pictureFile(found.sha1, true)).path());
    image.save(pictureFile(found.sha1, true), "JPEG", 82);
    image.scaled(480, 480, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(pictureFile(found.sha1, false), "JPEG", 80);
    return true;
}
} // namespace

QList<Found> scan(const QString &rootPath, const std::function<void(int, int)> &progress, const std::atomic_bool &stop)
{
    // What was known: by path, as long as size and time are the same.
    QHash<QString, Found> known;
    {
        QFile f(cacheFile());
        if (f.open(QIODevice::ReadOnly))
            for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array())
                if (const Found x = fromJson(v.toObject()); !x.path.isEmpty())
                    known.insert(x.path, x);
    }
    QStringList files;
    QDirIterator it(rootPath, QDir::Files | QDir::Readable | QDir::NoDotAndDotDot, QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
    while (it.hasNext() && !stop) {
        const QString path = it.next();
        const QString suffix = QFileInfo(path).suffix().toLower();
        // Thumbnails of the NAS itself (Synology's @eaDir, macOS' ._ files): not photos.
        if ((kPhotos.contains(suffix) || kVideos.contains(suffix)) && !path.contains(QLatin1String("/@eaDir/"))
            && !QFileInfo(path).fileName().startsWith(QLatin1String("._")) && !path.contains(QLatin1String("/.")))
            files << path;
    }
    files.sort();
    QList<Found> out;
    const QTimeZone here = QTimeZone::systemTimeZone();
    for (qsizetype i = 0; i < files.size() && !stop; ++i) {
        const QFileInfo info(files[i]);
        const QString relative = QDir(rootPath).relativeFilePath(files[i]);
        if (const auto k = known.constFind(relative); k != known.cend() && k->size == info.size() && k->modified == info.lastModified().toSecsSinceEpoch()
                                                      && QFile::exists(pictureFile(k->sha1, false)) == !k->video) {
            out << *k;
        } else {
            Found f;
            f.path = relative;
            f.size = info.size();
            f.modified = info.lastModified().toSecsSinceEpoch();
            f.video = kVideos.contains(info.suffix().toLower());
            QByteArray start;
            f.sha1 = QString::fromLatin1(read(files[i], &start));
            if (f.sha1.isEmpty())
                continue;
            // When: what the camera wrote, else when the file was made.
            QDateTime local = info.lastModified();
            local = QDateTime(local.date(), local.time(), QTimeZone::UTC);
            if (f.video) {
                const Movie m = readMovie(files[i]);
                if (m.made.isValid())
                    local = QDateTime(m.made.toTimeZone(here).date(), m.made.toTimeZone(here).time(), QTimeZone::UTC);
                f.seconds = m.seconds;
                f.lat = m.lat, f.lon = m.lon, f.located = m.located;
                f.ratio = 16.0 / 9;
            } else {
                const Exif e = readExif(start);
                if (e.taken.isValid())
                    local = QDateTime(e.taken.date(), e.taken.time(), QTimeZone::UTC);
                f.lat = e.lat, f.lon = e.lon, f.located = e.located;
                f.camera = e.camera;
                if (!pictures(files[i], f))
                    continue;
            }
            f.at = double(local.toSecsSinceEpoch());
            out << f;
        }
        if (progress && (i % 20 == 0 || i + 1 == files.size()))
            progress(int(i + 1), int(files.size()));
    }
    if (!stop) {
        QJsonArray all;
        for (const Found &f : out)
            all.append(toJson(f));
        QDir().mkpath(QFileInfo(cacheFile()).path());
        QSaveFile f(cacheFile());
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(all).toJson(QJsonDocument::Compact));
            f.commit();
        }
    }
    return out;
}

QList<Found> withoutCopies(const QList<Found> &all, QList<Found> *copies)
{
    // The same file twice; then the same moment (to the second) that looks the same.
    QList<Found> sorted = all;
    std::sort(sorted.begin(), sorted.end(), [](const Found &a, const Found &b) { return a.size > b.size; });
    QSet<QString> sums;
    QHash<qint64, QList<qsizetype>> byMoment;
    QList<Found> kept;
    for (const Found &f : sorted) {
        bool copy = sums.contains(f.sha1);
        if (!copy && !f.video)
            for (const qsizetype k : byMoment.value(qint64(f.at)))
                if (distance(kept[k].dhash, f.dhash) <= 10) {
                    copy = true;
                    break;
                }
        if (copy) {
            if (copies)
                *copies << f;
            continue;
        }
        sums.insert(f.sha1);
        if (!f.video)
            byMoment[qint64(f.at)] << kept.size();
        kept << f;
    }
    return kept;
}

} // namespace MomentsFolder
