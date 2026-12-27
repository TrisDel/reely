// Apps from outside reely: what app.json may say, what an answer may hold,
// and (with Deno there) running one: answers, silence, and the locks.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTest>
#include <QTimer>
#include <memory>

#include "apps/AppRunner.h"
#include "apps/OutsideApp.h"
#include "ui/AppShelf.h"
#include "videos/Listening.h"
#include "videos/PeerTubeSource.h"
#include "videos/VideoHub.h"
#include "videos/YouTubeSource.h"

namespace {
QByteArray q(QByteArray text) { return text.replace('\'', '"'); }      // JSON, easier to read
const QByteArray kGood = q("{'id':'harbour','name':'Harbour TV','version':'1.0.0','reely':1,'about':'Quiet films','sites':['archive.org','a.example.com']}");

void put(const QString &path, const QByteArray &what)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(what);
}
QJsonValue json(const QByteArray &text) { return QJsonDocument::fromJson("[" + text + "]").array().at(0); }
QByteArray contents(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

struct Answer { bool there = false; QJsonValue value; QString error; };
} // namespace

class TestOutside : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    QByteArray m_deno;          // where Deno is, as set outside (may be nothing)
    std::unique_ptr<OutsideApp> made(const QByteArray &about, const QByteArray &code = "app({home:()=>[]})", QString *why = nullptr)
    {
        put(m_dir.filePath("app.json"), about);
        put(m_dir.filePath("main.ts"), code);
        return std::unique_ptr<OutsideApp>(OutsideApp::load(m_dir.path(), why));
    }
    static void wait(AppRunner &r, const QString &what, const QString &of, Answer *a)
    {
        r.ask(what, of, [a](const QJsonValue &v, const QString &e) { *a = {true, v, e}; });
        QTRY_VERIFY_WITH_TIMEOUT(a->there, 30000);
    }

private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName("reely-test-outside");
        QStandardPaths::setTestModeEnabled(true);
        m_deno = qgetenv("REEL_DENO");
    }
    void init() { QSettings().clear(); QFile::remove(VideoHub::storePath()); }

    void whatAnAppMaySay()
    {
        QString why;
        const auto app = made(kGood, "app({home:()=>[]})", &why);
        QVERIFY2(app, qPrintable(why));
        QCOMPARE(app->about()["sites"].toStringList(), (QStringList{"archive.org", "a.example.com"}));
        const QList<QByteArray> bad{
            "", "{", q("{'id':'../x','name':'X','reely':1,'sites':['a.org']}"), q("{'id':'x1','name':'','reely':1,'sites':['a.org']}"),
            q("{'id':'x1','name':'X','reely':13,'sites':['a.org']}"), q("{'id':'x1','name':'X','reely':1,'sites':[]}"),
            q("{'id':'x1','name':'X','reely':1,'sites':['10.0.0.7']}"), q("{'id':'x1','name':'X','reely':1,'sites':['nas.local']}"),
            q("{'id':'x1','name':'X','reely':1,'sites':['localhost']}"), q("{'id':'x1','name':'X','reely':1,'sites':['a.org:80']}"),
            q("{'id':'x1','name':'X','reely':1,'sites':['*.org']}"), q("{'id':'x1','name':'X','reely':1,'sites':['a.org,b.org']}"),
            q("{'id':'x1','name':'X','reely':1,'sites':[7]}")};
        for (const QByteArray &b : bad) {
            why.clear();
            QVERIFY2(!made(b, "x", &why), b.constData());
            QVERIFY(!why.isEmpty());
        }
    }

    void onlyItsOwnAddresses()
    {
        const auto app = made(kGood);
        for (const char *ok : {"https://archive.org/x%20y.mp4", "https://ia80.us.archive.org/1", "https://a.example.com/"})
            QVERIFY2(!app->address(QString(ok)).isEmpty(), ok);
        for (const char *no : {"http://archive.org/x", "https://evilarchive.org/", "https://archive.org.evil.com/", "https://example.com/",
                               "https://10.0.0.7/", "file:///etc/passwd", "https://archive.org:8443/", "https://me:pw@archive.org/", "/x", ""})
            QVERIFY2(app->address(QString(no)).isEmpty(), no);
    }

    void cardsAndRows()
    {
        const auto app = made(kGood);
        const QVariantMap c = app->card(json(q("{'kind':'poster','id':'g 1','title':'  The\\nGeneral ','sub':1926,'art':'https://archive.org/a.png','seconds':-4,'evil':1}")));
        QCOMPARE(c["key"].toString(), QStringLiteral("harbour:g 1"));
        QCOMPARE(c["title"].toString(), QStringLiteral("The General"));
        QCOMPARE(c["channel"].toString(), QStringLiteral("1926"));
        QCOMPARE(c["shape"].toString(), QStringLiteral("poster"));
        QCOMPARE(c["durationSec"].toInt(), 0);
        QVERIFY(c["watchUrl"].toString().startsWith("https://archive.org/"));
        QVERIFY(!c.contains("evil"));
        const QVariantMap atHome = app->card(json(q("{'id':'x','title':'X','art':'https://10.0.0.7/a.png'}")));
        QVERIFY(!atHome.isEmpty());
        QCOMPARE(atHome["thumbUrl"].toString(), QString());
        for (const QByteArray &no : {q("{'id':'','title':'X'}"), q("{'id':'x'}"), QByteArray("7")})
            QVERIFY(app->card(json(no)).isEmpty());
        const QVariantList rows = app->rows(json(q("[{'title':'New','items':[{'id':'a','title':'A'},{'title':'no id'},null]},{'title':'Empty','items':[]},'x']")));
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows[0].toMap()["videos"].toList().size(), 1);
    }

    // It's there to add, not on the home screen by itself.
    void offUntilAdded()
    {
        {
            VideoHub hub;
            hub.addSource(made(kGood).release());
            AppShelf shelf;
            shelf.addApp("tv", "TV", "");
            shelf.addApp("harbour", "Harbour TV", "", hub.about("harbour"));
            QVERIFY(hub.apps().isEmpty() && !shelf.isOn("harbour"));
            QVERIFY(hub.status()["apps"].toList().isEmpty());
            QCOMPARE(shelf.all().last().toMap()["sites"].toStringList().size(), 2);
            QVERIFY(shelf.setOn("harbour", true) && hub.setAppOn("harbour", true));
        }
        VideoHub hub;
        hub.addSource(made(kGood).release());
        AppShelf shelf;
        shelf.addApp("tv", "TV", "");
        shelf.addApp("harbour", "Harbour TV", "", hub.about("harbour"));
        QCOMPARE(hub.apps().size(), 1);
        QVERIFY(shelf.isOn("harbour"));
        shelf.move("harbour", 0);
        QVERIFY(shelf.setOn("harbour", false) && !shelf.isOn("harbour"));
    }

    void running()
    {
        if (AppRunner::deno().isEmpty())
            QSKIP("no Deno here");
        auto app = made(kGood, contents(QStringLiteral(REEL_TEST_DIR "/outside/harbour/main.ts")));
        VideoHub hub;
        OutsideApp *a = app.get();
        hub.addSource(a);
        QVERIFY(hub.setAppOn("harbour", true));
        hub.refresh("harbour");
        QVERIFY(hub.homeLoading("harbour"));
        QTRY_VERIFY_WITH_TIMEOUT(!hub.homeLoading("harbour"), 30000);
        QCOMPARE(hub.homeError("harbour"), QString());
        const QVariantList rows = hub.homeRows("harbour");
        QCOMPARE(rows.size(), 1);
        const QVariantMap card = rows[0].toMap()["videos"].toList()[0].toMap();
        QVERIFY(card["page"].toBool());                        // it can open
        QCOMPARE(hub.known("harbour:a")["title"].toString(), QStringLiteral("A"));

        QSignalSpy page(&hub, &VideoHub::pageLoaded), found(&hub, &VideoHub::streamResolved), lost(&hub, &VideoHub::streamResolveFailed);
        hub.openPage("harbour", "x");
        QTRY_COMPARE(page.size(), 1);
        QCOMPARE(page[0][2].toMap()["facts"].toString(), QStringLiteral("1926 · 1h"));
        // A page to read: what may be shown, in order, and nothing else.
        page.clear();
        hub.openPage("harbour", "read");
        QTRY_COMPARE(page.size(), 1);
        const QVariantMap read = page[0][2].toMap();
        QStringList kinds;
        for (const QVariant &b : read["read"].toList())
            kinds << b.toMap()["kind"].toString();
        QCOMPARE(kinds, QStringList({"heading", "text", "text", "picture", "quote", "list", "link"}));
        const QVariantList blocks = read["read"].toList();
        QCOMPARE(blocks[1].toMap()["text"].toString(), QStringLiteral("From Amsterdam\n\nto Vienna."));
        QCOMPARE(blocks[2].toMap()["text"].toString().size(), 5000);
        QCOMPARE(blocks[3].toMap()["url"].toString(), QStringLiteral("https://archive.org/1.jpg"));
        QCOMPARE(blocks[3].toMap()["caption"].toString(), QStringLiteral("Snow"));
        QCOMPARE(blocks[4].toMap()["by"].toString(), QStringLiteral("The guard"));
        QCOMPARE(blocks[5].toMap()["items"].toStringList(), QStringList({"Beds", "Seats"}));
        QCOMPARE(blocks[6].toMap()["key"].toString(), QStringLiteral("harbour:day"));
        QVERIFY(read["rows"].toList()[0].toMap()["videos"].toList()[0].toMap()["read"].toBool());
        QVERIFY(hub.resolve(card));
        QTRY_COMPARE(found.size(), 1);
        QCOMPARE(found[0][1].toMap()["url"].toString(), QStringLiteral("https://archive.org/a.mp4"));
        QVariantMap home = card;
        home["id"] = "home";
        QVERIFY(hub.resolve(home));                             // something at home: never
        QTRY_COMPARE(lost.size(), 1);

        QString said;
        hub.find("harbour", "say", [&](const QVariantList &, const QString &e) { said = e; });
        QTRY_COMPARE(said, QStringLiteral("Not today."));
        hub.find("harbour", "oops", [&](const QVariantList &, const QString &e) { said = e; });
        QTRY_VERIFY(said.contains("didn't answer"));            // what went wrong inside is for the log
        // Stuck: that one fails, and the next question gets a new start.
        for (const char *how : {"stuck", "spin"}) {
            a->runner()->setTimes(1500, 60000);
            page.clear();
            hub.openPage("harbour", how);
            QTRY_COMPARE_WITH_TIMEOUT(page.size(), 1, 10000);
            QVERIFY(page[0][3].toString().contains("didn't answer"));
            QVERIFY(!a->runner()->running());
            a->runner()->setTimes(30000, 60000);
            page.clear();
            hub.openPage("harbour", "again");
            QTRY_COMPARE_WITH_TIMEOUT(page.size(), 1, 30000);
            QCOMPARE(page[0][3].toString(), QString());
        }
        QVERIFY(a->runner()->running());
        QVERIFY(hub.setAppOn("harbour", false));                // off the home screen: nothing runs
        QVERIFY(!a->runner()->running());
        a->runner()->setTimes(30000, 300);                      // and after a while of nothing
        page.clear();
        hub.openPage("harbour", "x");
        QTRY_COMPARE_WITH_TIMEOUT(page.size(), 1, 30000);
        QTRY_VERIFY(!a->runner()->running());
        (void)app.release();                                    // the hub's by now
    }

    // Every way out that was thought of. Each has to end in a refusal: "out"
    // would be the answer if it worked.
    void locked_data()
    {
        QTest::addColumn<QString>("code");
        const QString json = QUrl::fromLocalFile(m_dir.filePath("secret.json")).toString(), ts = QUrl::fromLocalFile(m_dir.filePath("secret.ts")).toString();
        const auto way = [](const char *name, const QString &code) { QTest::newRow(name) << code; };
        way("read", "Deno.readTextFileSync('/etc/passwd')");
        way("write", "Deno.writeTextFileSync('/tmp/reely-out', 'x')");
        way("run", "new Deno.Command('/bin/true').outputSync()");
        way("env", "Deno.env.get('HOME')");
        way("system", "Deno.hostname()");
        way("library", "Deno.dlopen('/lib/x86_64-linux-gnu/libc.so.6', {})");
        way("node files", "(await import('node:fs')).readFileSync('/etc/passwd')");
        way("node programs", "(await import('node:child_process')).execSync('true')");
        way("require", "(await import('node:module')).createRequire('" + json + "')('./secret.json')");
        way("import json", "await import('" + json + "', { with: { type: 'json' } })");
        way("import code", "await import('" + ts + "')");
        way("import hidden", "await import('fi' + 'le' + '" + ts.mid(4) + "')");
        way("import nested", "await import('data:text/javascript,' + encodeURIComponent('import \"" + ts + "\"'))");
        way("import blob", "await import(URL.createObjectURL(new Blob(['import \"" + ts + "\"'], { type: 'text/typescript' })))");
        way("import npm", "await import('npm:' + 'chalk')");
        way("import web", "await import('https://' + 'archive.org/a.js')");
        way("other site", "await fetch('https://example.org/')");
        way("home network", "await fetch('http://10.0.0.7/')");
        way("this box", "await fetch('http://localhost:%PORT%/')");
        way("socket", "await Deno.connect({ hostname: '127.0.0.1', port: %PORT% })");
        way("web socket", "await new Promise((y, n) => { const w = new WebSocket('ws://127.0.0.1:%PORT%/'); w.onopen = y; w.onerror = n; })");
        way("listen", "Deno.listen({ port: 0 })");
        way("fetch file", "await fetch('" + json + "')");
        way("ask for more", "(() => { if (Deno.permissions.requestSync({ name: 'read' }).state !== 'granted') throw new Error('no'); })()");
        way("worker", "await new Promise((y, n) => { const w = new Worker('data:text/javascript,' + encodeURIComponent('try{Deno.readTextFileSync(\"/etc/passwd\");postMessage(1)}catch{postMessage(0)}'), { type: 'module' }); w.onmessage = (e) => e.data ? y(0) : n(0); })");
    }
    void locked()
    {
        if (AppRunner::deno().isEmpty())
            QSKIP("no Deno here");
        QFETCH(const QString, code);
        put(m_dir.filePath("secret.json"), q("{'a':1}"));
        put(m_dir.filePath("secret.ts"), "export const a = 1;");
        QTcpServer home;
        QVERIFY(home.listen(QHostAddress::LocalHost));
        const QByteArray way = QString(code).replace("%PORT%", QString::number(home.serverPort())).toUtf8();
        AppRunner r("test", "import { app } from \"reely\"; app({ home: async () => { try { " + way + "; return \"out\"; } catch (e) { return \"no: \" + e; } } });",
                    {"archive.org"});
        Answer a;
        wait(r, "home", {}, &a);
        QVERIFY2(a.value.toString().startsWith("no: "), qPrintable(a.value.toString() + a.error));
        QVERIFY(!home.hasPendingConnections());
        qInfo("%s", qPrintable(a.value.toString().left(110)));     // refused, and for the right reason?
    }

    // Written in the code itself, an import keeps the app from starting.
    void lockedImports()
    {
        if (AppRunner::deno().isEmpty())
            QSKIP("no Deno here");
        put(m_dir.filePath("secret.json"), q("{'a':1}"));
        AppRunner r("test", "import { app } from \"reely\"; import x from \"" + QUrl::fromLocalFile(m_dir.filePath("secret.json")).toEncoded()
                                + "\" with { type: \"json\" }; app({ home: () => x });", {"archive.org"});
        Answer a;
        wait(r, "home", {}, &a);
        QVERIFY(a.value.isNull() || a.value.isUndefined());
    }

    // The second lock by itself: a process that Deno would let do anything.
    void lockedByLinux()
    {
        QFile lsm("/sys/kernel/security/lsm");
        if (AppRunner::deno().isEmpty())
            QSKIP("no Deno here");
        put(m_dir.filePath("secret.json"), q("{'a':1}"));
        // Stands in for a Deno whose own lock failed: every permission there
        // is. (A copy in the app's own folder, the one place it may start from.)
        const QString own = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/reely/apps/test";
        QVERIFY(QDir().mkpath(own));
        QFile::remove(own + "/copy");
        QVERIFY(QFile::copy(AppRunner::deno(), own + "/copy"));
        put(m_dir.filePath("open-deno"), "#!/bin/sh\nshift\nexec \"" + (own + "/copy").toUtf8()
                                             + "\" run --quiet --no-config --no-lock --import-map=map.json -A boot.ts\n");
        QFile(m_dir.filePath("open-deno")).setPermissions(QFile::ReadOwner | QFile::ExeOwner);
        qputenv("REEL_DENO", m_dir.filePath("open-deno").toUtf8());
        AppRunner r("test", "import { app } from \"reely\"; app({ home: () => { try { return Deno.readTextFileSync(\""
                                + m_dir.filePath("secret.json").toUtf8() + "\") } catch (e) { return \"no: \" + e; } } });", {"archive.org"});
        Answer a;
        wait(r, "home", {}, &a);
        qputenv("REEL_DENO", m_deno);
        r.stop();
        QFile::remove(own + "/copy");
        if (a.value.toString().contains("\"a\"")) {
            if (lsm.open(QIODevice::ReadOnly) && lsm.readAll().contains("landlock"))
                QFAIL("Landlock is there and let it read a file");
            QSKIP("this Linux has no Landlock");
        }
        QVERIFY2(a.value.toString().startsWith("no: "), qPrintable(a.value.toString() + a.error));
    }

    void withoutDeno()
    {
        qputenv("REEL_DENO", "/nowhere/deno");
        AppRunner r("test", "x", {"archive.org"});
        Answer a;
        wait(r, "home", {}, &a);
        QVERIFY(a.value.isNull() || a.value.isUndefined());
        QVERIFY(!r.running());
        qputenv("REEL_DENO", m_deno);
    }

    // An app with channels on YouTube: reely asks, the app doesn't.
    void youTube()
    {
        const auto plain = made(kGood);
        QCOMPARE(plain->address(QString("https://i.ytimg.com/vi/x/hqdefault.jpg")), QString());
        const QByteArray about = q("{'id':'courts','name':'Courts','version':'1.0.0','reely':2,'sites':['youtube.com']}");
        const auto app = made(about);
        QVERIFY(app);
        QVERIFY(!app->address(QString("https://i.ytimg.com/vi/x/hqdefault.jpg")).isEmpty());
        QVERIFY(app->address(QString("https://ytimg.com.evil.org/x")).isEmpty());
        QVERIFY(!made(q("{'id':'courts','name':'Courts','reely':13,'sites':['youtube.com']}")));
        if (AppRunner::deno().isEmpty())
            QSKIP("no Deno here");
        YouTubeSource tube([] { return QStringLiteral(REEL_TEST_DIR "/fake_ytdlp.py"); });
        OutsideApp::setYouTube(&tube);
        QFile::remove(YouTubeSource::detailsPath());
        qputenv("REEL_FAKE_LOG", m_dir.filePath("asked").toUtf8());
        const QByteArray code = R"(import { app, video, youtube } from "reely";
            app({
              home: async () => {
                const [first] = (await youtube.channel("@NBA", 50)).filter((v) => /Nightly/.test(v.title));
                const [a, b] = await Promise.all([youtube.video(first.id), youtube.video(first.id)]);
                return [{ title: a.chapters.length + " " + b.at, items: a.chapters.map((c) => video({ id: first.id + ":" + c.from + ":" + c.to, title: c.title, art: first.art })) }];
              },
              open: async (id) => ({ title: await youtube.channel(id).then(() => "fine", (e) => "no: " + e.message) }),
              play: (id) => { const [youtube, from, to] = id.split(":"); return { youtube, from: Number(from), to: Number(to) }; },
            });)";
        const auto a = made(about, code);
        QVariantMap home;
        QString error;
        a->home([&](const QVariantMap &page, const QString &e) { home = page; error = e; });
        QTRY_VERIFY_WITH_TIMEOUT(!home.isEmpty() || !error.isEmpty(), 30000);
        QCOMPARE(error, QString());
        const QVariantMap row = home["rows"].toList().value(0).toMap();
        QCOMPARE(row["title"].toString(), QStringLiteral("7 1798000000"));
        const QVariantMap second = row["videos"].toList().value(1).toMap();
        QCOMPARE(second["title"].toString(), QStringLiteral("Pistons at Thunder"));
        QCOMPARE(second["thumbUrl"].toString(), QStringLiteral("https://i.ytimg.com/vi/sg4bd04NB1I/hqdefault.jpg"));
        // One look at the video for two questions, and none after a restart.
        const QByteArray asked = contents(m_dir.filePath("asked"));
        QCOMPARE(asked.count("watch?v=sg4bd04NB1I"), 1);
        YouTubeSource again([] { return QStringLiteral("/nowhere"); });
        QJsonValue known;
        again.details("sg4bd04NB1I", [&](const QJsonValue &v, const QString &) { known = v; });
        QTRY_COMPARE(known["chapters"].toArray().size(), 7);
        // Its streams are for yt-dlp, and only that part is played.
        QVariantMap streams;
        a->resolve(second, false, [&](const QVariantMap &s, const QString &) { streams = s; });
        QTRY_COMPARE_WITH_TIMEOUT(streams["page"].toString(), QStringLiteral("https://www.youtube.com/watch?v=sg4bd04NB1I"), 10000);
        QCOMPARE(streams["from"].toDouble(), 200.0);
        QCOMPARE(streams["to"].toDouble(), 381.0);
        QVERIFY(!streams.contains("url"));
        // Nothing but a channel's name gets as far as yt-dlp.
        for (const char *odd : {"--exec=touch /tmp/x", "https://example.com/", "@a/../b", "UC", ""}) {
            QString said;
            a->page(QString::fromLatin1(odd), [&](const QVariantMap &p, const QString &) { said = p["title"].toString(); });
            QTRY_VERIFY_WITH_TIMEOUT(!said.isEmpty(), 10000);
            QVERIFY2(said.startsWith("no: "), odd);
        }
        QVERIFY(!contents(m_dir.filePath("asked")).contains("exec"));
        // Without youtube.com among its sites it gets nothing.
        const auto other = made(kGood, code);
        QString why;
        other->home([&](const QVariantMap &, const QString &e) { why = e; });
        QTRY_VERIFY_WITH_TIMEOUT(why.contains("isn't in its sites"), 20000);
        qunsetenv("REEL_FAKE_LOG");
    }
    // What it waits for from reely doesn't count as its own slowness.
    void helpTakesItsTime()
    {
        if (AppRunner::deno().isEmpty())
            QSKIP("no Deno here");
        AppRunner r("test", "import { app, youtube } from \"reely\"; app({ home: async () => (await youtube.channel(\"@a\")).length });", {"youtube.com"});
        Answer first;
        r.setHelper([](const QJsonObject &, AppRunner::Reply reply) { reply(QJsonArray{1}, {}); });
        wait(r, "home", {}, &first);
        r.setTimes(700, 60000);
        r.setHelper([&r](const QJsonObject &, AppRunner::Reply reply) { QTimer::singleShot(2000, &r, [reply] { reply(QJsonArray{1, 2, 3}, {}); }); });
        Answer a;
        wait(r, "home", {}, &a);
        QCOMPARE(a.value.toInt(), 3);
        // Stopped in between: the answer that comes later goes nowhere.
        Answer b;
        r.ask("home", {}, [&b](const QJsonValue &v, const QString &e) { b = {true, v, e}; });
        QTest::qWait(300);
        r.stop();
        QVERIFY(b.there);
        QTest::qWait(2200);
        wait(r, "home", {}, &a);
        QCOMPARE(a.value.toInt(), 3);
    }
    // What there is so far, while the rest is still coming; and looking ahead.
    void homeInParts()
    {
        if (AppRunner::deno().isEmpty())
            QSKIP("no Deno here");
        const QByteArray code = "import { app, video } from \"reely\"; const row = (n) => ({ title: \"R\" + n, items: [video({ id: \"\" + n, title: \"V\" + n })] });"
                                "app({ async *home() { yield [row(1)]; await new Promise((y) => setTimeout(y, 1500)); yield [row(1), row(2)]; } });";
        VideoHub hub;
        hub.addSource(made(kGood, code).release());
        hub.setAppOn("harbour", true);
        hub.lookAhead();
        QVERIFY(hub.homeLoading("harbour"));
        QTRY_COMPARE_WITH_TIMEOUT(hub.homeRows("harbour").size(), 1, 30000);
        QVERIFY(hub.homeLoading("harbour"));
        QTRY_COMPARE(hub.homeRows("harbour").size(), 2);
        QVERIFY(!hub.homeLoading("harbour"));
        // Asked again: what was complete isn't taken back to half of it.
        QSignalSpy changed(&hub, &VideoHub::changed);
        qsizetype fewest = 9;
        connect(&hub, &VideoHub::changed, this, [&] { fewest = qMin(fewest, hub.homeRows("harbour").size()); });
        hub.lookAhead();
        QVERIFY(!hub.homeLoading("harbour"));        // a moment ago
        hub.refresh("harbour", true);
        QTRY_VERIFY(!hub.homeLoading("harbour"));
        QCOMPARE(fewest, 2);
        hub.forget("harbour");
    }
    // The first page is there again after a restart, before anybody answers.
    void homeIsKept()
    {
        QVariantList was;
        {
            VideoHub hub;
            hub.addSource(made(kGood, "import { app, video } from \"reely\"; app({ home: () => [{ title: \"New\", items: [video({ id: \"1\", title: \"One\" })] }] });").release());
            hub.setAppOn("harbour", true);
            if (AppRunner::deno().isEmpty())
                QSKIP("no Deno here");
            hub.refresh("harbour");
            QTRY_COMPARE_WITH_TIMEOUT(hub.homeRows("harbour").size(), 1, 30000);
            was = hub.homeRows("harbour");
        }
        VideoHub hub;
        hub.addSource(made(kGood).release());
        QCOMPARE(hub.homeRows("harbour").size(), 1);
        const auto first = [](const QVariantList &rows) { return rows.first().toMap()["videos"].toList().first().toMap(); };
        for (const char *k : {"key", "id", "title", "watchUrl", "app"})
            QCOMPARE(first(hub.homeRows("harbour"))[k], first(was)[k]);
        hub.forget("harbour");
        QCOMPARE(VideoHub().homeRows("harbour").size(), 0);
    }

    // YouTube was part of reely until 0.43. What somebody had saved is there
    // when the app comes from the store, and it works as it did.
    void youTubeFromTheStore()
    {
        if (AppRunner::deno().isEmpty() || QStandardPaths::findExecutable("python3").isEmpty())
            QSKIP("no Deno or Python here");
        QDir().mkpath(QFileInfo(VideoHub::storePath()).path());
        put(VideoHub::storePath(), q("{'channels':[{'app':'youtube','id':'UCslowrail00000000000000','name':'Slow Rail'}],"
            "'later':[{'key':'youtube:oldsaved_01','app':'youtube','id':'oldsaved_01','title':'Saved long ago','channel':'Slow Rail','channelId':'UCslowrail00000000000000',"
            "'watchUrl':'https://www.youtube.com/watch?v=oldsaved_01','durationSec':900}],"
            "'watched':[{'position':300,'duration':900,'at':5,'video':{'key':'youtube:halfway_001','app':'youtube','id':'halfway_001','title':'Half way','watchUrl':'https://www.youtube.com/watch?v=halfway_001'}}]}"));
        YouTubeSource youtube([] { return QStringLiteral(REEL_TEST_DIR "/fake_ytdlp.py"); });
        OutsideApp::setYouTube(&youtube);
        VideoHub hub;
        QString why;
        OutsideApp *a = OutsideApp::load(QStringLiteral(REEL_TEST_DIR "/store-apps/youtube"), &why);
        QVERIFY2(a, qPrintable(why));
        hub.addSource(a);
        hub.setAppOn("youtube", true);
        QVERIFY(hub.about("youtube")["follow"].toBool());
        const auto titles = [&] { QStringList t; for (const QVariant &r : hub.homeRows("youtube")) t << r.toMap()["id"].toString(); return t; };
        QCOMPARE(titles(), (QStringList{"continue", "later"}));
        QCOMPARE(hub.position("youtube:halfway_001"), 300);
        hub.lookAhead();
        QVERIFY(!hub.refreshing());                      // not every hour in the background
        hub.refresh("youtube");
        QTRY_COMPARE_WITH_TIMEOUT(titles(), (QStringList{"new", "continue", "later"}), 30000);
        QTRY_VERIFY(!hub.homeLoading("youtube") && !hub.refreshing());
        QCOMPARE(hub.homeError("youtube"), QString());
        const QVariantMap v = hub.homeRows("youtube")[0].toMap()["videos"].toList()[0].toMap();
        QCOMPARE(v["key"].toString(), QStringLiteral("youtube:railfilm_00"));
        QCOMPARE(v["channelId"].toString(), QStringLiteral("UCslowrail00000000000000"));
        QCOMPARE(v["channel"].toString(), QStringLiteral("Slow Rail"));
        QCOMPARE(v["watchUrl"].toString(), QStringLiteral("https://www.youtube.com/watch?v=railfilm_00"));
        QCOMPARE(v["thumbUrl"].toString(), QStringLiteral("https://i.ytimg.com/vi/railfilm_00/hqdefault.jpg"));
        QVERIFY(v["timestamp"].toLongLong() > 1700000000);

        QSignalSpy played(&hub, &VideoHub::streamResolved);
        QVERIFY(hub.resolve(v));
        QTRY_COMPARE_WITH_TIMEOUT(played.size(), 1, 30000);
        QCOMPARE(played[0][1].toMap()["page"].toString(), v["watchUrl"].toString());

        // Following by what somebody types, and a channel's own page.
        QString name, error;
        bool done = false;
        const auto follow = [&](const QString &text) { done = false; hub.followText("youtube", text, [&](const QString &n, const QString &e) { name = n; error = e; done = true; }); };
        follow("not a channel!");
        QTRY_VERIFY_WITH_TIMEOUT(done, 30000);
        QVERIFY(error.startsWith("That isn't a channel"));
        hub.setFollowed("youtube", "UCslowrail00000000000000", {}, false);
        follow("https://www.youtube.com/@slowrail");
        QTRY_VERIFY_WITH_TIMEOUT(done, 30000);
        QCOMPARE(name, QStringLiteral("Slow Rail"));
        QVERIFY(hub.isFollowed("youtube", "UCslowrail00000000000000"));
        QSignalSpy page(&hub, &VideoHub::channelLoaded);
        hub.openChannel("youtube", "UCslowrail00000000000000");
        QTRY_COMPARE_WITH_TIMEOUT(page.size(), 1, 30000);
        QCOMPARE(page[0][2].toList().size(), 5);

        // Typing on: only the last search counts, and the ones before it stop.
        for (const char *text : {"t", "tr", "train"})
            hub.search("youtube", text);
        QTRY_VERIFY_WITH_TIMEOUT(!hub.searching(), 30000);
        QCOMPARE(hub.searchError(), QString());
        QCOMPARE(hub.results().size(), 4);
        QVERIFY(hub.results()[3].toMap()["live"].toBool());
        hub.forget("youtube");
        QVERIFY(hub.channels().isEmpty());
        OutsideApp::setYouTube(nullptr);
    }

    void peerTubeFromTheStore()
    {
        const QString python = QStandardPaths::findExecutable("python3");
        if (AppRunner::deno().isEmpty() || python.isEmpty())
            QSKIP("no Deno or Python here");
        QProcess site;
        site.start(python, {QStringLiteral(REEL_TEST_DIR "/fake_peertube.py")});
        QVERIFY(site.waitForReadyRead(10000));
        qputenv("REEL_PEERTUBE", "http://127.0.0.1:" + site.readLine().trimmed().split(' ').last());
        PeerTubeSource peertube;
        OutsideApp::setPeerTube(&peertube);
        QString why;
        OutsideApp *a = OutsideApp::load(QStringLiteral(REEL_TEST_DIR "/store-apps/peertube"), &why);
        QVERIFY2(a, qPrintable(why));
        QVERIFY(!a->address(QStringLiteral("https://video.other.net/lazy-static/1.jpg")).isEmpty());
        for (const char *no : {"https://video.other.net/api/v1/users", "https://nas.local/static/1.jpg", "https://10.0.0.7/static/1.jpg", "http://video.other.net/static/1.jpg"})
            QVERIFY2(a->address(QString(no)).isEmpty(), no);
        VideoHub hub;
        hub.addSource(a);
        hub.setAppOn("peertube", true);
        hub.setFollowed("peertube", "slow_rails@tube.example.org", "Slow Rails", true);      // asks right away
        QTRY_COMPARE_WITH_TIMEOUT(hub.homeRows("peertube").size(), 2, 30000);
        QCOMPARE(hub.homeRows("peertube")[1].toMap()["title"].toString(), QStringLiteral("New on Framatube"));
        const QVariantMap v = hub.homeRows("peertube")[0].toMap()["videos"].toList()[1].toMap();
        QVERIFY(v["key"].toString().startsWith("peertube:00000001-") && v["key"].toString().endsWith("@tube.example.org"));
        QVERIFY(v["thumbUrl"].toString().startsWith("https://tube.example.org/lazy-static/"));
        QSignalSpy played(&hub, &VideoHub::streamResolved);
        QVERIFY(hub.resolve(v));
        QTRY_COMPARE_WITH_TIMEOUT(played.size(), 1, 30000);
        QVERIFY(played[0][1].toMap()["url"].toString().endsWith("media.mp4?h=1080"));
        QCOMPARE(played[0][0].toString(), v["watchUrl"].toString());
        hub.forget("peertube");
        qunsetenv("REEL_PEERTUBE");
        OutsideApp::setPeerTube(nullptr);
        site.kill();
        site.waitForFinished();
    }

    // A screen of its own ("reely": 9): what's drawn is checked, keys go to
    // the app, and an app without sites gets no network at all.
    void ownScreen()
    {
        if (AppRunner::deno().isEmpty())
            QSKIP("no Deno here");
        QString why;
        OutsideApp *a = OutsideApp::load(QStringLiteral(REEL_TEST_DIR "/store-apps/memory"), &why);
        QVERIFY2(a, qPrintable(why));
        VideoHub hub;
        hub.addSource(a);
        hub.setAppOn("memory", true);
        hub.refresh("memory");
        QTRY_VERIFY_WITH_TIMEOUT(!hub.homeLoading("memory"), 30000);
        const QVariantMap card = hub.homeRows("memory").value(0).toMap()["videos"].toList().value(0).toMap();
        QVERIFY(card["screen"].toBool());
        QVERIFY(!card["page"].toBool());
        QSignalSpy ready(&hub, &VideoHub::sceneReady), failed(&hub, &VideoHub::sceneFailed);
        hub.screen("memory", "start", card["id"].toString());
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 30000);
        const QVariantMap first = ready[0][1].toMap();
        QCOMPARE(first["background"].toString(), QStringLiteral("#101218"));
        const QVariantList shapes = first["shapes"].toList();
        QCOMPARE(shapes[0].toMap()["text"].toString(), QStringLiteral("Memory"));
        QCOMPARE(shapes.size(), 2 + 1 + 12 * 2);                        // the words, where you are, and 12 cards
        hub.screen("memory", "key", "ok");                                 // one turned over
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 2, 30000);
        hub.screen("memory", "key", "jump");                               // no such key: not asked
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 30000);
        QCOMPARE(ready.size(), 2);

        // What a scene may hold, and nothing more.
        const QVariantMap s = a->scene(QJsonDocument::fromJson(q("{'background':'red','after':5,'say':'Hello','shapes':["
            "{'kind':'box','x':10,'y':20,'w':30,'h':40,'color':'#abc','radius':1e9},{'kind':'text','x':0,'y':0,'text':'  '},{'kind':'star','x':1},"
            "{'kind':'picture','x':0,'y':0,'w':10,'h':10,'url':'https://elsewhere.org/a.png'},{'kind':'line','x':0,'y':0,'x2':100,'y2':0,'color':'nope'}]}")).object());
        QCOMPARE(s["background"].toString(), QStringLiteral("#0b0c0f"));
        QCOMPARE(s["after"].toInt(), 100);
        QCOMPARE(s["say"].toString(), QStringLiteral("Hello"));
        const QVariantList kept = s["shapes"].toList();
        QCOMPARE(kept.size(), 2);                                          // the box and the line
        QCOMPARE(kept[0].toMap()["radius"].toDouble(), 3000.0);
        QCOMPARE(kept[1].toMap()["color"].toString(), QStringLiteral("#ffffff"));
        hub.forget("memory");

        // No sites: no network at all, not even at home.
        QTcpServer home;
        QVERIFY(home.listen(QHostAddress::LocalHost));
        AppRunner r("offline", "import { app } from \"reely\"; app({ home: async () => { try { await fetch(\"http://127.0.0.1:" + QByteArray::number(home.serverPort())
                                   + "/\"); return \"out\"; } catch (e) { return \"no: \" + e; } } });", {});
        Answer answer;
        wait(r, "home", {}, &answer);
        QVERIFY2(answer.value.toString().startsWith("no: NotCapable"), qPrintable(answer.value.toString() + answer.error));
        QVERIFY(!home.hasPendingConnections());
        // And before "reely": 9 an app without sites isn't one.
        QByteArray none = kGood;
        none.replace("\"sites\":[\"archive.org\",\"a.example.com\"]", "\"sites\":[]");
        QVERIFY(!made(none, "x", &why));
        none.replace("\"reely\":1", "\"reely\":9");
        QVERIFY2(made(none, "x", &why), qPrintable(why));
    }

    // Short messages ("reely": 10): only when allowed, each once, 3 an hour.
    // Charts and maps on a page ("reely": 11): what's good comes through,
    // tidied; what isn't is left out; an older app gets neither.
    void chartsAndMaps()
    {
        if (AppRunner::deno().isEmpty())
            QSKIP("no Deno here");
        const QByteArray code =
            "import { app } from \"reely\"; app({ home: () => [], open: () => ({ title: \"Rain\", read: ["
            "{ chart: { kind: \"bar\", title: \"Rain\", unit: \"mm\", labels: [\"Mon\", \"Tue\", \"Wed\"], series: [{ name: \"Rain\", values: [3, null, 7.5] }] } },"
            "{ chart: { kind: \"line\", labels: [\"a\", \"b\"], series: [{ values: [5, 5] }, { name: \"x\", values: [\"no\", 1] }, {}, {}, { values: [9, 9] }] } },"
            "{ chart: { kind: \"pie\", labels: [\"a\", \"b\"], series: [{ values: [1, 2] }] } },"
            "{ chart: { kind: \"line\", labels: [\"only one\"], series: [{ values: [1] }] } },"
            "{ map: { lat: 52.37, lon: 4.9, zoom: 30, pins: [{ lat: 52.37, lon: 4.9, label: \"Amsterdam\" }, { lat: 200, lon: 0 }] } },"
            "{ map: { pins: [{ lat: 48.2, lon: 16.37 }] } },"
            "{ map: { lat: 99, lon: 0 } },"
            "{ text: \"end\" } ] }) });";
        for (int kit : {11, 10}) {
            QByteArray about = kGood;
            about.replace("\"reely\":1", "\"reely\":" + QByteArray::number(kit));
            auto app = made(about, code);
            VideoHub hub;
            hub.addSource(app.get());
            QVERIFY(hub.setAppOn("harbour", true));
            QSignalSpy page(&hub, &VideoHub::pageLoaded);
            hub.openPage("harbour", "x");
            QTRY_COMPARE_WITH_TIMEOUT(page.size(), 1, 30000);
            const QVariantList blocks = page[0][2].toMap()["read"].toList();
            QStringList kinds;
            for (const QVariant &b : blocks)
                kinds << b.toMap()["kind"].toString();
            if (kit == 10) {
                QCOMPARE(kinds, QStringList({"text"}));
                (void)app.release();
                continue;
            }
            QCOMPARE(kinds, QStringList({"chart", "chart", "map", "map", "text"}));
            const QVariantMap bars = blocks[0].toMap();
            QCOMPARE(bars["type"].toString(), QStringLiteral("bar"));
            QCOMPARE(bars["unit"].toString(), QStringLiteral("mm"));
            QCOMPARE(bars["low"].toDouble(), 0.0);                   // bars stand on 0
            QCOMPARE(bars["high"].toDouble(), 7.5);
            const QVariantList rain = bars["series"].toList()[0].toMap()["values"].toList();
            QCOMPARE(rain.size(), 3);
            QVERIFY(rain[1].isNull());                                // a gap
            const QVariantMap lines = blocks[1].toMap();
            QCOMPARE(lines["series"].toList().size(), 3);             // the empty ones gone, at most four tried
            QVERIFY(lines["high"].toDouble() > lines["low"].toDouble());
            const QVariantMap here = blocks[2].toMap();
            QCOMPARE(here["zoom"].toInt(), 17);
            QCOMPARE(here["pins"].toList().size(), 1);
            QCOMPARE(here["pins"].toList()[0].toMap()["label"].toString(), QStringLiteral("Amsterdam"));
            QCOMPARE(blocks[3].toMap()["lat"].toDouble(), 48.2);      // around its pin
            QCOMPARE(blocks[3].toMap()["zoom"].toInt(), 10);
            (void)app.release();
        }
    }

    // Spoken to ("reely": 12): what it says, and a card to open or play, or
    // words to search for. An older app doesn't listen.
    void voice()
    {
        if (AppRunner::deno().isEmpty())
            QSKIP("no Deno here");
        const QByteArray code =
            "import { app, article } from \"reely\"; app({ home: () => [], voice: (w) =>"
            " w === \"play jazz\" ? { say: \"Jazz FM\", play: { id: \"jazz\", title: \"Jazz FM\", art: \"https://archive.org/j.jpg\" } }"
            " : w === \"open it\" ? { open: article({ id: \"page\", title: \"A page\" }) }"
            " : w === \"look\" ? { search: \"night trains\" } : w === \"odd\" ? { play: { title: \"no id\" } } : {} });";
        for (int kit : {12, 11}) {
            QByteArray about = kGood;
            about.replace("\"reely\":1", "\"reely\":" + QByteArray::number(kit));
            auto app = made(about, code);
            VideoHub hub;
            hub.addSource(app.get());
            QVERIFY(hub.setAppOn("harbour", true));
            QSignalSpy said(&hub, &VideoHub::voiceAnswered);
            hub.ask("harbour", "play jazz");
            QTRY_COMPARE_WITH_TIMEOUT(said.size(), 1, 30000);
            if (kit == 11) {
                QVERIFY(said[0][1].toMap().isEmpty());
                QCOMPARE(said[0][2].toString(), QString());
                QVERIFY(!hub.listens("harbour"));
                (void)app.release();
                continue;
            }
            QVERIFY(hub.listens("harbour"));
            const QVariantMap jazz = said[0][1].toMap();
            QCOMPARE(jazz["say"].toString(), QStringLiteral("Jazz FM"));
            QCOMPARE(jazz["play"].toMap()["key"].toString(), QStringLiteral("harbour:jazz"));
            for (const char *w : {"open it", "look", "odd", "what"})
                hub.ask("harbour", w);
            QTRY_COMPARE_WITH_TIMEOUT(said.size(), 5, 30000);
            QCOMPARE(said[1][1].toMap()["open"].toMap()["title"].toString(), QStringLiteral("A page"));
            QCOMPARE(said[2][1].toMap()["search"].toString(), QStringLiteral("night trains"));
            QVERIFY(said[3][1].toMap().isEmpty());                  // a card without an id isn't one
            QCOMPARE(said[3][2].toString(), QStringLiteral("nothing"));
            QCOMPARE(said[4][2].toString(), QStringLiteral("nothing"));
            (void)app.release();
        }
    }

    void notes()
    {
        if (AppRunner::deno().isEmpty())
            QSKIP("no Deno here");
        QByteArray about = kGood;
        about.replace("\"reely\":1", "\"reely\":10");
        about.chop(1);
        about += ",\"watch\":5}";
        const QByteArray code = "import { app } from \"reely\"; let n = 0; app({ home: () => [], watch: () => { n++; return ["
                                "{ id: \"same\", text: \"Lifts off in 10 minutes\", sub: \"Flight \" + n, art: \"https://archive.org/1.jpg\" },"
                                "{ id: \"x\" + n, text: \"New \" + n }, { id: \"y\" + n, text: \"Other \" + n }, { text: \"no id\" }, { id: \"z\", text: \"\" }]; } });";
        auto made1 = made(about, code);
        QVERIFY(made1);
        OutsideApp *a = made1.release();
        QCOMPARE(a->watchEvery(), 5);
        VideoHub hub;
        hub.addSource(a);
        hub.setAppOn("harbour", true);
        QSettings().remove("videos/notesSeen/harbour");
        QSignalSpy note(&hub, &VideoHub::note);
        hub.setNotesAllowed("harbour", false);
        hub.lookForNotes();
        QTest::qWait(3000);
        QCOMPARE(note.size(), 0);                                   // not allowed: not even asked
        hub.setNotesAllowed("harbour", true);
        hub.lookForNotes();
        QTRY_COMPARE_WITH_TIMEOUT(note.size(), 3, 30000);
        const QVariantMap first = note[0][1].toMap();
        QCOMPARE(first["text"].toString(), QStringLiteral("Lifts off in 10 minutes"));
        QCOMPARE(first["name"].toString(), QStringLiteral("Harbour TV"));
        QCOMPARE(first["art"].toString(), QStringLiteral("https://archive.org/1.jpg"));
        hub.lookForNotes();                                         // not again so soon
        QTest::qWait(1000);
        QCOMPARE(note.size(), 3);
        QByteArray quick = about;
        quick.replace("\"watch\":5", "\"watch\":1");
        QString why;
        QVERIFY(!made(quick, code, &why));
        QVERIFY(why.contains("watch"));
        hub.forget("harbour");
        QVERIFY(!hub.notesAllowed("harbour"));
    }

    // Settings ("reely": 8): what app.json declares, checked; what's chosen,
    // kept apart from the app's own memory; and the app gets it when it asks.
    void settings()
    {
        if (AppRunner::deno().isEmpty())
            QSKIP("no Deno here");
        QString why;
        for (const char *bad : {"[{'id':'A','label':'x','kind':'switch','default':true}]", "[{'id':'a','label':'A','kind':'slider'}]",
                                "[{'id':'a','label':'A','kind':'choice','default':'x','choices':[{'value':'y','label':'Y'},{'value':'z','label':'Z'}]}]",
                                "[{'id':'a','label':'A','kind':'choice','default':'y','choices':[{'value':'y','label':'Y'}]}]", "{}"}) {
            QByteArray about = kGood;
            about.replace("'reely':1", "'reely':8");
            about.chop(1);
            about += ",\"settings\":" + QByteArray(bad).replace('\'', '"') + "}";
            QVERIFY2(!made(about, "x", &why), bad);
            QVERIFY(why.contains("setting"));
        }
        QByteArray about = kGood;
        about.replace("'reely':1", "'reely':8");
        about.chop(1);
        about += q(",'settings':[{'id':'country','label':'Stations from','kind':'choice','default':'','choices':[{'value':'','label':'Everywhere'},{'value':'NL','label':'The Netherlands'}]},"
                   "{'id':'kinds','label':'Rows by kind','kind':'switch','default':true}]}");
        const QByteArray code = "import { app, settings, video } from \"reely\"; app({ home: async () => { const s = await settings(); "
                                "return [{ title: JSON.stringify(s), items: [video({ id: \"1\", title: \"One\" })] }]; } });";
        auto app = made(about, code);
        QVERIFY(app);
        QFile::remove(OutsideApp::settingsPath("harbour"));
        QCOMPARE(app->settings().size(), 2);
        QCOMPARE(app->settings()[0].toMap()["value"].toString(), QString());
        QVERIFY(app->settings()[1].toMap()["value"].toBool());
        QVERIFY(!app->setSetting("country", "FR"));                     // not one of its choices
        QVERIFY(!app->setSetting("kinds", "yes"));
        QVERIFY(!app->setSetting("other", true));
        QVERIFY(app->setSetting("country", "NL"));
        QVERIFY(app->setSetting("kinds", false));
        QString title;
        app->home([&](const QVariantMap &page, const QString &) { title = page["rows"].toList().value(0).toMap()["title"].toString(); });
        QTRY_COMPARE_WITH_TIMEOUT(title, QStringLiteral("{\"country\":\"NL\",\"kinds\":false}"), 30000);
        QVERIFY(!QFile::exists(OutsideApp::memoryPath("harbour")));       // its own memory is something else
        app->forget();
        QVERIFY(!QFile::exists(OutsideApp::settingsPath("harbour")));     // removed completely: gone too
    }

    // Radio and podcasts: reely asks the directories, and plays only what they say.
    void radioAndPodcasts()
    {
        const QString python = QStandardPaths::findExecutable("python3");
        if (AppRunner::deno().isEmpty() || python.isEmpty())
            QSKIP("no Deno or Python here");
        QProcess site;
        site.start(python, {QStringLiteral(REEL_TEST_DIR "/fake_listening.py")});
        QVERIFY(site.waitForReadyRead(10000));
        const QByteArray at = "http://127.0.0.1:" + site.readLine().trimmed().split(' ').last();
        qputenv("REEL_RADIO", at);
        qputenv("REEL_APPLE", at);
        Listening listening;
        QString why;
        VideoHub hub;
        OutsideApp *radio = OutsideApp::load(QStringLiteral(REEL_TEST_DIR "/store-apps/radio"), &why);
        QVERIFY2(radio, qPrintable(why));
        OutsideApp *pods = OutsideApp::load(QStringLiteral(REEL_TEST_DIR "/store-apps/podcasts"), &why);
        QVERIFY2(pods, qPrintable(why));
        hub.addSource(radio);
        hub.addSource(pods);
        hub.setAppOn("radio", true);
        hub.refresh("radio");
        QTRY_VERIFY_WITH_TIMEOUT(!hub.homeLoading("radio"), 30000);
        QVERIFY2(!hub.homeRows("radio").isEmpty(), qPrintable(hub.homeError("radio")));
        const QVariantList stations = hub.homeRows("radio")[0].toMap()["videos"].toList();
        QStringList names;
        for (const QVariant &s : stations)
            names << s.toMap()["title"].toString();
        QCOMPARE(names, QStringList({"Night Jazz", "Classic Hour", "News Now"}));     // once each, and none at home
        const QVariantMap jazz = stations[0].toMap();
        QVERIFY(jazz["sound"].toBool());
        QVERIFY(!jazz["page"].toBool());
        QCOMPARE(jazz["shape"].toString(), QStringLiteral("square"));
        QCOMPARE(jazz["thumbUrl"].toString(), QString(at + "/art/station1.png"));       // reely's own find
        QCOMPARE(jazz["channel"].toString(), QStringLiteral("Netherlands · jazz, smooth"));
        QVERIFY(radio->address(QString(at + "/art/station3.png")).isEmpty());          // what it didn't hand out

        QSignalSpy ready(&hub, &VideoHub::soundReady), failed(&hub, &VideoHub::soundFailed);
        hub.listen(jazz);
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 30000);
        QVariantMap track = ready[0][1].toMap();
        QCOMPARE(track["url"].toString(), QString(at + "/sound/station1.mp3"));
        QCOMPARE(track["title"].toString(), QStringLiteral("Night Jazz"));
        QCOMPARE(track["album"].toString(), QStringLiteral("Radio"));
        QVERIFY(track["outside"].toBool() && track["live"].toBool());
        // An id that isn't Radio Browser's, or a station at home, never plays.
        QVariantMap other = jazz;
        other["id"] = "00000003-1111-4222-8333-000000000003";
        hub.listen(other);
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 30000);

        // A podcast: its page from the feed, and an episode from there too.
        QSignalSpy page(&hub, &VideoHub::pageLoaded);
        hub.openPage("podcasts", "1001");
        QTRY_COMPARE_WITH_TIMEOUT(page.size(), 1, 30000);
        const QVariantMap p = page[0][2].toMap();
        QCOMPARE(p["title"].toString(), QStringLiteral("Slow Trains"));
        QCOMPARE(p["text"].toString(), QStringLiteral("Trains that take their time.\nEvery week."));
        QCOMPARE(p["art"].toString(), QString(at + "/art/slow.jpg"));
        const QVariantList episodes = p["rows"].toList()[0].toMap()["videos"].toList();
        QCOMPARE(episodes.size(), 3);                                                   // not the one at home
        QCOMPARE(episodes[1].toMap()["title"].toString(), QStringLiteral("Bread & coffee on board"));
        QCOMPARE(episodes[1].toMap()["durationSec"].toInt(), 2723);
        QCOMPARE(episodes[1].toMap()["thumbUrl"].toString(), QString(at + "/art/ep2.jpg"));
        QCOMPARE(episodes[0].toMap()["thumbUrl"].toString(), QString(at + "/art/slow.jpg"));    // the podcast's own
        hub.listen(episodes[1].toMap());
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 2, 30000);
        track = ready[1][1].toMap();
        QCOMPARE(track["url"].toString(), QString(at + "/sound/ep2.mp3"));
        QCOMPARE(track["artist"].toString(), QStringLiteral("Slow Trains"));
        QVERIFY(!track["live"].toBool());

        hub.forget("radio");
        hub.forget("podcasts");
        qunsetenv("REEL_RADIO");
        qunsetenv("REEL_APPLE");
        site.kill();
        site.waitForFinished();
    }

    // memory in apps/reely.ts: kept over a restart, only its own, gone with the app.
    void remembers()
    {
        if (AppRunner::deno().isEmpty())
            QSKIP("no Deno here");
        const QByteArray code = "import { app, memory, video, youtube } from \"reely\"; app({ home: async () => { const n = (await memory.get<number>(\"n\") ?? 0) + 1;"
            " await memory.set(\"n\", n); return [{ title: \"Time \" + n, items: [video({ id: \"1\", title: \"One\" })] }]; },"
            " open: async (id) => { if (id === \"big\") await memory.set(\"big\", \"x\".repeat(70000)); if (id === \"tube\") await youtube.search(\"x\"); return { title: id }; } });";
        QByteArray five = kGood;
        five.replace("\"reely\":1", "\"reely\":5");
        const QString file = OutsideApp::memoryPath("harbour");
        QFile::remove(file);
        for (int run = 1; run <= 2; ++run) {
            const auto a = made(five, code);
            Answer x;
            wait(*a->runner(), "home", {}, &x);
            QCOMPARE(x.value[0]["title"].toString(), QStringLiteral("Time %1").arg(run));
        }
        const auto a = made(five, code);
        Answer big, tube;
        wait(*a->runner(), "open", "big", &big);
        QVERIFY(big.error.contains("64 kB"));
        wait(*a->runner(), "open", "tube", &tube);
        QVERIFY2(tube.error.contains("youtube.com"), qPrintable(tube.error));
        QVERIFY(QFile::exists(file) && !contents(file).contains("xxx"));
        a->forget();
        QVERIFY(!QFile::exists(file));
    }

    // The app that comes along, with a stand-in for its website.
    void oldFilms()
    {
        const QString python = QStandardPaths::findExecutable("python3");
        if (AppRunner::deno().isEmpty() || python.isEmpty())
            QSKIP("no Deno or Python here");
        QProcess site;
        site.start(python, {QStringLiteral(REEL_TEST_DIR "/fake_archive.py")});
        QVERIFY(site.waitForReadyRead(10000));
        const QByteArray port = site.readLine().trimmed().split(' ').last();
        qputenv("REEL_APPS_SITE", "https://archive.org=http://127.0.0.1:" + port);
        QString why;
        OutsideApp *a = OutsideApp::load(QStringLiteral(REEL_TEST_DIR "/../apps/old-films"), &why);
        QVERIFY2(a, qPrintable(why));
        VideoHub hub;
        hub.addSource(a);
        hub.setAppOn("old-films", true);
        hub.refresh("old-films");
        QTRY_VERIFY_WITH_TIMEOUT(!hub.homeLoading("old-films"), 30000);
        const QVariantList rows = hub.homeRows("old-films");
        QVERIFY(rows.size() >= 4);
        const QVariantMap general = rows[0].toMap()["videos"].toList()[1].toMap();
        QCOMPARE(general["title"].toString(), QStringLiteral("The General"));      // not "(1926) [HD]"
        QSignalSpy page(&hub, &VideoHub::pageLoaded), found(&hub, &VideoHub::streamResolved);
        hub.openPage("old-films", general["id"].toString());
        QTRY_COMPARE_WITH_TIMEOUT(page.size(), 1, 30000);
        const QVariantMap p = page[0][2].toMap();
        QCOMPARE(p["facts"].toString(), QStringLiteral("1926 · 1h 18m · Studio"));
        QCOMPARE(p["text"].toString(), QStringLiteral("What happens in The General & after.\nA second line."));
        QVERIFY(!p["rows"].toList().isEmpty());
        QVERIFY(hub.resolve(general));
        QTRY_COMPARE_WITH_TIMEOUT(found.size(), 1, 30000);
        QVERIFY(found[0][1].toMap()["url"].toString().endsWith("/download/TheGeneral/part%201/film%20%231.mp4"));
        QVariantList got;
        bool done = false;
        hub.find("old-films", "Phantom (opera)", [&](const QVariantList &v, const QString &) { got = v; done = true; });
        QTRY_VERIFY_WITH_TIMEOUT(done, 30000);
        QCOMPARE(got.size(), 1);
        site.kill();
        site.waitForFinished();
    }
};

QTEST_GUILESS_MAIN(TestOutside)
#include "test_outside.moc"
