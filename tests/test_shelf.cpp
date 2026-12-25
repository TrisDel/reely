// The apps on the home screen: order, removing, adding back, and what's kept.
#include <QCoreApplication>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

#include "ui/AppShelf.h"

namespace {
void fill(AppShelf &s, const QStringList &keys = {"tv", "nba", "games", "music"})
{
    for (const QString &k : keys)
        s.addApp(k, k.toUpper(), QStringLiteral("about ") + k);
}
QStringList on(const AppShelf &s)
{
    QStringList out;
    for (const QVariant &a : s.all())
        if (a.toMap()["on"].toBool())
            out << a.toMap()["key"].toString();
    return out;
}
} // namespace

class TestShelf : public QObject
{
    Q_OBJECT
private slots:
    void init()
    {
        QCoreApplication::setOrganizationName("reely-test-shelf");
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
    }

    void removeAddAndMove()
    {
        {
            AppShelf s;
            fill(s);
            QCOMPARE(on(s), (QStringList{"tv", "nba", "games", "music"}));
            QSignalSpy switched(&s, &AppShelf::switched);
            QVERIFY(!s.setOn("nope", false));
            QVERIFY(s.setOn("nba", false));
            QVERIFY(s.setOn("nba", false));            // already: nothing happens
            QCOMPARE(switched.count(), 1);
            QCOMPARE(on(s), (QStringList{"tv", "games", "music"}));
            QCOMPARE(s.removed(), QStringList{"nba"});
            QCOMPARE(s.all().last().toMap()["key"].toString(), "nba");   // removed ones last
            s.move("music", 0);
            s.move("tv", 99);                          // no further than the end
            s.move("nba", 0);                          // it isn't there
            QCOMPARE(on(s), (QStringList{"music", "games", "tv"}));
        }
        // After a restart, with an app that's new in this version.
        AppShelf s;
        fill(s, {"tv", "nba", "games", "music", "radio"});
        QCOMPARE(on(s), (QStringList{"music", "games", "tv", "radio"}));
        QVERIFY(s.setOn("nba", true));                 // back, at the end
        QCOMPARE(on(s), (QStringList{"music", "games", "tv", "radio", "nba"}));
        s.setOrder({"nba", "nope", "tv", "nba"});      // the rest keeps its order
        QCOMPARE(on(s), (QStringList{"nba", "tv", "music", "games", "radio"}));
    }

    void removedCompletely()
    {
        AppShelf s;
        fill(s);
        QStringList gone;
        {   // one the store still has to bring: its place waits for it
            QSettings().setValue("home/order", QStringList{"tv", "games", "ball", "music"});
            QSettings().setValue("home/removed", QStringList{});
            AppShelf later;
            fill(later, {"tv", "games", "music", "radio"});
            later.move("music", 0);
            QVERIFY(later.setOn("radio", false));
            later.addApp("ball", "Ball", "", {{"key", "ball"}});
            QCOMPARE(on(later), (QStringList{"music", "tv", "games", "ball"}));
        }
        s.setErasable({"nba"}, [](const QString &) { return QVariantMap{{"later", 3}}; },
                      [&](const QString &key) { QVERIFY(!s.isOn(key)); gone << key; });
        for (const QVariant &a : s.all())
            QCOMPARE(a.toMap().contains("kept"), a.toMap()["key"].toString() == "nba");
        QVERIFY(!s.erase("tv") && !s.erase("nope"));       // reely's own stay
        QVERIFY(s.isOn("tv"));
        QVERIFY(s.erase("nba"));
        QVERIFY(s.erase("nba"));                           // off already: what it kept can still go
        QCOMPARE(gone, (QStringList{"nba", "nba"}));
        QCOMPARE(s.removed(), QStringList{"nba"});         // it can be added again
    }

    void allCanGo()
    {
        AppShelf s;
        fill(s);
        for (const QString &k : s.keys())
            QVERIFY(s.setOn(k, false));
        QVERIFY(on(s).isEmpty());
        s.move("tv", 1);
        AppShelf again;
        fill(again);
        QVERIFY(on(again).isEmpty());
        QCOMPARE(again.removed().size(), 4);
    }
};

QTEST_GUILESS_MAIN(TestShelf)
#include "test_shelf.moc"
