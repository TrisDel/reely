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
            q("{'id':'x1','name':'X','reely':5,'sites':['a.org']}"), q("{'id':'x1','name':'X','reely':1,'sites':[]}"),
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
        QVERIFY(!made(q("{'id':'courts','name':'Courts','reely':5,'sites':['youtube.com']}")));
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
