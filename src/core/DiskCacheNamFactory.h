#pragma once

#include <QNetworkAccessManager>
#include <QNetworkDiskCache>
#include <QQmlNetworkAccessManagerFactory>
#include <QStandardPaths>

// Gives every QML Image a persistent on-disk cache, so artwork is instant
// after the first load and survives restarts. Jellyfin image URLs include
// the image tag, so a changed image gets a new URL and never goes stale.
//
// Maps on apps' pages come from OpenStreetMap's own tile server. Its rules
// ask for a name that says who asks, and for keeping the pictures: so reely
// says it's reely, and takes a picture from the cache when it has one.
class TileFriendlyNam : public QNetworkAccessManager
{
public:
    using QNetworkAccessManager::QNetworkAccessManager;

protected:
    QNetworkReply *createRequest(Operation op, const QNetworkRequest &original, QIODevice *data) override
    {
        if (original.url().host() != QLatin1String("tile.openstreetmap.org"))
            return QNetworkAccessManager::createRequest(op, original, data);
        QNetworkRequest r(original);
        r.setRawHeader("User-Agent", "reely/" REEL_VERSION " (TV front end; https://github.com/TrisDel/reely)");
        r.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
        return QNetworkAccessManager::createRequest(op, r, data);
    }
};

class DiskCacheNamFactory : public QQmlNetworkAccessManagerFactory
{
public:
    QNetworkAccessManager *create(QObject *parent) override
    {
        auto *nam = new TileFriendlyNam(parent);
        auto *cache = new QNetworkDiskCache(nam);
        cache->setCacheDirectory(
            QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/images"));
        cache->setMaximumCacheSize(512LL * 1024 * 1024);
        nam->setCache(cache);
        return nam;
    }
};
