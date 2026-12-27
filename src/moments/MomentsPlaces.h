#pragma once

#include <QHash>
#include <QList>
#include <QString>

// The nearest place to a spot, without the internet: GeoNames' places with
// 1000 or more people (data/places.qz, CC BY 4.0), built into reely.
// For photos from a shared folder, which come with a spot but no name.
class MomentsPlaces
{
public:
    MomentsPlaces();                     // reads the list: about a second, so on a thread
    bool ok() const { return !m_lat.isEmpty(); }
    // The place within maxKm, and its country in English ("Belgium").
    bool nearest(double lat, double lon, QString &place, QString &country, double maxKm = 25) const;

private:
    static qint64 cell(int lat, int lon) { return qint64(lat + 90) * 400 + (lon + 180); }
    QList<float> m_lat, m_lon;
    QStringList m_name;
    QList<quint16> m_country;            // a QLocale::Territory
    QHash<qint64, QList<int>> m_cells;   // a degree by a degree
};
