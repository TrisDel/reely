// Searching every app at once: what matches, when each app is asked, late
// and replaced answers, and the phone's side.
#include <QCoreApplication>
#include <QJsonArray>
#include <QSignalSpy>
#include <QTest>

#include "search/Finder.h"

namespace {

QVariantMap thing(const QString &title)
{
    return {{"kind", "game"}, {"title", title}, {"sub", "NES"}, {"art", "file:///x/" + title + ".png"}, {"shape", "poster"},
            {"data", QVariantMap{{"name", title}}}};
}

// An app that answers when told to.
struct Stand {
    QStringList asked;
    QList<Finder::Reply> replies;
    int cancelled = 0;
    bool ready = true;
    Finder::Source source(const QString &key, bool slow)
    {
        return {key, key.toUpper(), slow, true, [this] { return ready; },
                [this](const QString &text, Finder::Reply reply) -> Finder::Cancel {
                    asked << text;
                    replies << reply;
                    return [this] { ++cancelled; };
                }};
    }
};

FoundRow *row(const Finder &f, int i) { return f.rows().at(i).value<FoundRow *>(); }

} // namespace

class TestFinder : public QObject
{
    Q_OBJECT
private slots:
    void whatMatches()
    {
        QVERIFY(Finder::matches("Super Mario Bros. 3", "mario"));
        QVERIFY(Finder::matches("Super Mario Bros. 3", "bros super"));
        QVERIFY(Finder::matches("Super Mario Bros. 3", "supermario"));
        QVERIFY(Finder::matches("Pac-Man", "pacman"));
        QVERIFY(Finder::matches("Pokémon Red", "pokemon"));
        QVERIFY(!Finder::matches("Super Mario Bros. 3", "mario kart"));
        QVERIFY(!Finder::matches("Tetris", " "));
        QVariantList l{thing("Half Moon"), thing("Honeymoon"), thing("Moon Lander")};
        Finder::sort(l, "moon");
        QCOMPARE(l[0].toMap()["title"].toString(), "Moon Lander");
        QCOMPARE(l[1].toMap()["title"].toString(), "Half Moon");
    }

    void theTvAsksAfterAPause()
    {
        Stand quick, slow, off;
        off.ready = false;
        Finder f;
        f.addSource(quick.source("games", false));
        f.addSource(slow.source("youtube", true));
        f.addSource(off.source("music", false));
        QCOMPARE(f.rows().size(), 3);

        f.search("m");
        QVERIFY(row(f, 0)->searching);
        QVERIFY(!row(f, 1)->searching);        // the internet from two letters on
        QVERIFY(!row(f, 2)->searching);
        f.search("mo");
        f.search("moon");
        QTRY_COMPARE(quick.asked, QStringList{"moon"});
        QVERIFY(slow.asked.isEmpty());
        quick.replies.last()({{thing("Moon Lander")}, "1 game", {}});
        QCOMPARE(f.found(), 1);
        QVERIFY(f.searching());                // YouTube is still to come
        QTRY_COMPARE_WITH_TIMEOUT(slow.asked, QStringList{"moon"}, 3000);

        // Another letter: the old question ends, its late answer is ignored,
        // and what was found stays until the new answer.
        f.search("moonr");
        QCOMPARE(slow.cancelled, 1);
        slow.replies.first()({{thing("Old")}, {}, {}});
        QCOMPARE(row(f, 1)->items.size(), 0);
        QCOMPARE(row(f, 0)->items.size(), 1);
        f.now();                               // the search key: at once
        QCOMPARE(quick.asked.last(), "moonr");
        QCOMPARE(slow.asked.last(), "moonr");
        quick.replies.last()({});
        slow.replies.last()({{}, {}, "No answer"});
        QCOMPARE(f.found(), 0);
        QVERIFY(!f.searching());
        QCOMPARE(row(f, 1)->error, "No answer");

        f.search("");
        QVERIFY(row(f, 1)->error.isEmpty());
        QVERIFY(!f.searching());
    }

    void thePhoneAsksByItself()
    {
        Stand games;
        Finder f;
        f.addSource(games.source("games", false));
        QCOMPARE(f.apps()["apps"].toArray().size(), 1);
        QList<QJsonObject> got;
        const auto keep = [&got](const QJsonObject &o) { got << o; };
        QVERIFY(!f.ask("nope", "moon", keep));
        QVERIFY(f.ask("games", "moo", keep));
        QVERIFY(f.ask("games", "moon", keep));     // typed on: the first is answered, empty
        QCOMPARE(got.size(), 1);
        QVERIFY(got[0]["replaced"].toBool());
        QCOMPARE(games.cancelled, 1);
        games.replies[0]({{thing("Old")}, {}, {}});
        QCOMPARE(got.size(), 1);
        games.replies[1]({{thing("Moon Lander")}, "1 game", {}});
        QCOMPARE(got.size(), 2);
        const QJsonObject it = got[1]["items"].toArray().first().toObject();
        QCOMPARE(it["title"].toString(), "Moon Lander");
        QVERIFY(!it.contains("art"));              // only a key goes out
        QCOMPARE(f.pictureUrl(it["pic"].toString()), "file:///x/Moon Lander.png");
        QVERIFY(f.pictureUrl("made-up").isEmpty());
        QCOMPARE(row(f, 0)->items.size(), 0);      // nothing moved on the TV

        QSignalSpy open(&f, &Finder::openRequested), all(&f, &Finder::allRequested);
        QVERIFY(!f.openOnTv("made-up"));
        QVERIFY(f.openOnTv(it["id"].toString()));
        QCOMPARE(open.first().first().toMap()["data"].toMap()["name"].toString(), "Moon Lander");
        QVERIFY(f.openAll("games", " moon "));
        QCOMPARE(all.first().at(1).toString(), "moon");
        QVERIFY(!f.openAll("nope", "moon"));
    }
};

QTEST_GUILESS_MAIN(TestFinder)
#include "test_finder.moc"
