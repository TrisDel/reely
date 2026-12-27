// The store, against a folder served on this computer and signed with a key
// made here: what gets in, what doesn't, updates, questions, taking back.
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

#include "apps/AppStore.h"
#include "ui/AppShelf.h"
#include "videos/VideoHub.h"

namespace {
bool put(const QString &path, const QByteArray &what)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(what) == what.size();
}
QByteArray contents(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
bool openssl(const QStringList &args) { return QProcess::execute("openssl", args) == 0; }

// What main.cpp joins together.
struct Box {
    VideoHub hub;
    AppShelf shelf;
    AppStore store;
    QStringList failed;
    Box()
    {
        shelf.addApp("tv", "TV", "");
        store.setHub(&hub);
        const auto know = [this](const QString &key) {
            const QVariantMap about = hub.about(key);
            shelf.addApp(key, about["name"].toString(), about["about"].toString(), about);
        };
        const auto follow = [this] {
            for (const QVariant &v : hub.apps())
                shelf.place(v.toMap()["id"].toString());
        };
        for (const QVariant &v : hub.allApps())
            know(v.toMap()["id"].toString());
        follow();
        QObject::connect(&shelf, &AppShelf::switched, &hub, [this](const QString &key, bool on) { hub.setAppOn(key, on); });
        shelf.setErasable({}, [this](const QString &key) { return hub.kept(key); },
                          [this](const QString &key) { hub.forget(key); store.forget(key); });
        shelf.setStore([this] { return store.offers(); }, [this](const QString &k) { return store.note(k); },
                       [this](const QString &k) { return store.add(k); }, [this](const QString &k) { return store.allow(k); });
        QObject::connect(&store, &AppStore::changed, &shelf, &AppShelf::touch);
        QObject::connect(&store, &AppStore::added, &shelf, [this](const QString &key) { shelf.place(key); });
        QObject::connect(&store, &AppStore::arrived, &shelf, [know, follow](const QString &key) { know(key); follow(); });
        QObject::connect(&store, &AppStore::failed, &shelf, [this](const QString &key) { failed << key; });
        QObject::connect(&hub, &VideoHub::appsChanged, &shelf, [this] {
            for (const QString &key : shelf.outsideKeys())
                if (hub.about(key).isEmpty())
                    shelf.dropApp(key);
        });
    }
    QVariantMap card(const QString &key) const
    {
        for (const QVariant &v : shelf.all())
            if (v.toMap()["key"].toString() == key)
                return v.toMap();
        return {};
    }
    QString version(const QString &key) const { return hub.about(key)["version"].toString(); }
};
} // namespace

class TestStore : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    QProcess m_site;
    qint64 m_serial = 0;

    struct Made { QString id, version; QStringList sites; int kit = 1; };
    // Publish these. spoil: change something after the list was made.
    bool publish(const QList<Made> &apps, const QJsonArray &pulled = {}, const std::function<void()> &spoil = {}, qint64 serial = 0)
    {
        QJsonArray list;
        for (const Made &m : apps) {
            const QString path = QStringLiteral("apps/%1/%2").arg(m.id, m.version);
            const QJsonObject about{{"id", m.id}, {"name", m.id.toUpper()}, {"version", m.version}, {"reely", m.kit}, {"about", "About it"}, {"by", "Sam"},
                                    {"licence", "MIT"}, {"sites", QJsonArray::fromStringList(m.sites)}};
            const QHash<QString, QByteArray> files{{"app.json", QJsonDocument(about).toJson()}, {"main.ts", "// " + m.version.toUtf8()}, {"icon.png", "picture of " + m.id.toUtf8()}};
            QJsonObject sums, entry = about;
            for (auto it = files.cbegin(); it != files.cend(); ++it) {
                if (!put(m_dir.filePath("site/" + path + "/" + it.key()), it.value()))
                    return false;
                sums[it.key()] = QString::fromLatin1(QCryptographicHash::hash(it.value(), QCryptographicHash::Sha256).toHex());
            }
            entry["path"] = path;
            entry["files"] = sums;
            list.append(entry);
        }
        m_serial = serial ? serial : m_serial + 1;
        if (!put(m_dir.filePath("site/index.json"), QJsonDocument(QJsonObject{{"format", 1}, {"serial", m_serial}, {"apps", list}, {"pulled", pulled}}).toJson())
            || !openssl({"pkeyutl", "-sign", "-rawin", "-inkey", m_dir.filePath("key"), "-in", m_dir.filePath("site/index.json"), "-out", m_dir.filePath("site/index.json.sig")}))
            return false;
        if (spoil)
            spoil();
        return true;
    }
    // Reads the list now, and everything that follows from it.
    static bool look(Box &b)
    {
        b.store.refresh(true);
        const bool read = QTest::qWaitFor([&] { return !b.store.checking(); }, 10000);
        QTest::qWait(250);
        return read && b.store.problem().isEmpty();
    }

private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName("reely-test-store");
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(openssl({"genpkey", "-algorithm", "ed25519", "-out", m_dir.filePath("key")}));
        QVERIFY(openssl({"pkey", "-in", m_dir.filePath("key"), "-pubout", "-out", m_dir.filePath("pub")}));
        QVERIFY(QDir().mkpath(m_dir.filePath("site")));
        m_site.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        m_site.setStandardErrorFile(QProcess::nullDevice());
        m_site.start("python3", {"-u", "-c", "import http.server as h,functools as f,sys\ns=h.ThreadingHTTPServer(('127.0.0.1',0),f.partial(h.SimpleHTTPRequestHandler,directory=sys.argv[1]))\nprint(s.server_port)\ns.serve_forever()",
                                 m_dir.filePath("site")});
        QVERIFY(m_site.waitForReadyRead(10000));
        qputenv("REEL_STORE", "http://127.0.0.1:" + m_site.readLine().trimmed() + "/");
        qputenv("REEL_STORE_KEY", m_dir.filePath("pub").toUtf8());
    }
    void cleanupTestCase() { m_site.kill(); m_site.waitForFinished(); }
    void init()
    {
        QSettings().clear();
        QDir(AppStore::folder()).removeRecursively();
        QDir(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/reely/store").removeRecursively();
        QFile::remove(VideoHub::storePath());
        QDir(m_dir.filePath("site")).removeRecursively();
        QDir().mkpath(m_dir.filePath("site"));
    }

    void addedAndUpdated()
    {
        QVERIFY(publish({{"harbour", "1.0.0", {"a.example.org"}}, {"trains", "1.0.0", {"b.example.org"}}}));
        {
            Box b;
            QVERIFY(look(b));
            QStringList keys = b.shelf.keys();
            keys.sort();
            QCOMPARE(keys, (QStringList{"harbour", "trains", "tv"}));
            QVERIFY(b.card("harbour")["icon"].toString().isEmpty());    // its picture only once its card is seen
            b.store.wantIcon("harbour");
            QTRY_VERIFY(!b.card("harbour")["icon"].toString().isEmpty());
            const QVariantMap c = b.card("harbour");
            QCOMPARE(c["on"].toBool(), false);
            QCOMPARE(c["by"].toString(), QStringLiteral("Sam"));
            QVERIFY(QFile::exists(QUrl(c["icon"].toString()).toLocalFile()));
            QVERIFY(b.hub.allApps().isEmpty());              // only looked at so far
            QVERIFY(b.shelf.setOn("harbour", true));
            QVERIFY(b.card("harbour")["adding"].toBool());
            QTRY_VERIFY(b.shelf.isOn("harbour"));
            QCOMPARE(b.version("harbour"), QStringLiteral("1.0.0"));
            QVERIFY(!b.card("harbour").contains("adding"));
            QCOMPARE(b.hub.apps().size(), 1);
            QVERIFY(!b.shelf.setOn("nope", true));
        }
        // After a restart, without the store.
        const QByteArray site = qgetenv("REEL_STORE");
        qputenv("REEL_STORE", "http://127.0.0.1:1/");
        {
            Box b;
            QCOMPARE(b.version("harbour"), QStringLiteral("1.0.0"));
            QVERIFY(b.shelf.isOn("harbour"));
            QCOMPARE(b.shelf.keys().size(), 3);              // the list as it was
            QVERIFY(!look(b));
            QVERIFY(b.store.problem().contains("can't be reached"));
            QVERIFY(b.shelf.isOn("harbour"));
        }
        qputenv("REEL_STORE", site);
        // A new version, by itself.
        QVERIFY(publish({{"harbour", "1.0.1", {"a.example.org"}}}));
        Box b;
        QVERIFY(look(b));
        QTRY_COMPARE(b.version("harbour"), QStringLiteral("1.0.1"));
        QVERIFY(b.shelf.isOn("harbour"));
        QCOMPARE(QDir(AppStore::folder() + "/harbour").entryList(QDir::Dirs | QDir::NoDotAndDotDot), QStringList{"1.0.1"});
        QCOMPARE(b.shelf.keys(), (QStringList{"tv", "harbour"}));      // trains left the store
        // Removed completely: only in the store again.
        QVERIFY(b.shelf.erase("harbour"));
        QVERIFY(!QDir(AppStore::folder() + "/harbour").exists());
        QVERIFY(b.hub.allApps().isEmpty());
        QCOMPARE(b.card("harbour")["on"].toBool(), false);
        QVERIFY(b.shelf.setOn("harbour", true));
        QTRY_VERIFY(b.shelf.isOn("harbour"));
    }

    void moreWebsitesAsk()
    {
        QVERIFY(publish({{"harbour", "1.0.0", {"a.example.org"}}}));
        Box b;
        QVERIFY(look(b));
        QVERIFY(b.shelf.setOn("harbour", true));
        QTRY_VERIFY(b.shelf.isOn("harbour"));
        QVERIFY(!b.shelf.allow("harbour"));                  // nothing to say yes to
        QVERIFY(publish({{"harbour", "1.1.0", {"a.example.org", "c.example.org"}}}));
        QVERIFY(look(b));
        QCOMPARE(b.version("harbour"), QStringLiteral("1.0.0"));
        const QVariantMap update = b.card("harbour")["update"].toMap();
        QCOMPARE(update["version"].toString(), QStringLiteral("1.1.0"));
        QCOMPARE(update["sites"].toStringList(), QStringList{"c.example.org"});
        QVERIFY(b.shelf.allow("harbour"));
        QTRY_COMPARE(b.version("harbour"), QStringLiteral("1.1.0"));
        QVERIFY(!b.card("harbour").contains("update"));
        QVERIFY(publish({{"harbour", "1.1.1", {"c.example.org"}}}));   // fewer: no question
        QVERIFY(look(b));
        QTRY_COMPARE(b.version("harbour"), QStringLiteral("1.1.1"));
    }

    // A game without the internet: in the list, added, and kept up to date.
    void withoutSites()
    {
        QVERIFY(publish({{"harbour", "1.1.1", {"c.example.org"}}, {"cards", "1.0.0", {}, 9}}));
        Box b;
        QVERIFY(look(b));
        QVERIFY(!b.card("cards").isEmpty());
        QVERIFY(b.shelf.setOn("cards", true));
        QTRY_COMPARE(b.version("cards"), QStringLiteral("1.0.0"));
        QVERIFY(publish({{"harbour", "1.1.1", {"c.example.org"}}, {"cards", "1.0.1", {}, 9}}));
        QVERIFY(look(b));
        QTRY_COMPARE(b.version("cards"), QStringLiteral("1.0.1"));          // nothing more to agree to
        QVERIFY(publish({{"harbour", "1.1.1", {"c.example.org"}}, {"cards", "1.1.0", {"d.example.org"}, 9}}));
        QVERIFY(look(b));
        QCOMPARE(b.version("cards"), QStringLiteral("1.0.1"));              // the internet: that's asked first
        QCOMPARE(b.card("cards")["update"].toMap()["sites"].toStringList(), QStringList{"d.example.org"});
    }

    // NBA was part of reely and is an app of the store now.
    void movedOut()
    {
        const auto start = [this](const QStringList &order, const QStringList &removed, bool used) {
            init();
            QSettings s;
            if (!order.isEmpty())
                s.setValue("home/order", order);
            s.setValue("home/removed", removed);
            s.setValue("store/checkedAt", QDateTime::currentDateTimeUtc());
            AppStore::moveOut("harbour", {"archive.org"}, used);
            AppStore::moveOut("harbour", {"archive.org"}, true);          // once
        };
        start({}, {}, true);
        {
            QVERIFY(publish({{"harbour", "1.0.0", {"archive.org"}}}));
            Box b;
            QTRY_VERIFY(b.shelf.isOn("harbour"));       // by itself
            QStringList on;
            for (const QVariant &v : b.shelf.all())
                if (v.toMap()["on"].toBool())
                    on << v.toMap()["key"].toString();
            QCOMPARE(on.mid(0, 2), (QStringList{"tv", "harbour"}));
        }
        // With the others it had around it: right where it was.
        const QStringList builtIn{"tv", "games", "harbour", "music"};
        for (const auto &[order, removed, want] : {std::tuple{QStringList{}, QStringList{}, QStringList{"tv", "games", "harbour", "music"}},
                                                   std::tuple{QStringList{"tv", "nba"}, QStringList{"games"}, QStringList{"tv", "nba", "harbour", "music"}},
                                                   std::tuple{QStringList{"harbour", "tv"}, QStringList{}, QStringList{"harbour", "tv"}}}) {
            init();
            QSettings s;
            if (!order.isEmpty())
                s.setValue("home/order", order);
            s.setValue("home/removed", removed);
            AppStore::moveOut("harbour", {"archive.org"}, true, builtIn);
            QCOMPARE(s.value("home/order").toStringList(), want);
            QVERIFY(s.value("videos/added").toStringList().contains("harbour"));
        }
        for (const bool used : {true, false}) {         // taken off, or never there: only in the store
            start({"tv"}, used ? QStringList{"harbour"} : QStringList{}, used);
            QVERIFY(publish({{"harbour", "1.0.0", {"archive.org"}}}));
            Box b;
            QTRY_VERIFY(!b.card("harbour").isEmpty());
            QVERIFY(!b.shelf.isOn("harbour"));
        }
    }

    // Looked an hour ago, but reely itself was updated since.
    void lookAfterAnUpdate()
    {
        QVERIFY(publish({{"harbour", "1.0.0", {"a.example.org"}}}));
        QCoreApplication::setApplicationVersion("1.0");
        { Box b; QVERIFY(look(b)); QVERIFY(b.store.add("harbour")); QTRY_COMPARE(b.version("harbour"), QStringLiteral("1.0.0")); }
        QVERIFY(publish({{"harbour", "1.1.0", {"a.example.org"}}}));
        { Box b; QTest::qWait(700); QCOMPARE(b.version("harbour"), QStringLiteral("1.0.0")); }
        QCoreApplication::setApplicationVersion("1.1");
        { Box b; QTRY_COMPARE(b.version("harbour"), QStringLiteral("1.1.0")); }
    }

    void takenBack()
    {
        QVERIFY(publish({{"harbour", "1.0.0", {"a.example.org"}}}));
        Box b;
        QVERIFY(look(b));
        QVERIFY(b.shelf.setOn("harbour", true));
        QTRY_VERIFY(b.shelf.isOn("harbour"));
        QVERIFY(publish({}, {QJsonObject{{"id", "harbour"}, {"why", "It was no good."}}, QJsonObject{{"id", "other"}, {"why", "x"}}}));
        QVERIFY(look(b));
        QCOMPARE(b.card("harbour")["pulled"].toString(), QStringLiteral("It was no good."));
        QVERIFY(b.shelf.isOn("harbour"));                    // its tile says so
        b.hub.refresh("harbour", true);
        QTRY_VERIFY(b.hub.homeError("harbour").contains("no longer available"));
        {
            Box again;                                       // and after a restart
            QVERIFY(again.card("harbour").contains("pulled"));
        }
        QVERIFY(!b.store.add("harbour"));
        QVERIFY(b.shelf.erase("harbour"));
        QVERIFY(b.card("harbour").isEmpty());                // not offered either
    }

    void nothingElseGetsIn()
    {
        const QList<Made> apps{{"harbour", "1.0.0", {"a.example.org"}}};
        const QString list = m_dir.filePath("site/index.json"), path = m_dir.filePath("site/apps/harbour/1.0.0/");
        const auto refused = [&] { Box b; const bool fine = look(b); return !fine && b.shelf.keys().size() == 1; };
        // The list changed after it was signed; another signature; none.
        QVERIFY(publish(apps, {}, [&] { put(list, contents(list).replace("a.example.org", "e.example.org")); }));
        QVERIFY(refused());
        QVERIFY(publish(apps, {}, [&] { put(list + ".sig", QByteArray(64, 'x')); }));
        QVERIFY(refused());
        QVERIFY(publish(apps, {}, [&] { QFile::remove(list + ".sig"); }));
        QVERIFY(refused());
        // Files that aren't what the list says.
        for (const char *name : {"app.json", "main.ts"}) {
            QVERIFY(publish(apps, {}, [&] { put(path + name, "something else"); }));
            Box b;
            QVERIFY(look(b));
            QVERIFY(b.shelf.setOn("harbour", true));
            QTRY_COMPARE(b.failed, QStringList{"harbour"});
            QVERIFY(!b.shelf.isOn("harbour"));
            QVERIFY(!QDir(AppStore::folder() + "/harbour").exists() || QDir(AppStore::folder() + "/harbour").isEmpty());
        }
        QVERIFY(publish(apps, {}, [&] { put(path + "icon.png", "something else"); }));
        {
            QDir(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/reely/store").removeRecursively();
            Box b;
            QVERIFY(look(b));
            b.store.wantIcon("harbour");
            QTest::qWait(1000);
            QCOMPARE(b.card("harbour")["icon"].toString(), QString());   // a wrong picture isn't taken
        }
        // An older list, though rightly signed.
        QVERIFY(publish(apps, {}, {}, 1000));
        { Box b; QVERIFY(look(b)); }
        QVERIFY(publish({}, {}, {}, 999));
        { Box b; QVERIFY(!look(b)); QCOMPARE(b.shelf.keys().size(), 2); }
        // Entries that make no sense don't take the good ones along.
        QVERIFY(publish({{"harbour", "1.0.0", {"a.example.org"}}, {"router", "1.0.0", {"router.lan"}}, {"../x", "1.0.0", {"a.example.org"}}, {"v", "1", {"a.example.org"}}}, {}, {}, 1001));
        { Box b; QVERIFY(look(b)); QCOMPARE(b.shelf.keys(), (QStringList{"tv", "harbour"})); }
        m_serial = 2000;
    }

    // A backup put back on a new box: the apps that were there come again.
    void afterABackup()
    {
        QVERIFY(publish({{"harbour", "1.0.0", {"a.example.org"}}, {"trains", "1.0.0", {"b.example.org"}}}));
        QSettings().setValue("videos/added", QStringList{"harbour", "trains"});
        QSettings().setValue("home/order", QStringList{"harbour", "tv", "trains"});
        QSettings().setValue("store/sites/harbour", QStringList{"a.example.org"});     // trains: never agreed
        Box b;
        QVERIFY(look(b));
        QTRY_VERIFY(b.shelf.isOn("harbour"));
        QVERIFY(!b.shelf.isOn("trains"));
        QCOMPARE(b.shelf.all().first().toMap()["key"].toString(), QStringLiteral("harbour"));
    }
};

QTEST_GUILESS_MAIN(TestStore)
#include "test_store.moc"
