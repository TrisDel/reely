#include "MomentsImages.h"

#include "Moments.h"
#include "MomentsFolder.h"

#include <QDir>
#include <QFile>
#include <QBuffer>
#include <QImageReader>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThreadPool>
#include <memory>
#include <QPointer>
#include <QRecursiveMutex>

namespace {
QImage fromBytes(QByteArray bytes, const QSize &size)
{
    QBuffer buffer(&bytes);
    QImageReader reader(&buffer);
    reader.setAutoTransform(true);
    if (size.isValid() && size.width() > 0) {
        const QSize full = reader.size();
        if (full.isValid() && full.width() > size.width())
            reader.setScaledSize(full.scaled(size.width(), size.height() > 0 ? size.height() : full.height() * size.width() / full.width(), Qt::KeepAspectRatio));
    }
    return reader.read();
}

QImage readFile(const QString &path, const QSize &size)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? fromBytes(f.readAll(), size) : QImage();
}

class Response;

// What a picture's work shares with its Response. QML drops a Response as
// soon as its picture isn't wanted any more (scrolled past, page closed),
// while the download or the decoding goes on elsewhere; the work only ever
// reaches the Response through here, under the lock, so a dropped one is
// never touched. A download that's no longer wanted is stopped.
struct Shared
{
    QRecursiveMutex lock;
    Response *response = nullptr;
    bool cancelled = false;
    QPointer<QNetworkReply> reply;      // the main thread's
};

class Response : public QQuickImageResponse
{
public:
    Response(const QString &id, const QSize &size) : m_shared(std::make_shared<Shared>())
    {
        m_shared->response = this;
        static const QRegularExpression ok(QStringLiteral("^(person:|nas:)?[0-9a-fA-F-]{1,64}/(thumbnail|preview)$"));
        std::shared_ptr<Shared> shared = m_shared;
        if (!ok.match(id).hasMatch()) {
            QThreadPool::globalInstance()->start([shared] { deliver(shared, {}); });
            return;
        }
        // From the shared folder: made when it was read.
        if (id.startsWith(QLatin1String("nas:"))) {
            const QString file = MomentsFolder::pictureFile(id.mid(4).section(QLatin1Char('/'), 0, 0), id.endsWith(QLatin1String("/preview")));
            QThreadPool::globalInstance()->start([shared, file, size] { if (!gone(shared)) deliver(shared, readFile(file, size)); });
            return;
        }
        const QString file = MomentsImages::cacheFolder() + QLatin1Char('/') + QString(id).replace(QLatin1Char('/'), QLatin1Char('_')).replace(QLatin1Char(':'), QLatin1Char('-'));
        if (QFile::exists(file)) {
            QThreadPool::globalInstance()->start([shared, file, size] {
                if (gone(shared))
                    return deliver(shared, {});
                const QImage image = readFile(file, size);
                if (image.isNull())
                    QFile::remove(file);     // not a picture after all: fetched again next time
                deliver(shared, image);
            });
            return;
        }
        // The network is the main thread's.
        QMetaObject::invokeMethod(Moments::the(), [shared, id, file, size] {
            Moments *m = Moments::the();
            if (!m || !m->signedIn() || gone(shared))
                return deliver(shared, {});
            const QString asset = id.section(QLatin1Char('/'), 0, 0), which = id.section(QLatin1Char('/'), 1);
            QNetworkReply *r = asset.startsWith(QLatin1String("person:"))
                ? m->get(QStringLiteral("/api/people/%1/thumbnail").arg(asset.mid(7)))
                : m->get(QStringLiteral("/api/assets/%1/thumbnail?size=%2").arg(asset, which));
            {
                QMutexLocker l(&shared->lock);
                shared->reply = r;
            }
            QObject::connect(r, &QNetworkReply::finished, r, [shared, r, file, size] {
                r->deleteLater();
                const QByteArray bytes = r->error() == QNetworkReply::NoError ? r->readAll() : QByteArray();
                QThreadPool::globalInstance()->start([shared, bytes, file, size] {
                    const QImage image = bytes.isEmpty() ? QImage() : fromBytes(bytes, size);
                    if (!image.isNull()) {           // only real pictures are kept
                        QDir().mkpath(MomentsImages::cacheFolder());
                        QFile f(file + QStringLiteral(".part"));
                        if (f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size()) {
                            f.close();
                            QFile::remove(file);
                            f.rename(file);
                        } else {
                            f.remove();
                        }
                    }
                    deliver(shared, image);
                });
            });
        }, Qt::QueuedConnection);
    }
    ~Response() override
    {
        QMutexLocker l(&m_shared->lock);
        m_shared->response = nullptr;
    }
    void cancel() override
    {
        std::shared_ptr<Shared> shared = m_shared;
        {
            QMutexLocker l(&shared->lock);
            shared->cancelled = true;
        }
        QMetaObject::invokeMethod(Moments::the(), [shared] {
            if (shared->reply)
                shared->reply->abort();
        }, Qt::QueuedConnection);
    }
    QQuickTextureFactory *textureFactory() const override
    {
        QMutexLocker l(&m_shared->lock);
        return QQuickTextureFactory::textureFactoryForImage(m_image);
    }

private:
    static bool gone(const std::shared_ptr<Shared> &shared)
    {
        QMutexLocker l(&shared->lock);
        return shared->cancelled || !shared->response;
    }
    static void deliver(const std::shared_ptr<Shared> &shared, const QImage &image)
    {
        QMutexLocker l(&shared->lock);
        if (Response *r = shared->response) {
            r->m_image = image;
            emit r->finished();
        }
    }
    std::shared_ptr<Shared> m_shared;
    QImage m_image;
};
} // namespace

QString MomentsImages::cacheFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/reely/moments/pictures");
}

QQuickImageResponse *MomentsImages::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    return new Response(id, requestedSize);
}
