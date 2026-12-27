// Moments against a stand-in Immich (fake_immich.py): signing in, the
// timeline in both of Immich's answers, trips, near-copies, people, albums.
#include "moments/Moments.h"

#include <QProcess>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

class TestMoments : public QObject
{
    Q_OBJECT
    QProcess m_immich;
    QString m_at;

    void start(bool old)
    {
        m_immich.kill();
        m_immich.waitForFinished();
        QStringList args{QStringLiteral(REEL_TEST_DIR "/fake_immich.py")};
        if (old)
            args << QStringLiteral("--old");
        m_immich.start(QStandardPaths::findExecutable("python3"), args);
        QVERIFY(m_immich.waitForReadyRead(10000));
        m_at = "127.0.0.1:" + QString::fromUtf8(m_immich.readLine().trimmed().split(' ').last());
    }
    static QVariantMap find(const QVariantList &list, const QString &title)
    {
        for (const QVariant &v : list)
            if (v.toMap().value("title").toString() == title)
                return v.toMap();
        return {};
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().remove("moments");
        if (QStandardPaths::findExecutable("python3").isEmpty())
            QSKIP("no Python here");
    }
    void cleanupTestCase() { m_immich.kill(); m_immich.waitForFinished(); }

    void signInAndRead_data()
    {
        QTest::addColumn<bool>("old");
        QTest::newRow("Immich now") << false;
        QTest::newRow("Immich before 1.133") << true;
    }
    void signInAndRead()
    {
        QFETCH(bool, old);
        start(old);
        Moments m;
        m.signOut();
        QSignalSpy failed(&m, &Moments::signInFailed);
        m.signIn(m_at, "test@example.org", "wrong");
        QTRY_COMPARE(failed.size(), 1);
        QVERIFY(failed[0][0].toString().contains("isn't right"));
        QVERIFY(!m.signedIn());

        m.signIn(m_at, "test@example.org", "reely");
        QTRY_VERIFY(m.signedIn());
        QCOMPARE(m.server(), "http://" + m_at);
        QCOMPARE(m.userName(), QStringLiteral("Sam"));
        QTRY_VERIFY_WITH_TIMEOUT(!m.busy() && m.count() > 500, 30000);
        QCOMPARE(m.error(), QString());

        // Trips: away from home (Utrecht), the newest first.
        const QVariantMap garda = find(m.trips(), "Riva del Garda"), beach = find(m.trips(), "Zandvoort");
        QVERIFY2(!garda.isEmpty(), qPrintable(QString::number(m.trips().size())));
        QCOMPARE(garda["days"].toInt(), 6);
        QVERIFY2(garda["sub"].toString().startsWith("Italy · 6 days · 3"), qPrintable(garda["sub"].toString()));   // and some at home on those days
        QCOMPARE(beach["sub"].toString(), QStringLiteral("Netherlands · 1 day · 12 photos"));   // 14, of which 3 are one
        QCOMPARE(m.trips().size(), 2);
        // On this day: the years before, at home.
        QCOMPARE(m.onThisDay().size(), 3);
        QCOMPARE(m.onThisDay()[0].toMap()["title"].toString(), QStringLiteral("1 year ago"));
        QCOMPARE(m.people().size(), 2);                                                      // without the one with no name
        QCOMPARE(m.albums().value(0).toMap()["title"].toString(), QStringLiteral("Lake Garda"));
        QVERIFY(m.months().value(0).toMap()["title"].toString().endsWith(QString::number(QDate::currentDate().year())));

        // Near-copies come back when asked.
        const int shown = m.count();
        m.setHideSimilar(false);
        QCOMPARE(find(m.trips(), "Zandvoort")["sub"].toString(), QStringLiteral("Netherlands · 1 day · 14 photos"));
        m.setHideSimilar(true);
        QCOMPARE(m.count(), shown);

        // A trip, day by day.
        QSignalSpy ready(&m, &Moments::listReady);
        m.list("trip", garda["key"].toString());
        QTRY_COMPARE(ready.size(), 1);
        const QVariantMap trip = ready[0][2].toMap();
        QCOMPARE(trip["days"].toList().size(), 6);
        QVERIFY(trip["days"].toList()[1].toMap()["title"].toString().endsWith("· Malcesine"));
        QVERIFY(trip["items"].toList().size() >= 36);
        const QVariantMap first = trip["items"].toList()[0].toMap();
        QVERIFY(first["thumb"].toString().startsWith("image://moments/"));
        // A person and an album: Immich says which.
        m.list("person", m.people()[0].toMap()["id"].toString());
        QTRY_COMPARE(ready.size(), 2);
        QVERIFY(ready[1][2].toMap()["items"].toList().size() > 100);
        m.list("album", m.albums()[0].toMap()["id"].toString());
        QTRY_COMPARE(ready.size(), 3);
        QCOMPARE(ready[2][2].toMap()["items"].toList().size(), 36);
        // What's known about one.
        QSignalSpy details(&m, &Moments::detailsReady);
        m.details(first["id"].toString());
        QTRY_COMPARE(details.size(), 1);
        QCOMPARE(details[0][1].toMap()["camera"].toString(), QStringLiteral("Google Pixel 8"));
        QVERIFY(details[0][1].toMap()["people"].toString().contains("Emma"));
        QVERIFY(m.videoUrl("x").endsWith("/api/assets/x/video/playback"));

        // Kept: the next start has it all at once, and signing out forgets it.
        {
            Moments again;
            QCOMPARE(again.count(), m.count());
            QCOMPARE(again.trips().size(), 2);
        }
        m.signOut();
        QVERIFY(!m.signedIn());
        Moments after;
        QCOMPARE(after.count(), 0);
    }

    // Typed without the port: Immich's own.
    void address()
    {
        Moments m;
        m.signIn("photos.example", "a", "b");
        QCOMPARE(m.server(), QStringLiteral("http://photos.example:2283"));
        m.signIn("https://photos.example.org/", "a", "b");
        QCOMPARE(m.server(), QStringLiteral("https://photos.example.org"));
    }
};

QTEST_MAIN(TestMoments)
#include "test_moments.moc"
