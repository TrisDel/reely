#include "Weather.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkReply>
#include <QSettings>
#include <QUrlQuery>
#include <cmath>

namespace {
constexpr int kFreshSeconds = 600;
constexpr int kHours = 8;

// Both addresses in one for tests.
QString site(const char *real)
{
    const QByteArray test = qgetenv("REEL_WEATHER_API");
    return test.isEmpty() ? QString::fromLatin1(real) : QString::fromUtf8(test);
}

int whole(const QJsonValue &v) { return int(std::lround(v.toDouble())); }
} // namespace

Weather::Weather(QObject *parent)
    : QObject(parent)
{
    const QSettings s;
    for (const QJsonValue &v : QJsonDocument::fromJson(s.value(QStringLiteral("weather/places")).toString().toUtf8()).array()) {
        const QVariantMap p = v.toObject().toVariantMap();
        if (!p.value(QStringLiteral("name")).toString().isEmpty() && p.contains(QStringLiteral("lat")) && p.contains(QStringLiteral("lon")))
            m_places.append(p);
    }
    m_index = qBound(0, s.value(QStringLiteral("weather/index")).toInt(), std::max(0, int(m_places.size()) - 1));
    m_fahrenheit = s.value(QStringLiteral("weather/fahrenheit"), false).toBool();
    m_onScreensaver = s.value(QStringLiteral("weather/onScreensaver"), true).toBool();
    m_searchWait.setSingleShot(true);
    m_searchWait.setInterval(350);
    connect(&m_searchWait, &QTimer::timeout, this, &Weather::ask);
}

void Weather::save()
{
    QSettings s;
    s.setValue(QStringLiteral("weather/places"),
               QString::fromUtf8(QJsonDocument(QJsonArray::fromVariantList(m_places)).toJson(QJsonDocument::Compact)));
    s.setValue(QStringLiteral("weather/index"), m_index);
    s.setValue(QStringLiteral("weather/fahrenheit"), m_fahrenheit);
    s.setValue(QStringLiteral("weather/onScreensaver"), m_onScreensaver);
}

void Weather::setIndex(int index)
{
    if (index < 0 || index >= m_places.size() || index == m_index)
        return;
    m_index = index;
    save();
    emit placesChanged();
    emit forecastChanged();
    refresh();
}

void Weather::setFahrenheit(bool on)
{
    if (on == m_fahrenheit)
        return;
    m_fahrenheit = on;
    m_forecasts.clear();                 // the answers come in one or the other
    save();
    emit placesChanged();
    emit forecastChanged();
    refresh();
}

void Weather::setOnScreensaver(bool on)
{
    m_onScreensaver = on;
    save();
    emit placesChanged();
}

QNetworkReply *Weather::get(const QUrl &url)
{
    QNetworkRequest r(url);
    r.setTransferTimeout(12000);
    return m_net.get(r);
}

void Weather::refresh()
{
    const QString key = currentKey();
    if (key.isEmpty())
        return;
    Kept &kept = m_forecasts[key];
    if (kept.busy || (kept.at.isValid() && kept.at.secsTo(QDateTime::currentDateTimeUtc()) < kFreshSeconds))
        return;
    kept.busy = true;
    const QVariantMap place = m_places.value(m_index).toMap();
    QUrl url(site("https://api.open-meteo.com") + QStringLiteral("/v1/forecast"));
    QUrlQuery q{{"latitude", QString::number(place.value(QStringLiteral("lat")).toDouble(), 'f', 4)},
                {"longitude", QString::number(place.value(QStringLiteral("lon")).toDouble(), 'f', 4)},
                {"current", "temperature_2m,apparent_temperature,weather_code,is_day,wind_speed_10m"},
                {"hourly", "temperature_2m,weather_code,is_day,precipitation_probability"},
                {"daily", "weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"},
                {"timezone", "auto"}, {"forecast_days", "7"}};
    if (m_fahrenheit) {
        q.addQueryItem(QStringLiteral("temperature_unit"), QStringLiteral("fahrenheit"));
        q.addQueryItem(QStringLiteral("wind_speed_unit"), QStringLiteral("mph"));
    }
    url.setQuery(q);
    QNetworkReply *reply = get(url);
    const bool fahrenheit = m_fahrenheit;
    connect(reply, &QNetworkReply::finished, this, [this, reply, key, fahrenheit] {
        reply->deleteLater();
        if (fahrenheit != m_fahrenheit)
            return;                      // asked before the switch
        Kept &k = m_forecasts[key];
        k.busy = false;
        const QVariantMap data = reply->error() == QNetworkReply::NoError ? parse(reply->readAll()) : QVariantMap();
        if (data.isEmpty()) {            // what was there stays; the next look asks again
            qWarning("reely: weather: %s", qPrintable(reply->error() == QNetworkReply::NoError
                                                          ? QStringLiteral("an answer without a forecast") : reply->errorString()));
            k.error = tr("Couldn't get the weather. Is the box online?");
            // Hours old is worse than none.
            if (k.at.isValid() && k.at.secsTo(QDateTime::currentDateTimeUtc()) > 3 * 3600)
                k.data.clear();
        } else {
            k.data = data;
            k.at = QDateTime::currentDateTimeUtc();
            k.error.clear();
        }
        if (key == currentKey())
            emit forecastChanged();
    });
}

QVariantMap Weather::parse(const QByteArray &json)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    const QJsonObject now = o.value(QStringLiteral("current")).toObject(), h = o.value(QStringLiteral("hourly")).toObject(),
                      d = o.value(QStringLiteral("daily")).toObject();
    const QString time = now.value(QStringLiteral("time")).toString();   // the place's own clock
    if (time.size() < 13 || !now.value(QStringLiteral("temperature_2m")).isDouble())
        return {};
    const auto at = [](const QJsonObject &from, const char *key, qsizetype i) { return from.value(QLatin1String(key)).toArray().at(i); };
    const int code = now.value(QStringLiteral("weather_code")).toInt();
    const bool day = now.value(QStringLiteral("is_day")).toInt(1) != 0;
    const QString windUnit = o.value(QStringLiteral("current_units")).toObject().value(QStringLiteral("wind_speed_10m")).toString();
    QVariantMap out{{"temp", whole(now.value(QStringLiteral("temperature_2m")))},
                    {"feels", whole(now.value(QStringLiteral("apparent_temperature")))},
                    {"wind", QStringLiteral("%1 %2").arg(whole(now.value(QStringLiteral("wind_speed_10m")))).arg(windUnit == QLatin1String("mp/h") ? QStringLiteral("mph") : windUnit)},
                    {"text", textFor(code, day)}, {"icon", iconFor(code, day)}, {"day", day}};

    QVariantList hours;
    const QJsonArray times = h.value(QStringLiteral("time")).toArray();
    for (qsizetype i = 0; i < times.size() && hours.size() < kHours; ++i) {
        const QString t = times[i].toString();
        if (t.left(13) < time.left(13))
            continue;
        const bool first = hours.isEmpty();
        hours.append(QVariantMap{{"label", first ? tr("Now") : t.mid(11, 5)},
                                 {"icon", first ? out.value(QStringLiteral("icon")).toString()
                                                : iconFor(at(h, "weather_code", i).toInt(), at(h, "is_day", i).toInt(1) != 0)},
                                 {"temp", first ? out.value(QStringLiteral("temp")).toInt() : whole(at(h, "temperature_2m", i))},
                                 {"rain", at(h, "precipitation_probability", i).toInt()}});
    }
    out.insert(QStringLiteral("hours"), hours);

    QVariantList days;
    const QJsonArray dates = d.value(QStringLiteral("time")).toArray();
    for (qsizetype i = 0; i < dates.size() && i < 7; ++i) {
        const QDate date = QDate::fromString(dates[i].toString(), Qt::ISODate);
        if (dates[i].toString() < time.left(10))
            continue;
        days.append(QVariantMap{{"label", days.isEmpty() ? tr("Today") : QLocale().dayName(date.dayOfWeek(), QLocale::ShortFormat)},
                                {"icon", iconFor(at(d, "weather_code", i).toInt(), true)},
                                {"high", whole(at(d, "temperature_2m_max", i))}, {"low", whole(at(d, "temperature_2m_min", i))},
                                {"rain", at(d, "precipitation_probability_max", i).toInt()}});
    }
    out.insert(QStringLiteral("days"), days);
    return out;
}

// WMO weather codes, as Open-Meteo documents them.
QString Weather::iconFor(int code, bool day)
{
    if (code <= 1) return day ? QStringLiteral("sun") : QStringLiteral("moon");
    if (code == 2) return day ? QStringLiteral("partly") : QStringLiteral("partly-night");
    if (code == 3) return QStringLiteral("cloud");
    if (code <= 48) return QStringLiteral("fog");
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return QStringLiteral("snow");
    if (code >= 95) return QStringLiteral("storm");
    return QStringLiteral("rain");
}

QString Weather::textFor(int code, bool day)
{
    switch (code) {
    case 0: return day ? tr("Sunny") : tr("Clear");
    case 1: return day ? tr("Mostly sunny") : tr("Mostly clear");
    case 2: return tr("Partly cloudy");
    case 3: return tr("Cloudy");
    case 45: case 48: return tr("Fog");
    case 51: case 53: case 55: return tr("Drizzle");
    case 56: case 57: case 66: case 67: return tr("Freezing rain");
    case 61: return tr("Light rain");
    case 63: return tr("Rain");
    case 65: return tr("Heavy rain");
    case 71: return tr("Light snow");
    case 73: case 77: return tr("Snow");
    case 75: return tr("Heavy snow");
    case 80: case 81: return tr("Showers");
    case 82: return tr("Heavy showers");
    case 85: case 86: return tr("Snow showers");
    case 95: return tr("Thunderstorm");
    case 96: case 99: return tr("Thunderstorm with hail");
    }
    return {};
}

// ---------------------------------------------------------------------------
// Places

void Weather::search(const QString &text)
{
    m_searchText = text;
    m_searchError.clear();
    if (m_searchReply) {
        QNetworkReply *old = m_searchReply;
        m_searchReply = nullptr;
        old->abort();
    }
    if (text.trimmed().size() < 2) {     // one letter finds nothing
        m_searchWait.stop();
        m_results.clear();
    } else {
        m_searchWait.start();
    }
    emit searchChanged();
}

void Weather::ask()
{
    QUrl url(site("https://geocoding-api.open-meteo.com") + QStringLiteral("/v1/search"));
    url.setQuery(QUrlQuery{{"name", QString::fromLatin1(QUrl::toPercentEncoding(m_searchText.trimmed()))},
                           {"count", "8"}, {"language", "en"}, {"format", "json"}});
    QNetworkReply *reply = m_searchReply = get(url);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (reply != m_searchReply)
            return;                      // typed on meanwhile
        m_searchReply = nullptr;
        m_results.clear();
        if (reply->error() != QNetworkReply::NoError)
            m_searchError = tr("Couldn't search for places. Is the box online?");
        for (const QJsonValue &v : QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("results")).toArray()) {
            const QJsonObject p = v.toObject();
            if (!p.value(QStringLiteral("latitude")).isDouble() || !p.value(QStringLiteral("longitude")).isDouble())
                continue;
            QStringList region{p.value(QStringLiteral("admin1")).toString(), p.value(QStringLiteral("country")).toString()};
            region.removeAll(QString());
            region.removeDuplicates();
            m_results.append(QVariantMap{{"key", QString::number(p.value(QStringLiteral("id")).toInteger())},
                                         {"name", p.value(QStringLiteral("name")).toString()}, {"region", region.join(QStringLiteral(", "))},
                                         {"lat", p.value(QStringLiteral("latitude")).toDouble()},
                                         {"lon", p.value(QStringLiteral("longitude")).toDouble()}});
        }
        emit searchChanged();
    });
}

void Weather::addPlace(const QVariantMap &place)
{
    const QString key = place.value(QStringLiteral("key")).toString();
    if (key.isEmpty())
        return;
    int at = -1;
    for (qsizetype i = 0; i < m_places.size(); ++i)
        if (m_places[i].toMap().value(QStringLiteral("key")).toString() == key)
            at = int(i);
    if (at < 0) {
        m_places.append(place);
        at = int(m_places.size()) - 1;
    }
    m_index = at;
    save();
    emit placesChanged();
    emit forecastChanged();
    refresh();
}

void Weather::removePlace(int index)
{
    if (index < 0 || index >= m_places.size())
        return;
    m_forecasts.remove(m_places.takeAt(index).toMap().value(QStringLiteral("key")).toString());
    if (m_index > index || m_index >= m_places.size())
        m_index = std::max(0, m_index - 1);
    save();
    emit placesChanged();
    emit forecastChanged();
    refresh();
}
