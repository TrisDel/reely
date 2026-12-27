// The weather app against tests/fake_weather.py: finding places, keeping
// them, the forecast in the place's own time, °F, and being offline.
#include <QProcess>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

#include "weather/Weather.h"

class TestWeather : public QObject
{
    Q_OBJECT
    QProcess m_site;
    QString m_log;
    QByteArray m_url;

    static QVariantMap find(Weather &w, const QString &text, int n = 0)
    {
        w.search(text);
        return QTest::qWaitFor([&] { return !w.searching(); }, 4000) ? w.results().value(n).toMap() : QVariantMap();
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("reely-test-weather");   // settings of its own: tests run side by side
        m_site.start("python3", {QStringLiteral(REEL_TEST_DIR "/fake_weather.py")});
        QVERIFY(m_site.waitForReadyRead(5000));
        m_url = "http://127.0.0.1:" + m_site.readLine().trimmed().mid(5);
        connect(&m_site, &QProcess::readyReadStandardOutput, this, [this] { m_log += QString::fromUtf8(m_site.readAllStandardOutput()); });
    }
    void init() { qputenv("REEL_WEATHER_API", m_url); QSettings().clear(); m_log.clear(); }
    void cleanupTestCase() { m_site.kill(); m_site.waitForFinished(); }

    void findsPlaces()
    {
        Weather w;
        QVERIFY(w.places().isEmpty());
        w.search("a");
        QVERIFY(!w.searching());                       // too short to ask
        w.search("ams");
        w.search("amster");                            // typed on: asked once
        QTRY_COMPARE(w.results().size(), 2);
        QCOMPARE(m_log.count("/v1/search"), 1);
        QCOMPARE(w.results().at(1).toMap().value("region").toString(), QStringLiteral("New York, United States"));
        QCOMPARE(find(w, "istanbul").value("region").toString(), QStringLiteral("Istanbul, Türkiye"));
        QVERIFY(find(w, "nowhere").isEmpty());
        QVERIFY(w.searchError().isEmpty());
        find(w, "são & co");
        QVERIFY2(m_log.contains("\"name\": \"são & co\""), qPrintable(m_log));
    }

    void showsAndKeeps()
    {
        {
            Weather w;
            w.addPlace(find(w, "ams"));
            QTRY_VERIFY(!w.forecast().isEmpty());
            const QVariantMap f = w.forecast();
            QCOMPARE(f.value("temp").toInt(), 14);
            QCOMPARE(f.value("feels").toInt(), 12);
            QCOMPARE(f.value("wind").toString(), QStringLiteral("18 km/h"));
            QCOMPARE(f.value("text").toString(), QStringLiteral("Partly cloudy"));
            const QVariantList hours = f.value("hours").toList(), days = f.value("days").toList();
            QCOMPARE(hours.size(), 8);
            QCOMPARE(hours[0].toMap().value("label").toString(), QStringLiteral("Now"));
            QCOMPARE(hours[1].toMap().value("label").toString(), QStringLiteral("15:00"));
            QCOMPARE(days.size(), 7);
            QCOMPARE(days[0].toMap().value("label").toString(), QStringLiteral("Today"));
            // More about today.
            QCOMPARE(f.value("kind").toString(), QStringLiteral("partly"));
            QCOMPARE(f.value("humidity").toInt(), 87);
            QCOMPARE(f.value("dew").toInt(), 9);
            QCOMPARE(f.value("windFromText").toString(), QStringLiteral("from the south-west"));
            QCOMPARE(f.value("gusts").toString(), QStringLiteral("42 km/h"));
            QCOMPARE(f.value("uvText").toString(), QStringLiteral("Low"));
            QCOMPARE(f.value("pressure").toInt(), 1009);
            QCOMPARE(f.value("pressureText").toString(), QStringLiteral("Falling: rain or wind is likely"));
            QCOMPARE(f.value("visibility").toString(), QStringLiteral("More than 10 km"));
            QCOMPARE(f.value("sunrise").toString(), QStringLiteral("08:49"));
            QCOMPARE(f.value("daylight").toString(), QStringLiteral("7 hours 47 minutes of daylight"));
            QVERIFY(f.value("sunAt").toDouble() > 0.65 && f.value("sunAt").toDouble() < 0.75);
            QCOMPARE(f.value("soon").toList().size(), 8);
            QCOMPARE(f.value("soonText").toString(), QStringLiteral("Rain starts around 15:15"));
            QCOMPARE(f.value("high").toInt(), 14);
            const double moon = f.value("moon").toDouble();
            QVERIFY(moon >= 0 && moon < 1);
            QTRY_COMPARE(w.forecast().value("air").toMap().value("text").toString(), QStringLiteral("Good"));
            QCOMPARE(days[1].toMap().value("label").toString(), QLocale().dayName(6, QLocale::ShortFormat));
            w.refresh();
            QTest::qWait(150);
            QCOMPARE(m_log.count("/v1/forecast"), 1);  // still fresh
            w.addPlace(find(w, "ist"));
            QCOMPARE(w.index(), 1);
            QTRY_COMPARE(w.forecast().value("temp").toInt(), 9);
            w.addPlace(find(w, "ams"));                // there already
            QCOMPARE(w.places().size(), 2);
            QCOMPARE(w.index(), 0);
            w.setFahrenheit(true);
            QTRY_COMPARE(w.forecast().value("temp").toInt(), 58);
            QCOMPARE(w.forecast().value("wind").toString(), QStringLiteral("18 mph"));
            w.setOnScreensaver(false);
            w.setIndex(1);
        }
        Weather again;                                 // after a restart
        QCOMPARE(again.places().size(), 2);
        QCOMPARE(again.index(), 1);
        QVERIFY(again.fahrenheit() && !again.onScreensaver());
        again.removePlace(1);
        QCOMPARE(again.index(), 0);
        again.removePlace(0);
        QVERIFY(again.places().isEmpty() && again.forecast().isEmpty());
        again.refresh();
    }

    void offline()
    {
        qputenv("REEL_WEATHER_API", "http://127.0.0.1:9");
        Weather w;
        w.addPlace({{"key", "1"}, {"name", "Amsterdam"}, {"lat", 52.3}, {"lon", 4.8}});
        QTRY_VERIFY(!w.error().isEmpty());
        w.search("ams");
        QTRY_VERIFY(!w.searchError().isEmpty());
        qputenv("REEL_WEATHER_API", m_url);
        w.refresh();                                   // back online: asks at once
        QTRY_VERIFY(!w.forecast().isEmpty());
        QVERIFY(w.error().isEmpty());
    }

    void allKinds()
    {
        for (int code : {0, 1, 2, 3, 45, 48, 51, 53, 55, 56, 57, 61, 63, 65, 66, 67, 71, 73, 75, 77, 80, 81, 82, 85, 86, 95, 96, 99})
            QVERIFY2(!Weather::textFor(code, true).isEmpty() && !Weather::iconFor(code, false).isEmpty(), qPrintable(QString::number(code)));
        QCOMPARE(Weather::iconFor(0, false), QStringLiteral("moon"));
        QCOMPARE(Weather::iconFor(86, true), QStringLiteral("snow"));
        QVERIFY(Weather::parse("nonsense").isEmpty());
        QVERIFY(Weather::parse(R"({"current":{"time":"2026-12-25T14:15"}})").isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestWeather)
#include "test_weather.moc"
