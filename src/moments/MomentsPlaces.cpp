#include "MomentsPlaces.h"

#include <QFile>
#include <QLocale>
#include <QtMath>


MomentsPlaces::MomentsPlaces()
{
    // REEL_PLACES: the file itself, for the tests.
    QFile f(qEnvironmentVariable("REEL_PLACES", QStringLiteral(":/data/places.qz")));
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QByteArray all = qUncompress(f.readAll());
    QHash<QByteArray, quint16> countries;
    for (const QByteArray &line : all.split('\n')) {
        const QList<QByteArray> p = line.split('\t');
        if (p.size() != 4)
            continue;
        bool a = false, b = false;
        const float lat = p[0].toFloat(&a), lon = p[1].toFloat(&b);
        if (!a || !b)
            continue;
        auto c = countries.constFind(p[3]);
        if (c == countries.cend())
            c = countries.insert(p[3], quint16(QLocale::codeToTerritory(QString::fromLatin1(p[3]))));
        m_cells[cell(qFloor(lat), qFloor(lon))] << int(m_lat.size());
        m_lat << lat;
        m_lon << lon;
        m_name << QString::fromUtf8(p[2]);
        m_country << *c;
    }
}

bool MomentsPlaces::nearest(double lat, double lon, QString &place, QString &country, double maxKm) const
{
    int best = -1;
    double bestKm = maxKm;
    const int la = qFloor(lat), lo = qFloor(lon);
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
            const int x = ((lo + dx + 180) % 360 + 360) % 360 - 180;
            for (const int i : m_cells.value(cell(la + dy, x))) {
                // Near enough for 25 km: the earth as flat, east-west shrunk by the latitude.
                const double ky = (m_lat[i] - lat) * 111.2;
                double dlon = m_lon[i] - lon;
                if (dlon > 180) dlon -= 360;
                if (dlon < -180) dlon += 360;
                const double kx = dlon * 111.2 * qCos(qDegreesToRadians(lat));
                if (const double km = qSqrt(kx * kx + ky * ky); km < bestKm)
                    bestKm = km, best = i;
            }
        }
    if (best < 0)
        return false;
    place = m_name[best];
    const auto t = QLocale::Territory(m_country[best]);
    country = t == QLocale::AnyTerritory ? QString() : QLocale::territoryToString(t);
    return true;
}
