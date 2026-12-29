// Moments against a stand-in Immich (fake_immich.py): signing in, the
// timeline in both of Immich's answers, trips, near-copies, people, albums.
#include "moments/Moments.h"
#include "moments/MomentsFolder.h"

#include "moments/MomentsPlaces.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QtEndian>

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

    void start(bool old, const QString &known = {}, bool oauthOnly = false)
    {
        m_immich.kill();
        m_immich.waitForFinished();
        QStringList args{QStringLiteral(REEL_TEST_DIR "/fake_immich.py")};
        if (old)
            args << QStringLiteral("--old");
        if (!known.isEmpty())
            args << QStringLiteral("--known") << known;
        if (oauthOnly)
            args << QStringLiteral("--oauth-only");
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


    // A JPEG with EXIF: when, where and which camera (little-endian TIFF).
    static QByteArray jpeg(const QColor &colour, int w, int h, const QString &taken, double lat = 0, double lon = 0)
    {
        QImage image(w, h, QImage::Format_RGB32);
        image.fill(colour);
        for (int x = 0; x < w / 2; ++x)
            for (int y = 0; y < h / 3; ++y)
                image.setPixelColor(x, y, Qt::white);
        QByteArray plain;
        QBuffer b(&plain);
        b.open(QIODevice::WriteOnly);
        image.save(&b, "JPEG", 90);
        QByteArray t("II*\0", 4);
        const auto u16 = [&](quint16 v) { t.append(char(v & 0xff)).append(char(v >> 8)); };
        const auto u32 = [&](quint32 v) { u16(quint16(v & 0xffff)); u16(quint16(v >> 16)); };
        // IFD0 at 8: Make, Model, ExifIFD, GPS. Data after the IFDs.
        const QByteArray make("Google\0", 7), model("Pixel 8\0", 8), date = (taken + QChar(0)).toLatin1();
        const quint32 ifd0 = 8, exif = ifd0 + 2 + 4 * 12 + 4, gps = exif + 2 + 12 + 4, data = gps + 2 + 4 * 12 + 4;
        quint32 at = data;
        u32(ifd0);
        u16(4);
        u16(0x010F); u16(2); u32(make.size()); u32(at); at += make.size();
        u16(0x0110); u16(2); u32(model.size()); u32(at); at += model.size();
        u16(0x8769); u16(4); u32(1); u32(exif);
        u16(0x8825); u16(4); u32(1); u32(gps);
        u32(0);
        u16(1);
        u16(0x9003); u16(2); u32(date.size()); u32(at); at += date.size();
        u32(0);
        u16(4);
        u16(1); u16(2); u32(2); t.append(lat < 0 ? "S\0\0\0" : "N\0\0\0", 4);
        u16(2); u16(5); u32(3); u32(at); const quint32 latAt = at; at += 24;
        u16(3); u16(2); u32(2); t.append(lon < 0 ? "W\0\0\0" : "E\0\0\0", 4);
        u16(4); u16(5); u32(3); u32(at); const quint32 lonAt = at; at += 24;
        u32(0);
        t.append(make).append(model).append(date);
        Q_UNUSED(latAt) Q_UNUSED(lonAt)
        for (const double v : {qAbs(lat), qAbs(lon)}) {
            const int deg = int(v), min = int((v - deg) * 60);
            const double sec = ((v - deg) * 60 - min) * 60;
            u32(quint32(deg)); u32(1); u32(quint32(min)); u32(1); u32(quint32(sec * 1000)); u32(1000);
        }
        QByteArray app1("\xFF\xE1", 2);
        const QByteArray body = QByteArray("Exif\0\0", 6) + t;
        app1.append(char((body.size() + 2) >> 8)).append(char((body.size() + 2) & 0xff)).append(body);
        return plain.left(2) + app1 + plain.mid(2);
    }
    static void write(const QString &path, const QByteArray &bytes)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(bytes);
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().remove("moments");
        QDir(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/reely/moments").removeRecursively();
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
        // The first from Italy (photos at home can be on those days too,
        // depending on today's date).
        QVariantMap first;
        for (const QVariant &item : trip["items"].toList())
            if (first.isEmpty() && item.toMap()["place"].toString().endsWith("Italy"))
                first = item.toMap();
        QVERIFY(!first.isEmpty());
        QVERIFY(first["thumb"].toString().startsWith("image://moments/"));
        // A person and an album: Immich says which.
        m.list("person", m.people()[0].toMap()["id"].toString());
        QTRY_COMPARE(ready.size(), 2);
        // Emma is in 295 (the stand-in answers 100 at a time): every page is
        // read, and the newest comes first.
        const QVariantList emma = ready[1][2].toMap()["items"].toList();
        QCOMPARE(emma.size(), 295);
        const QVariantList months = ready[1][2].toMap()["days"].toList();
        QVERIFY(months.first().toMap()["title"].toString().right(4) > months.last().toMap()["title"].toString().right(4));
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


    // What a file says about itself.
    void readsFiles()
    {
        const MomentsFolder::Exif e = MomentsFolder::readExif(jpeg(Qt::blue, 200, 150, "2026:08:04 10:30:00", 45.88, 10.84));
        QCOMPARE(e.taken, QDateTime(QDate(2026, 8, 4), QTime(10, 30)));
        QVERIFY(e.located);
        QVERIFY(qAbs(e.lat - 45.88) < 0.001 && qAbs(e.lon - 10.84) < 0.001);
        QCOMPARE(e.camera, QStringLiteral("Google Pixel 8"));
        QVERIFY(!MomentsFolder::readExif("not a photo").taken.isValid());
        // A movie header: mvhd (when, how long) and ©xyz (where).
        QByteArray mvhd(8 + 100, 0);
        qToBigEndian<quint32>(108, mvhd.data());
        mvhd.replace(4, 4, "mvhd");
        qToBigEndian<quint32>(quint32(QDateTime(QDate(2026, 8, 4), QTime(8, 0), QTimeZone::UTC).toSecsSinceEpoch() + 2082844800LL), mvhd.data() + 12);
        qToBigEndian<quint32>(1000, mvhd.data() + 20);
        qToBigEndian<quint32>(75000, mvhd.data() + 24);
        const QByteArray where = QByteArray("\0\x12\x15\xc7", 4) + "+45.8800+010.8400/";
        QByteArray xyz(8, 0);
        qToBigEndian<quint32>(quint32(8 + where.size()), xyz.data());
        xyz.replace(4, 4, QByteArray("\xA9xyz", 4));
        xyz += where;
        QByteArray udta(8, 0);
        qToBigEndian<quint32>(quint32(8 + xyz.size()), udta.data());
        udta.replace(4, 4, "udta");
        udta += xyz;
        QByteArray moov(8, 0);
        qToBigEndian<quint32>(quint32(8 + mvhd.size() + udta.size()), moov.data());
        moov.replace(4, 4, "moov");
        moov += mvhd + udta;
        QTemporaryDir d;
        write(d.filePath("v.mp4"), QByteArray("\0\0\0\x10" "ftypisom\0\0\0\0", 16) + moov);
        const MomentsFolder::Movie m = MomentsFolder::readMovie(d.filePath("v.mp4"));
        QCOMPARE(m.made, QDateTime(QDate(2026, 8, 4), QTime(8, 0), QTimeZone::UTC));
        QCOMPARE(m.seconds, 75);
        QVERIFY(m.located && qAbs(m.lat - 45.88) < 0.001);
    }

    // A shared folder: copies shown once, and what Immich has already left out.
    void sharedFolder()
    {
        QTemporaryDir folder, other;
        const QByteArray garda = jpeg(QColor(40, 120, 200), 1200, 800, "2026:08:04 10:30:00", 45.88, 10.84);
        write(folder.filePath("2026/Garda/IMG_1.jpg"), garda);
        write(folder.filePath("Backup/IMG_1.jpg"), garda);                                       // the same file again
        write(folder.filePath("2026/Garda/IMG_1 small.jpg"), jpeg(QColor(40, 120, 200), 600, 400, "2026:08:04 10:30:00", 45.88, 10.84));
        write(folder.filePath("2026/Garda/IMG_2.jpg"), jpeg(QColor(200, 80, 60), 1200, 800, "2026:08:05 11:00:00", 45.76, 10.81));
        const QByteArray inImmich = jpeg(QColor(90, 200, 90), 1200, 800, "2025:05:01 09:00:00", 52.09, 5.12);
        write(folder.filePath("Phone/IMG_3.jpg"), inImmich);
        write(folder.filePath("@eaDir/IMG_1.jpg/SYNOPHOTO_THUMB_M.jpg"), garda);                  // the NAS's own thumbnails
        write(folder.filePath("notes.txt"), "not a photo");
        write(other.filePath("known"), QCryptographicHash::hash(inImmich, QCryptographicHash::Sha1).toHex());
        start(false, other.filePath("known"));
        qputenv("REEL_SHARE_FOLDER", folder.path().toUtf8());
        QSettings().setValue("moments/folder", "//nas/Family");
        QFile::remove(MomentsFolder::cacheFile());
        {
            Moments m;
            m.signIn(m_at, "test@example.org", "reely");
            QTRY_VERIFY_WITH_TIMEOUT(!m.busy() && m.count() > 500, 30000);
            const int immich = m.count();
            m.readFolder();
            QTRY_VERIFY_WITH_TIMEOUT(m.folderProgress().contains("already in Immich"), 30000);
            QCOMPARE(m.folderProgress(), QStringLiteral("3 photos and videos, 1 of them already in Immich"));
            Q_UNUSED(immich)
            QVERIFY(m.ready());
            QSignalSpy ready(&m, &Moments::listReady);
            m.list("day", "2026-08-04");
            QTRY_COMPARE(ready.size(), 1);
            QVariantMap nas;
            for (const QVariant &v : ready[0][2].toMap()["items"].toList())
                if (v.toMap()["id"].toString().startsWith("nas:"))
                    nas = v.toMap();
            QVERIFY(!nas.isEmpty());
            int fromFolder = 0;                                    // IMG_1 once, not its copies
            for (const QVariant &v : ready[0][2].toMap()["items"].toList())
                fromFolder += v.toMap()["id"].toString().startsWith("nas:");
            QCOMPARE(fromFolder, 1);
            QVERIFY(QFile::exists(MomentsFolder::pictureFile(nas["id"].toString().mid(4), false)));
            QVERIFY(QFile::exists(MomentsFolder::pictureFile(nas["id"].toString().mid(4), true)));
            QSignalSpy details(&m, &Moments::detailsReady);
            m.details(nas["id"].toString());
            QTRY_COMPARE(details.size(), 1);
            QCOMPARE(details[0][1].toMap()["camera"].toString(), QStringLiteral("Google Pixel 8"));
            // Without Immich, the folder alone: all three.
            m.signOut();
            m.readFolder();
            QTRY_VERIFY_WITH_TIMEOUT(m.folderProgress() == QStringLiteral("3 photos and videos"), 30000);
            QCOMPARE(m.count(), 3);
            m.forgetFolder();
            QCOMPARE(m.count(), 0);
            QVERIFY(!m.ready());
        }
        qunsetenv("REEL_SHARE_FOLDER");
    }

    // An Immich with password sign-in off (OAuth only): Moments says to use
    // an API key, and one works for everything, the pictures included.
    void apiKey()
    {
        start(false, {}, true);
        Moments m;
        m.signOut();
        QSignalSpy needsKey(&m, &Moments::needsKey), failed(&m, &Moments::signInFailed);
        m.signIn(m_at, "test@example.org", "reely");
        QTRY_COMPARE(needsKey.size(), 1);
        QVERIFY(failed[0][0].toString().contains("API key"));
        QVERIFY(!m.signedIn());

        m.signInWithKey(m_at, "not-the-key");
        QTRY_COMPARE(failed.size(), 2);
        QVERIFY2(failed[1][0].toString().contains("doesn't know that API key"), qPrintable(failed[1][0].toString()));
        QVERIFY(!m.signedIn());

        m.signInWithKey(m_at, "  key-for-reely ");
        QTRY_VERIFY(m.signedIn());
        QCOMPARE(m.userName(), QStringLiteral("Sam"));
        QCOMPARE(m.authHeader(), QStringLiteral("x-api-key: key-for-reely"));
        QTRY_VERIFY_WITH_TIMEOUT(!m.busy() && m.count() > 500, 30000);
        QCOMPARE(m.error(), QString());
        QCOMPARE(m.people().size(), 2);
        {
            Moments again;                   // remembered after a restart
            QVERIFY(again.signedIn());
            QCOMPARE(again.authHeader(), QStringLiteral("x-api-key: key-for-reely"));
        }
        // Immich gone: an album says why it's empty.
        m_immich.kill();
        m_immich.waitForFinished();
        QSignalSpy ready(&m, &Moments::listReady);
        m.list("album", m.albums()[0].toMap()["id"].toString());
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 35000);
        QCOMPARE(ready[0][2].toMap()["title"].toString(), QStringLiteral("Lake Garda"));
        QVERIFY(ready[0][2].toMap()["sub"].toString().contains("didn't answer"));
        m.signOut();
        QVERIFY(!m.signedIn());
        start(false);
    }

    // Places by name, without the internet, for photos from a folder.
    void places()
    {
        qputenv("REEL_PLACES", REEL_TEST_DIR "/../data/places.qz");
        const MomentsPlaces p;
        QVERIFY(p.ok());
        QString place, country;
        QVERIFY(p.nearest(50.353, 5.457, place, country));
        QCOMPARE(place, QStringLiteral("Durbuy"));
        QCOMPARE(country, QStringLiteral("Belgium"));
        QVERIFY(p.nearest(52.0907, 5.1214, place, country));
        QCOMPARE(QStringList({place, country}), QStringList({"Utrecht", "Netherlands"}));     // not the one in South Africa
        QVERIFY(p.nearest(64.14, -21.9, place, country));
        QCOMPARE(country, QStringLiteral("Iceland"));
        QVERIFY(p.nearest(-16.5, -179.99, place, country) || true);                           // across 180°: no crash
        QVERIFY(!p.nearest(40.0, -40.0, place, country));                                     // the middle of the ocean
        qunsetenv("REEL_PLACES");
    }

    // What's tried for a typed address: a name on the internet on https
    // first, an address at home on Immich's own port first.
    void address()
    {
        using L = QStringList;
        QCOMPARE(Moments::addressesFor("pics.example.app"), (L{"https://pics.example.app", "http://pics.example.app:2283"}));
        QCOMPARE(Moments::addressesFor("10.0.0.5"), (L{"http://10.0.0.5:2283", "https://10.0.0.5"}));
        QCOMPARE(Moments::addressesFor("immich.local"), (L{"http://immich.local:2283", "https://immich.local"}));
        QCOMPARE(Moments::addressesFor("nas"), (L{"http://nas:2283", "https://nas"}));
        QCOMPARE(Moments::addressesFor("10.0.0.5:2283/"), (L{"http://10.0.0.5:2283", "https://10.0.0.5:2283"}));
        QCOMPARE(Moments::addressesFor("https://photos.example.org/"), (L{"https://photos.example.org"}));
        QCOMPARE(Moments::addressesFor(" "), L{});
        Moments m;
        m.signIn("https://photos.example.org/", "a", "b");
        QCOMPARE(m.server(), QStringLiteral("https://photos.example.org"));
    }
};

QTEST_MAIN(TestMoments)
#include "test_moments.moc"
