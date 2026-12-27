#include "voice/Voice.h"
#include "voice/VoiceWords.h"
#include <QDir>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QtTest>

using namespace VoiceWords;

class TestVoice : public QObject
{
    Q_OBJECT
    const QList<App> apps{{"tv", "TV"}, {"youtube", "YouTube"}, {"nba", "NBA"}, {"music", "Music"}, {"weather", "Weather"}, {"old-films", "Old Films"}, {"radio", "Radio"}, {"earthquakes", "Earthquakes"}};
    const QList<Title> titles{{"1", "Blade Runner", "Movie"}, {"2", "Blade Runner 2049", "Movie"}, {"3", "The Lord of the Rings: The Two Towers", "Movie"},
                              {"4", "The Lord of the Rings: The Fellowship of the Ring", "Movie"}, {"5", "Breaking Bad", "Series"}, {"6", "Amélie", "Movie"},
                              {"7", "Up", "Movie"}, {"8", "Ocean's Eleven", "Movie"}, {"9", "Rocky II", "Movie"}, {"10", "WALL·E", "Movie"}, {"11", "Se7en", "Movie"},
                              {"12", "Star Wars: Episode IV – A New Hope", "Movie"}};

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("reelytest-voice");
        qputenv("REEL_VOICE_HELPER", REEL_TEST_DIR "/fake_voice.py");
    }
    void init() { QSettings().clear(); QDir(Voice::folder()).removeRecursively(); qunsetenv("REEL_FAKE_VOICE"); }

    void said_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("want");
        for (const auto &[text, want] : {std::pair{"Blade Runner 2049", "blade runner twenty forty nine"}, std::pair{"Rocky II", "rocky two"}, std::pair{"Amélie", "amelie"},
                 std::pair{"Ocean’s Eleven", "ocean's eleven"}, std::pair{"Fast & Furious", "fast and furious"}, std::pair{"12 Angry Men", "twelve angry men"},
                 std::pair{"2001: A Space Odyssey", "two thousand one a space odyssey"}, std::pair{"300", "three hundred"}, std::pair{"1917", "nineteen seventeen"}, std::pair{"Se7en", "se seven en"}})
            QTest::newRow(text) << text << want;
    }
    void said()
    {
        QFETCH(QString, text);
        QTEST(spoken(text), "want");
    }

    void wishes_data()
    {
        QTest::addColumn<QString>("heard");
        QTest::addColumn<QString>("free");
        QTest::addColumn<QString>("want");         // what|arg|app|number
        const auto row = [](const char *heard, const char *free, const char *want) { QTest::newRow(heard) << heard << free << want; };
        row("pause", "", "pause|||0");
        row("[unk] pause", "uh pause", "pause|||0");
        row("play", "", "resume|||0");
        row("go home", "", "key|home||0");
        row("open you tube", "", "open|youtube||0");
        row("youtube", "", "open|youtube||0");
        row("open the n b a", "", "open|nba||0");
        row("old films", "", "open|old-films||0");
        row("play music", "", "open|music||0");
        row("what's the weather", "", "open|weather||0");
        row("back ten seconds", "", "seek|||-10");
        row("go back two minutes", "", "seek|||-120");
        row("forward thirty seconds", "", "seek|||30");
        row("volume up", "", "volume|||10");
        row("volume thirty five", "", "volumeTo|||35");
        row("sleep timer one hour", "", "sleep|||60");
        row("sleep timer half an hour", "", "sleep|||30");
        row("set a sleep timer for an hour and a half", "", "sleep|||90");
        row("sleep timer twenty minutes", "", "sleep|||20");
        row("sleep timer off", "", "sleep|||0");
        row("good night", "", "standby|||0");
        row("play blade runner", "", "play|blade runner||0");
        row("watch breaking bad", "", "play|breaking bad||0");
        row("open blade runner", "", "show|blade runner||0");
        row("blade runner", "", "show|blade runner||0");
        row("play the next episode of breaking bad", "", "play|breaking bad||0|e");
        row("can you play the next episode of breaking bad please", "", "play|breaking bad||0|e");
        row("play next episode of breaking bad", "", "play|breaking bad||0|e");
        row("play the next breaking bad episode", "", "play|breaking bad||0|e");
        row("watch the latest episode of breaking bad", "", "play|breaking bad||-1|e");
        row("play the first episode of breaking bad", "", "play|breaking bad||1001|e");
        row("play breaking bad season two episode five", "", "play|breaking bad||2005|e");
        row("play breaking bad season to episode for", "", "play|breaking bad||2004|e");
        row("playing the office", "", "play|the office||0");
        row("game you play blade runner please", "", "play|blade runner||0");
        row("breaking bad season two episode twenty one", "", "play|breaking bad||2021|e");
        row("play season three episode one of breaking bad", "", "play|breaking bad||3001|e");
        row("play season four of breaking bad", "", "play|breaking bad||4000|e");
        row("play breaking bad episode six", "", "play|breaking bad||6|e");
        row("continue watching breaking bad", "", "play|breaking bad||0");
        row("continue breaking bad", "", "play|breaking bad||0");
        row("i want to watch blade runner", "", "play|blade runner||0");
        row("play blade runner from the beginning", "", "play|blade runner||1000001");
        row("play blade runner please", "", "play|blade runner||0");
        row("next episode", "", "next|episode||0");
        row("play the next episode", "", "next|episode||0");
        row("next song", "", "next|||0");
        row("start over", "", "restart|||0");
        row("turn on the subtitles", "", "subtitles|||1");
        row("subtitles off", "", "subtitles|||0");
        row("play some music", "", "open|music||0");
        row("set the volume to twenty", "", "volumeTo|||20");
        row("play ocean's eleven", "", "play|ocean's eleven||0");
        row("play twelve angry men", "", "play|twelve angry men||0");
        row("search for [unk] [unk]", "search for cooking pasta with garlic", "search|cooking pasta with garlic||0");
        // As the real model heard it.
        row("search you tube for night thrones", "search you do for night drains", "search|night drains|youtube|0");
        row("search you tube", "search you two", "search||youtube|0");
        row("find [unk]", "find dogs", "search|dogs||0");
        row("play [unk]", "play dogs", "play|dogs||0");
        // Speaking to an app ("reely": 12): the rest is the app's.
        row("ask radio to play [unk]", "ask radio to play jazz", "ask|play jazz|radio|0");
        row("ask earthquakes [unk] [unk]", "ask earthquakes where was the last one", "ask|where was the last one|earthquakes|0");
        row("tell radio [unk]", "tell radio to play something calm", "ask|play something calm|radio|0");
        row("ask radio [unk]", "ask ready oh for jazz", "ask||radio|0");
        row("ask radio", "", "ask||radio|0");
        row("ask radio to search for [unk] [unk]", "ask radio to search for dutch news", "ask|search for dutch news|radio|0");
        row("the [unk] [unk]", "the don't walk to the shop yesterday", "|||0");
        row("", "", "|||0");
        row("[unk] you tube [unk]", "he has a you tube thing", "|||0");      // the TV talking
    }
    void wishes()
    {
        QFETCH(QString, heard);
        QFETCH(QString, free);
        const Wish w = understand(heard, free, apps);
        QTEST(QStringLiteral("%1|%2|%3|%4%5").arg(w.what, w.arg, w.app).arg(w.number).arg(w.episode ? "|e" : ""), "want");
    }

    void findsTitles()
    {
        const auto id = [&](const char *said) { const int at = VoiceWords::find(said, titles); return at < 0 ? QString() : titles.at(at).id; };
        QCOMPARE(id("blade runner"), "1");
        QCOMPARE(id("blade runner twenty forty nine"), "2");
        QCOMPARE(id("blade runners"), "1");
        QCOMPARE(id("lord of the rings"), "3");              // the shortest of the two
        QCOMPARE(id("the lord of the rings the fellowship of the ring"), "4");
        QCOMPARE(id("up"), "7");
        QCOMPARE(id("oceans eleven"), "8");
        QCOMPARE(id("rocky two"), "9");
        QCOMPARE(id("the runner"), "");
        QCOMPARE(id("cooking pasta"), "");
        QCOMPARE(id(""), "");
        const QStringList p = phrases(apps, titles);
        for (const char *must : {"pause", "you tube", "n b a", "the lord of the rings", "blade runner twenty forty nine", "half an hour"})
            QVERIFY2(p.contains(must), must);
        QCOMPARE(QSet<QString>(p.begin(), p.end()).size(), p.size());
        for (const QString &x : p)
            for (const QChar c : x)
                QVERIFY2(c.isLower() || c == ' ' || c == '\'', qPrintable(x));
    }

    // From switching it on to doing what's asked.
    void fromTheButton()
    {
        Voice v;
        v.setApps([this] { return apps; });
        v.setTitles([this](auto done) { done(titles); });
        QCOMPARE(v.state(), "off");
        QCOMPARE(v.begin(16000), 0);
        v.setOn(true);
        QCOMPARE(v.state(), "installing");
        QTRY_COMPARE(v.state(), "on");
        QCOMPARE(v.percent(), 100);
        QSignalSpy wished(&v, &Voice::wished), ears(&v, &Voice::listening);
        QJsonObject a;
        const auto say = [&](const QByteArray &text) {
            a = {};
            const int id = v.begin(16000);
            QVERIFY(id > 0);
            QCOMPARE(v.phase(), "listening");
            v.sound(id, text.left(3).toBase64());
            v.sound(id, text.mid(3).toBase64());
            v.finish(id, [&](const QJsonObject &o) { a = o; });
            QTRY_VERIFY_WITH_TIMEOUT(!a.isEmpty(), 5000);
        };
        say("Play Blade Runner");
        QVERIFY(a["ok"].toBool());
        QCOMPARE(a["did"].toString(), "Playing Blade Runner");
        QCOMPARE(wished.takeFirst(), (QVariantList{"play", "1", "Movie", 0}));
        QCOMPARE(v.phase(), "done");
        QCOMPARE(ears.size(), 2);                            // on, and off again
        say("search for cooking pasta");
        QCOMPARE(wished.takeFirst(), (QVariantList{"search", "cooking pasta", "", 0}));
        say("search for amelie");
        QCOMPARE(wished.takeFirst().at(1).toString(), QStringLiteral("Amélie"));
        say("play the next episode of breaking bad");
        QCOMPARE(a["did"].toString(), "The next episode of Breaking Bad");
        QCOMPARE(wished.takeFirst(), (QVariantList{"play", "5", "Series", 0}));
        say("play breaking bad season two episode five");
        QCOMPARE(a["did"].toString(), "Breaking Bad, season 2, episode 5");
        QCOMPARE(wished.takeFirst(), (QVariantList{"play", "5", "Series", 2005}));
        say("play star wars episode four");                  // a film that's called like that
        QCOMPARE(wished.takeFirst(), (QVariantList{"play", "12", "Movie", 0}));
        say("play breaking bad from the beginning");
        QCOMPARE(wished.takeFirst(), (QVariantList{"play", "5", "Series", 1001}));
        say("play the next episode of blade runner");        // that's no series
        QVERIFY(!a["ok"].toBool() && wished.isEmpty());
        say("play something odd");
        QVERIFY(!a["ok"].toBool() && wished.isEmpty());
        QCOMPARE(v.phase(), "lost");
        QCOMPARE(a["heard"].toString(), "play something odd");
        say("go to standby");
        QCOMPARE(a["did"].toString(), "Good night");
        say("sleep timer one hour");
        QCOMPARE(a["did"].toString(), "Sleep timer: one hour");
        say("sleep timer ninety minutes");
        QCOMPARE(a["did"].toString(), "Sleep timer: one hour and 30 minutes");
        say("go home");
        QCOMPARE(a["did"].toString(), "Home");
        say("crash");                                        // the program is gone: said, and there again the next time
        QVERIFY(!a["ok"].toBool());
        wished.clear();
        say("pause");
        QCOMPARE(wished.takeFirst().at(0).toString(), "pause");

        // Letting go of it, and two phones at once.
        const int first = v.begin(16000);
        v.drop(first);
        QCOMPARE(v.phase(), "");
        const int one = v.begin(16000), two = v.begin(16000);
        QJsonObject lost;
        v.finish(one, [&](const QJsonObject &o) { lost = o; });
        QVERIFY(!lost["ok"].toBool(true));
        v.sound(two, QByteArray("pause").toBase64());
        a = {};
        v.finish(two, [&](const QJsonObject &o) { a = o; });
        QTRY_VERIFY(a["ok"].toBool());

        QVERIFY(Voice().state() == "on");                    // kept
        v.setOn(false);
        QVERIFY(!QDir(Voice::folder()).exists());
        QCOMPARE(v.state(), "off");
    }

    // The phone on the table: its name, a command, and the film in between.
    void handsFree()
    {
        Voice v;
        v.setApps([this] { return apps; });
        v.setTitles([this](auto done) { done(titles); });
        QCOMPARE(v.room(16000), 0);                          // not switched on
        v.setOn(true);
        QTRY_COMPARE(v.state(), "on");
        QSignalSpy wished(&v, &Voice::wished), ears(&v, &Voice::listening);
        const int id = v.room(16000);
        QVERIFY(id > 0);
        QCOMPARE(v.phase(), "");                             // the TV shows nothing yet
        v.sound(id, QByteArray("where were you last night").toBase64());
        v.sound(id, QByteArray("okay nabu pause").toBase64());
        QTRY_COMPARE(wished.size(), 1);
        QCOMPARE(wished.takeFirst().at(0).toString(), "pause");
        QCOMPARE(ears.size(), 2);                            // softer, and back
        QJsonObject s = v.roomStatus(id);
        QVERIFY(s["on"].toBool());
        QCOMPARE(s["woke"].toInt(), 1);
        QCOMPARE(s["did"].toString(), "Pause");
        v.sound(id, QByteArray("okay nabu").toBase64());     // and nothing after it
        QTRY_COMPARE(v.roomStatus(id)["woke"].toInt(), 2);
        QTRY_COMPARE(v.phase(), "");
        QCOMPARE(ears.size(), 4);
        QVERIFY(wished.isEmpty());
        v.sound(id, QByteArray("okay nabu play blade runner").toBase64());
        QTRY_COMPARE(wished.size(), 1);
        QTRY_COMPARE(v.roomStatus(id)["load"].toDouble(), 0.12);

        // The button on the other phone goes first.
        const int button = v.begin(16000);
        QVERIFY(!v.roomStatus(id)["on"].toBool());
        QVERIFY(!v.roomStatus(id)["error"].toString().isEmpty());
        v.drop(button);
        const int again = v.room(16000);
        v.drop(again);
        QVERIFY(!v.roomStatus(again)["on"].toBool());
        QVERIFY(v.roomStatus(again)["error"].toString().isEmpty());

        qputenv("REEL_FAKE_VOICE", "noroom");
        Voice w;
        const int none = w.room(16000);
        QVERIFY(none > 0);
        QTRY_VERIFY(!w.roomStatus(none)["on"].toBool());
        QVERIFY(w.roomStatus(none)["error"].toString().contains("internet"));
    }

    void noInternet()
    {
        qputenv("REEL_FAKE_VOICE", "broken");
        Voice v;
        v.setOn(true);
        QTRY_COMPARE(v.state(), "failed");
        QVERIFY(v.error().contains("internet"));
        QVERIFY(!QSettings().value("voice/on").toBool());
        qunsetenv("REEL_FAKE_VOICE");
        v.setOn(true);
        QTRY_COMPARE(v.state(), "on");
    }
};

QTEST_GUILESS_MAIN(TestVoice)
#include "test_voice.moc"
