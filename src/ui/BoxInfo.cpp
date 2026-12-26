#include "BoxInfo.h"

#include <QCoreApplication>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QDir>
#include <QSettings>
#include <QStorageInfo>
#include <QSysInfo>

#ifdef REEL_WEB
#include "web/WebServer.h"
#endif

BoxInfo::BoxInfo(QObject *parent)
    : QObject(parent)
{
}

static bool isPrivate(const QHostAddress &a)
{
    const quint32 ip = a.toIPv4Address();
    return (ip >> 24) == 10 || (ip >> 20) == (172u << 4 | 1) || (ip >> 16) == (192u << 8 | 168);
}

QString BoxInfo::pickAddress()
{
    QString best;
    int bestScore = -1;
    for (const QNetworkInterface &nic : QNetworkInterface::allInterfaces()) {
        const auto flags = nic.flags();
        if (!(flags & QNetworkInterface::IsUp) || !(flags & QNetworkInterface::IsRunning)
            || (flags & QNetworkInterface::IsLoopBack))
            continue;
        const bool physical = nic.type() == QNetworkInterface::Ethernet || nic.type() == QNetworkInterface::Wifi;
        // Containers and VPNs (docker0, virbr0, tun0...) last.
        const bool virt = nic.name().startsWith(QLatin1String("docker")) || nic.name().startsWith(QLatin1String("virbr"))
                       || nic.name().startsWith(QLatin1String("br-")) || nic.name().startsWith(QLatin1String("veth"));
        for (const QNetworkAddressEntry &entry : nic.addressEntries()) {
            const QHostAddress a = entry.ip();
            if (a.protocol() != QAbstractSocket::IPv4Protocol || a.isLoopback() || a.isLinkLocal())
                continue;
            const int score = (physical ? 4 : 0) + (isPrivate(a) ? 2 : 0) + (virt ? 0 : 1);
            if (score > bestScore) {
                bestScore = score;
                best = a.toString();
            }
        }
    }
    return best;
}

QString BoxInfo::webUrl() const
{
    QSettings s;
    if (!s.value(QStringLiteral("web/enabled"), true).toBool())
        return {};
    const QString address = pickAddress();
    if (address.isEmpty())
        return {};
    const int port = s.value(QStringLiteral("web/port"), 8080).toInt();
    return QStringLiteral("http://%1:%2/").arg(address).arg(port);
}

bool BoxInfo::introEnabled() const
{
    if (QCoreApplication::arguments().contains(QStringLiteral("--no-intro")))
        return false;
    return QSettings().value(QStringLiteral("display/intro"), true).toBool();
}

QString BoxInfo::webUser() const
{
    return QSettings().value(QStringLiteral("web/user"), QStringLiteral("reely")).toString();
}

QString BoxInfo::webPassword() const
{
    return QSettings().value(QStringLiteral("web/password"), QStringLiteral("reely")).toString();
}

QString BoxInfo::hostName() const
{
    return QSysInfo::machineHostName();
}

double BoxInfo::freeGigabytes() const
{
    return QStorageInfo(QDir::homePath()).bytesAvailable() / 1e9;
}

QString BoxInfo::newWebPassword()
{
    // Letters and digits that can't be mistaken for each other on a TV
    // (no 0/o, 1/l/i), as reely-setup makes them.
    static const QString chars = QStringLiteral("abcdefghjkmnpqrstuvwxyz23456789");
    QString password;
    for (int i = 0; i < 12; ++i)
        password += chars.at(int(QRandomGenerator::system()->bounded(quint32(chars.size()))));
    QSettings s;
    s.setValue(QStringLiteral("web/password"), password);
    s.remove(QStringLiteral("phones"));
    s.sync();
#ifdef REEL_WEB
    WebServer::reloadLogin();
#endif
    qInfo("reely: a new web password was made on the TV; remembered phones are signed out");
    return password;
}

QString BoxInfo::pairingCode()
{
#ifdef REEL_WEB
    return WebServer::newPairingCode();
#else
    return {};
#endif
}

void BoxInfo::dropPairingCode()
{
#ifdef REEL_WEB
    WebServer::dropPairingCode();
#endif
}
