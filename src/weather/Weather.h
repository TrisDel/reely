#pragma once

#include <QDateTime>
#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QNetworkReply;

// The weather app, QML singleton `Weather`: the places you picked and their
// forecast from Open-Meteo (open-meteo.com: free for non-commercial use, no
// account or key, data under CC BY 4.0, so its name is on the page). Only a
// place's position is sent, and what's typed when looking for a place.
//
// Kept in reely.conf: [weather] places (JSON), index, fahrenheit,
// onScreensaver.
class Weather : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // [{key, name, region, lat, lon}]
    Q_PROPERTY(QVariantList places READ places NOTIFY placesChanged)
    Q_PROPERTY(int index READ index WRITE setIndex NOTIFY placesChanged)   // the one shown
    // The shown place's: {temp, feels, wind, text, icon, day, hours: [{label,
    // icon, temp, rain}], days: [{label, icon, high, low, rain}]}; empty
    // while there's none yet.
    Q_PROPERTY(QVariantMap forecast READ forecast NOTIFY forecastChanged)
    Q_PROPERTY(QString error READ error NOTIFY forecastChanged)
    Q_PROPERTY(bool fahrenheit READ fahrenheit WRITE setFahrenheit NOTIFY placesChanged)
    Q_PROPERTY(bool onScreensaver READ onScreensaver WRITE setOnScreensaver NOTIFY placesChanged)

    // Looking for a place (the phone types here too, as in the other searches).
    Q_PROPERTY(bool searchActive MEMBER m_searchActive NOTIFY searchActiveChanged)
    Q_PROPERTY(bool searchOpen MEMBER m_searchOpen NOTIFY searchActiveChanged)
    Q_PROPERTY(QString searchText READ searchText NOTIFY searchChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchChanged)
    Q_PROPERTY(QString searchError READ searchError NOTIFY searchChanged)
    Q_PROPERTY(QVariantList results READ results NOTIFY searchChanged)

public:
    explicit Weather(QObject *parent = nullptr);

    QVariantList places() const { return m_places; }
    int index() const { return m_index; }
    void setIndex(int index);
    QVariantMap forecast() const { return m_forecasts.value(currentKey()).data; }
    QString error() const { return forecast().isEmpty() ? m_forecasts.value(currentKey()).error : QString(); }
    bool fahrenheit() const { return m_fahrenheit; }
    void setFahrenheit(bool on);
    bool onScreensaver() const { return m_onScreensaver; }
    void setOnScreensaver(bool on);

    // The shown place's forecast, unless it's from the last ten minutes.
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void search(const QString &text);
    Q_INVOKABLE void addPlace(const QVariantMap &place);   // and shows it
    Q_INVOKABLE void removePlace(int index);

    QString searchText() const { return m_searchText; }
    bool searching() const { return m_searchWait.isActive() || m_searchReply; }
    QString searchError() const { return m_searchError; }
    QVariantList results() const { return m_results; }

    // What Open-Meteo answered, as `forecast`. {} when it makes no sense.
    static QVariantMap parse(const QByteArray &json);
    static QString iconFor(int code, bool day);
    static QString kindFor(int code);
    static QVariantMap parseAir(const QByteArray &json);
    static QString textFor(int code, bool day);

signals:
    void placesChanged();
    void forecastChanged();
    void searchActiveChanged();
    void searchChanged();
    void searchSubmitted();      // the search key on the phone's keyboard

private:
    struct Kept { QVariantMap data; QDateTime at; QString error; bool busy = false; };
    QString currentKey() const { return m_places.value(m_index).toMap().value(QStringLiteral("key")).toString(); }
    void save();
    void ask();
    QNetworkReply *get(const QUrl &url);

    QNetworkAccessManager m_net;
    QVariantList m_places;
    int m_index = 0;
    bool m_fahrenheit = false, m_onScreensaver = true;
    QHash<QString, Kept> m_forecasts;

    bool m_searchActive = false, m_searchOpen = false;
    QString m_searchText, m_searchError;
    QTimer m_searchWait;
    QNetworkReply *m_searchReply = nullptr;
    QVariantList m_results;
};
