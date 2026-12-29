// The games library against a fake ROM tree, fake libretro dir and a
// stand-in retroarch (REEL_GAMES_DIR / REEL_LIBRETRO_DIR / REEL_RETROARCH,
// like REEL_YTDLP for the highlights).
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtGlobal>   // qFatal, qPrintable
#include <QProcess>
#include <QSaveFile>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QSettings>
#include <QTest>

#include "games/BoxArt.h"
#include "core/AudioLevel.h"
#include "games/GameDetails.h"
#include "games/GameLibrary.h"

#include <QBuffer>
#include <QImage>

static void writeFile(const QString &path, const QByteArray &content = QByteArrayLiteral("#!"))
{
    QFile f(path);
    // Never inside Q_ASSERT: a disabled assert skips the open() call.
    if (!f.open(QIODevice::WriteOnly))
        qFatal("can't create %s", qPrintable(path));
    f.write(content);
    f.close();
    f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
}

// What the Games installer would write.
static void writeStatus(const QString &dir, const QJsonObject &fields)
{
    QJsonObject o = fields;
    o.insert("updated", QDateTime::currentSecsSinceEpoch());
    // Renamed into place, as the installer does: never read half-written.
    QSaveFile f(dir + "/status.json");
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(o).toJson()) < 0 || !f.commit())
        qFatal("can't write the status");
}

class TestGames : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        qputenv("REEL_BOXART_URL", "http://127.0.0.1:9");   // no box art from the internet in tests
    }

    void systemsAppearOnlyWithRomsAndCores()
    {
        QStandardPaths::setTestModeEnabled(true);
        QTemporaryDir games, cores;
        // ROMs in three folders, one folder empty, one unknown extension.
        QDir().mkpath(games.filePath("nes"));
        QDir().mkpath(games.filePath("snes"));
        QDir().mkpath(games.filePath("gba"));
        writeFile(games.filePath("nes/mario.nes"));
        writeFile(games.filePath("nes/zelda.fds"));
        writeFile(games.filePath("nes/ignore.txt"));
        writeFile(games.filePath("snes/metroid.sfc"));
        writeFile(cores.filePath("nestopia_libretro.so"));
        writeFile(cores.filePath("mgba_libretro.so"));
        // snes9x core deliberately absent -> the snes folder must not show.
        qputenv("REEL_GAMES_DIR", games.path().toUtf8());
        qputenv("REEL_LIBRETRO_DIR", cores.path().toUtf8());
        // No system RetroArch here (and none needed): a stand-in binary.
        const QString fake = cores.filePath("fake-retroarch");
        writeFile(fake, QStringLiteral("#!/bin/sh\nexit 0\n").toUtf8());
        qputenv("REEL_RETROARCH", fake.toUtf8());

        GameLibrary library;
        QVERIFY(library.available());
        QCOMPARE(library.systems().size(), 1);   // only nes: snes lacks its core, gba is empty
        const QVariantMap nes = library.systems().at(0).toMap();
        QCOMPARE(nes.value("id").toString(), QStringLiteral("nes"));
        QCOMPARE(nes.value("romCount").toInt(), 2);   // .txt filtered out
        QCOMPARE(nes.value("roms").toList().size(), 2);

        // Installing the missing core makes the system appear on refresh.
        writeFile(cores.filePath("snes9x_libretro.so"));
        QSignalSpy spy(&library, &GameLibrary::changed);
        library.refresh();
        QCOMPARE(spy.count(), 1);
        QCOMPARE(library.systems().size(), 2);   // snes9x core landed

        qunsetenv("REEL_GAMES_DIR");
        qunsetenv("REEL_LIBRETRO_DIR");
        qunsetenv("REEL_RETROARCH");
    }

    void importAndDeleteRoms()
    {
        QStandardPaths::setTestModeEnabled(true);
        QTemporaryDir games, cores;
        writeFile(cores.filePath("nestopia_libretro.so"));
        const QString fake = cores.filePath("fake-retroarch");
        writeFile(fake, QStringLiteral("#!/bin/sh\nexit 0\n").toUtf8());
        qputenv("REEL_GAMES_DIR", games.path().toUtf8());
        qputenv("REEL_LIBRETRO_DIR", cores.path().toUtf8());
        qputenv("REEL_RETROARCH", fake.toUtf8());

        GameLibrary library;
        // No ROMs yet: nothing on the TV, but the web page lists the system,
        // with its extensions, so the first ROM can be uploaded.
        QVERIFY(library.systems().isEmpty());
        QCOMPARE(library.installedSystems().size(), 1);
        const QVariantMap nes = library.installedSystems().at(0).toMap();
        QCOMPARE(nes.value("id").toString(), QStringLiteral("nes"));
        QCOMPARE(nes.value("extensions").toStringList(), QStringList({"nes", "fds"}));
        QCOMPARE(nes.value("romCount").toInt(), 0);

        QVERIFY(library.importRom(QStringLiteral("nes"), QStringLiteral("mario.nes"),
                                  QByteArrayLiteral("ROM-DATA")));
        QCOMPARE(library.systems().size(), 1);
        // Upper-case extensions count too.
        QVERIFY(library.importRom(QStringLiteral("nes"), QStringLiteral("Zelda.NES"), QByteArrayLiteral("Z")));
        QCOMPARE(library.systems().at(0).toMap().value("romCount").toInt(), 2);
        QVERIFY(library.deleteRom(QStringLiteral("nes"), QStringLiteral("Zelda.NES")));
        // Hidden files and links planted in the folder are refused.
        QVERIFY(!library.importRom(QStringLiteral("nes"), QStringLiteral(".hidden.nes"), QByteArrayLiteral("x")));
        QVERIFY(QFile::link(games.filePath("elsewhere"), games.filePath("nes/link.nes")));
        QVERIFY(!library.importRom(QStringLiteral("nes"), QStringLiteral("link.nes"), QByteArrayLiteral("x")));
        QVERIFY(!QFile::exists(games.filePath("elsewhere")));
        QVERIFY(library.lastError().contains(QStringLiteral("link")));
        QFile::remove(games.filePath("nes/link.nes"));
        // Guard rails: wrong extension, traversal, oversized, unknown system.
        QVERIFY(!library.importRom(QStringLiteral("nes"), QStringLiteral("evil.txt"), QByteArrayLiteral("x")));
        QVERIFY(library.lastError().contains(QStringLiteral(".nes")));   // says what it takes
        QVERIFY(!library.importRom(QStringLiteral("nes"), QStringLiteral("../out.nes"), QByteArrayLiteral("x")));
        QVERIFY(!library.importRom(QStringLiteral("nes"), QStringLiteral("big.nes"), QByteArray(70 * 1024 * 1024, '\0')));
        QVERIFY(!library.importRom(QStringLiteral("nope"), QStringLiteral("x.nes"), QByteArrayLiteral("x")));

        QVERIFY(QFile::exists(games.filePath("nes/mario.nes")));
        QVERIFY(library.deleteRom(QStringLiteral("nes"), QStringLiteral("mario.nes")));
        QVERIFY(!QFile::exists(games.filePath("nes/mario.nes")));
        QVERIFY(library.systems().isEmpty());
        QVERIFY(!library.deleteRom(QStringLiteral("nes"), QStringLiteral("mario.nes")));

        qunsetenv("REEL_GAMES_DIR");
        qunsetenv("REEL_LIBRETRO_DIR");
        qunsetenv("REEL_RETROARCH");
    }

    void runningFollowsTheEmulatorProcess()
    {
        QStandardPaths::setTestModeEnabled(true);
        QTemporaryDir games, cores;
        QDir().mkpath(games.filePath("gb"));
        writeFile(games.filePath("gb/pokemon.gb"));
        writeFile(cores.filePath("gambatte_libretro.so"));
        // A stand-in emulator: sleeps briefly, then exits like RetroArch would.
        const QString fake = cores.filePath("fake-retroarch");
        writeFile(fake, QStringLiteral("#!/bin/sh\necho \"$@\" > '%1'\nsleep 0.3\n")
                            .arg(cores.filePath("args")).toUtf8());
        qputenv("REEL_GAMES_DIR", games.path().toUtf8());
        qputenv("REEL_LIBRETRO_DIR", cores.path().toUtf8());
        qputenv("REEL_RETROARCH", fake.toUtf8());

        GameLibrary library;
        QVERIFY(library.available());
        QCOMPARE(library.systems().size(), 1);
        QVERIFY(!library.running());

        QSignalSpy started(&library, &GameLibrary::runningChanged);
        library.play(QStringLiteral("gb"), QStringLiteral("pokemon.gb"));
        QCOMPARE(started.count(), 1);
        QVERIFY(library.running());
        // reely's own settings (Esc leaves at once) ride on top of the config.
        QTRY_VERIFY(QFile::exists(cores.filePath("args")));
        QFile args(cores.filePath("args"));
        QVERIFY(args.open(QIODevice::ReadOnly));
        const QString line = QString::fromUtf8(args.readAll());
        QVERIFY2(line.contains(QStringLiteral("--appendconfig")) && line.contains(QStringLiteral("reely-overrides.cfg")),
                 qPrintable(line));
        // Playing again while one runs is a no-op.
        library.play(QStringLiteral("gb"), QStringLiteral("pokemon.gb"));

        QSignalSpy stopped(&library, &GameLibrary::runningChanged);
        QTRY_VERIFY(!library.running());
        QCOMPARE(stopped.count(), 1);

        // Unknown system / missing ROM: no-op, no crash.
        library.play(QStringLiteral("nope"), QStringLiteral("x.gb"));
        library.play(QStringLiteral("gb"), QStringLiteral("missing.gb"));
        QVERIFY(!library.running());

        qunsetenv("REEL_GAMES_DIR");
        qunsetenv("REEL_LIBRETRO_DIR");
        qunsetenv("REEL_RETROARCH");
    }

    // Games sound where films do, as loud as reely is set, also when that
    // changes during the game.
    void soundOfAGame()
    {
        QStandardPaths::setTestModeEnabled(true);
        QTemporaryDir games, cores;
        QDir().mkpath(games.filePath("gb"));
        writeFile(games.filePath("gb/pokemon.gb"));
        writeFile(cores.filePath("gambatte_libretro.so"));
        const QString fake = cores.filePath("fake-retroarch"), said = cores.filePath("said"), conf = cores.filePath("conf");
        writeFile(fake, QStringLiteral("#!/bin/bash\nfor a; do case \"$a\" in *reely-overrides.cfg) cp \"$a\" '%1' ;; esac; done\n"
                                       "while read -r -t 1.5 l; do echo \"$l\" >> '%2'; done\n").arg(conf, said).toUtf8());
        qputenv("REEL_GAMES_DIR", games.path().toUtf8());
        qputenv("REEL_LIBRETRO_DIR", cores.path().toUtf8());
        qputenv("REEL_RETROARCH", fake.toUtf8());
        auto read = [](const QString &path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); };
        AudioLevel *level = AudioLevel::instance();
        level->setVolume(50);
        QSettings().remove("audio/device");
        {
            GameLibrary library;
            library.play(QStringLiteral("gb"), QStringLiteral("pokemon.gb"));
            QTRY_VERIFY(QFile::exists(conf));
            QTRY_VERIFY(read(conf).contains("audio_mute_enable"));
            const QByteArray c = read(conf);
            QVERIFY(c.contains("audio_driver = \"alsa\"") && c.contains("audio_device = \"\""));
            QVERIFY2(c.contains("audio_volume = \"-18.0\"") && c.contains("audio_mute_enable = \"false\""), c.constData());
            level->setVolume(55);                                  // -15.6 dB: five half steps up
            QTRY_COMPARE(read(said).count("VOLUME_UP"), 5);
            level->setMuted(true);
            QTRY_COMPARE(read(said).count("MUTE"), 1);
            level->setVolume(55);                                  // sound again
            QTRY_COMPARE(read(said).count("MUTE"), 2);
            QTest::qWait(150);
            QCOMPARE(read(said).count('\n'), 7);                   // and nothing more
            QTRY_VERIFY(!library.running());
        }
        // The output chosen in the Sound check or reely.conf.
        QSettings().setValue("audio/device", QStringList{"alsa/plughw:CARD=PCH", "DEV=3"});
        QFile::remove(conf);
        {
            GameLibrary library;
            library.play(QStringLiteral("gb"), QStringLiteral("pokemon.gb"));
            QTRY_VERIFY(read(conf).contains("audio_device = \"plughw:CARD=PCH,DEV=3\""));
            QTRY_VERIFY(!library.running());
        }
        QSettings().remove("audio/device");
        level->setVolume(100);
        qunsetenv("REEL_GAMES_DIR");
        qunsetenv("REEL_LIBRETRO_DIR");
        qunsetenv("REEL_RETROARCH");
    }

    void aCrashedEmulatorEndsOnce()
    {
        // RetroArch dying from a signal (a core crash): reely gets the TV
        // back exactly once, and can start another game.
        QStandardPaths::setTestModeEnabled(true);
        QTemporaryDir games, cores;
        QDir().mkpath(games.filePath("gb"));
        writeFile(games.filePath("gb/pokemon.gb"));
        writeFile(cores.filePath("gambatte_libretro.so"));
        const QString fake = cores.filePath("fake-retroarch");
        writeFile(fake, QStringLiteral("#!/bin/sh\nsleep 0.2\nkill -SEGV $$\n").toUtf8());
        qputenv("REEL_GAMES_DIR", games.path().toUtf8());
        qputenv("REEL_LIBRETRO_DIR", cores.path().toUtf8());
        qputenv("REEL_RETROARCH", fake.toUtf8());

        GameLibrary library;
        QSignalSpy changes(&library, &GameLibrary::runningChanged);
        library.play(QStringLiteral("gb"), QStringLiteral("pokemon.gb"));
        QVERIFY(library.running());
        QTRY_VERIFY(!library.running());
        QTest::qWait(200);
        QCOMPARE(changes.count(), 2);   // started, stopped: not stopped twice
        library.play(QStringLiteral("gb"), QStringLiteral("pokemon.gb"));
        QVERIFY(library.running());
        QTRY_VERIFY(!library.running());

        // A path instead of a file name is refused before anything starts.
        library.play(QStringLiteral("gb"), QStringLiteral("../gb/pokemon.gb"));
        QVERIFY(!library.running());

        qunsetenv("REEL_GAMES_DIR");
        qunsetenv("REEL_LIBRETRO_DIR");
        qunsetenv("REEL_RETROARCH");
    }

    void boxArtNames()
    {
        QCOMPARE(BoxArt::normalized("Legend of Moss, The - Deep Woods (USA) (Rev 1).sfc"),
                 QStringLiteral("the legend of moss deep woods"));
        QCOMPARE(BoxArt::normalized("star_courier!!.sfc"), QStringLiteral("star courier"));
        QCOMPARE(BoxArt::normalized("Tom & Jerry [!].gb"), QStringLiteral("tom and jerry"));
        const QStringList names{"Star Courier (USA)", "Star Courier (Japan)", "Star Courier (Europe) (Beta)",
                                "Crystal Keep (USA) (Beta)", "Crystal Keep (Europe)", "Legend of Moss, The (Europe)"};
        QCOMPARE(BoxArt::bestMatch("Star Courier (Japan).sfc", names), QStringLiteral("Star Courier (Japan)"));   // exact
        QCOMPARE(BoxArt::bestMatch("star courier.sfc", names), QStringLiteral("Star Courier (USA)"));
        QCOMPARE(BoxArt::bestMatch("crystal keep.smc", names), QStringLiteral("Crystal Keep (Europe)"));        // not the beta
        QCOMPARE(BoxArt::bestMatch("the legend of moss.sfc", names), QStringLiteral("Legend of Moss, The (Europe)"));
        QCOMPARE(BoxArt::bestMatch("mario-final.sfc", names), QString());
    }

    // Names as people have them, against real names of the box art project.
    void boxArtLooseNames()
    {
        const QStringList names{"Pokemon - Red Version (USA, Europe) (SGB Enhanced)", "Pokemon - Blue Version (USA, Europe) (SGB Enhanced)",
            "Pokemon - FireRed Version (USA, Europe)", "Legend of Zelda, The - Link's Awakening (USA, Europe)", "Legend of Zelda, The (USA)",
            "Zelda II - The Adventure of Link (USA)", "Zelda II - Amida's Curse", "Super Mario Land 2 - 6 Golden Coins (USA, Europe)",
            "Super Mario Land 2 DX [Hack by toruzz]", "Super Mario Land (World)", "Mega Man 2 (USA)", "Mega Man X (USA)",
            "Castlevania II - Belmont's Revenge (USA, Europe)", "Sonic _ Knuckles (World)", "Super Mario World (Europe)",
            "Super Mario World (USA)", "Wario Land II (USA, Europe)", "Final Fantasy VI (USA) [T-En by Somebody]", "Final Fantasy VI (Japan)"};
        const QList<std::pair<QString, QString>> want{
            {"Pokemon Red.gb", names[0]}, {"Pokemon Blue (UE) [S][!].gb", names[1]}, {"1636 - Pokemon Fire Red (U)(Squirrels).gba", names[2]},
            {"Zelda - Links Awakening.gb", names[3]}, {"Zelda.nes", names[4]}, {"zelda 2.nes", names[5]},
            {"Super Mario Land 2.gb", names[7]}, {"Super Mario Land.gb", names[9]}, {"Mega Man.nes", {}}, {"Mega Man 2.nes", names[10]},
            {"Castlevania 2.gb", names[12]}, {"Sonic & Knuckles.md", names[13]}, {"Super Mario World.smc", names[15]},
            {"Super Mario World (E).smc", names[15]}, {"Wario Land.gb", {}}, {"Pokemon.gb", {}}, {"Final Fantasy VI.smc", names[18]}};
        for (const auto &[rom, name] : want)
            QCOMPARE(std::pair(rom, BoxArt::bestMatch(rom, names)), std::pair(rom, name));
    }

    void boxArtChecksums()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("a.gb"), "123456789");
        QCOMPARE(BoxArt::checksums(dir.filePath("a.gb")), QStringList{"CBF43926"});
        writeFile(dir.filePath("a.nes"), QByteArray("NES\x1a") + QByteArray(12, '\0') + "123456789");
        QCOMPARE(BoxArt::checksums(dir.filePath("a.nes")).last(), QStringLiteral("CBF43926"));
        writeFile(dir.filePath("a.smc"), QByteArray(1536, 'x'));                       // a copier's header
        QCOMPARE(BoxArt::checksums(dir.filePath("a.smc")).size(), 2);
        QVERIFY(BoxArt::checksums(dir.filePath("nothere")).isEmpty());
    }

    void boxArtFromTheServer()
    {
        QStandardPaths::setTestModeEnabled(true);
        QTemporaryDir games, cores, art, site;
        // A stand-in thumbnails server: Python's http.server lists a folder
        // the way the real one does (an HTML index of .png links).
        const QString boxes = site.filePath("Nintendo - Super Nintendo Entertainment System/Named_Boxarts");
        QDir().mkpath(boxes);
        QImage img(30, 40, QImage::Format_RGB32);
        img.fill(Qt::red);
        for (const char *n : {"Star Courier (USA)", "Star Courier (Japan)", "Legend of Moss, The (Europe)",
                              "Crystal Keep (Europe)", "Crystal Keep (USA) (Beta)", "Tom _ Jerry (USA)"})
            QVERIFY(img.save(boxes + "/" + QString::fromLatin1(n) + ".png"));
        // The list of games by checksum ("123456789" is CBF43926), and GitHub:
        // another console's pictures, which the first server doesn't have; one
        // is only a pointer to the other's name.
        QDir().mkpath(site.filePath("db"));
        writeFile(site.filePath("db/Nintendo - Super Nintendo Entertainment System.dat"),
                  "game (\n\tname \"Star Courier (Japan)\"\n\trom ( name \"Star Courier (Japan).sfc\" size 9 crc CBF43926 md5 00 )\n)\n");
        // What the games are (by checksum; Star Courier only by its name),
        // and pictures from inside two of them: one in-game, one title screen.
        const QString snes = "Nintendo - Super Nintendo Entertainment System.dat";
        for (const char *list : {"genre", "releaseyear", "maxusers", "developer"})
            QDir().mkpath(site.filePath(QStringLiteral("metadat/") + QLatin1String(list)));
        writeFile(site.filePath("metadat/genre/" + snes),
                  "game (\n\tcomment \"Sky Jumper (USA)\"\n\tgenre \"Platform\"\n\trom ( crc CBF43926 )\n)\n"
                  "game (\n\tcomment \"Star Courier (USA)\"\n\tgenre \"Shoot'em Up\"\n\trom ( crc 0BADF00D )\n)\n");
        writeFile(site.filePath("metadat/releaseyear/" + snes),
                  "game (\n\tcomment \"Sky Jumper (USA)\"\n\treleaseyear \"1992\"\n\trom ( crc CBF43926 )\n)\n");
        writeFile(site.filePath("metadat/maxusers/" + snes),
                  "game (\n\tcomment \"Sky Jumper (USA)\"\n\tusers 2\n\trom ( crc CBF43926 )\n)\n");
        writeFile(site.filePath("metadat/developer/" + snes),
                  "game (\n\tcomment \"Sky Jumper (USA)\"\n\tdeveloper \"Moss Works\"\n\trom ( crc CBF43926 )\n)\n");
        QImage screen(256, 224, QImage::Format_RGB32);
        screen.fill(Qt::green);
        for (const char *kind : {"Named_Snaps", "Named_Titles"})
            QDir().mkpath(site.filePath(QStringLiteral("Nintendo - Super Nintendo Entertainment System/") + QLatin1String(kind)));
        QVERIFY(screen.save(site.filePath("Nintendo - Super Nintendo Entertainment System/Named_Snaps/Star Courier (USA).png")));
        QVERIFY(screen.save(site.filePath("Nintendo - Super Nintendo Entertainment System/Named_Titles/Legend of Moss, The (Europe).png")));
        const QString hub = "libretro-thumbnails/Sega_-_Mega_Drive_-_Genesis";
        QDir().mkpath(site.filePath("repos/" + hub + "/git/trees"));
        writeFile(site.filePath("repos/" + hub + "/git/trees/master:Named_Boxarts"),
                  R"({"tree":[{"path":"Blue Hog (USA).png"},{"path":"Blue Hog (World).png"}]})");
        QDir().mkpath(site.filePath(hub + "/master/Named_Boxarts"));
        QVERIFY(img.save(site.filePath(hub + "/master/Named_Boxarts/Blue Hog (World).png")));
        writeFile(site.filePath(hub + "/master/Named_Boxarts/Blue Hog (USA).png"), "Blue Hog (World).png");
        QProcess server;
        server.start("python3", {"-u", "-m", "http.server", "0", "--bind", "127.0.0.1", "--directory", site.path()});
        QVERIFY(server.waitForStarted());
        QByteArray out;
        int port = 0;
        for (int i = 0; i < 100 && !port; ++i) {
            out += server.readAllStandardOutput();
            const int at = out.indexOf("port ");
            if (at >= 0)
                port = out.mid(at + 5).split(' ').first().toInt();
            else
                QTest::qWait(100);
        }
        QVERIFY2(port > 0, out.constData());
        qputenv("REEL_BOXART_URL", QStringLiteral("http://127.0.0.1:%1").arg(port).toUtf8());
        qputenv("REEL_BOXART_GITHUB", qgetenv("REEL_BOXART_URL"));
        qputenv("REEL_BOXART_DIR", art.path().toUtf8());
        qputenv("REEL_GAMES_DIR", games.path().toUtf8());
        qputenv("REEL_LIBRETRO_DIR", cores.path().toUtf8());
        writeFile(cores.filePath("snes9x_libretro.so"));
        writeFile(cores.filePath("genesisplusgx_libretro.so"));
        QDir().mkpath(games.filePath("genesis"));
        writeFile(games.filePath("genesis/blue hog.md"));
        // Looked for by an older reely, which found nothing: again.
        QDir().mkpath(art.filePath("genesis"));
        writeFile(art.filePath("genesis/blue hog.md.none"), "");
        QCOMPARE(BoxArt::state("genesis", "blue hog.md"), QStringLiteral("pending"));
        QDir().mkpath(games.filePath("snes"));
        for (const char *n : {"star courier.sfc", "the legend of moss.sfc", "Crystal Keep (USA).smc", "mario-final.sfc",
                              "Legend of Moss, The - Green Edition (Europe).sfc"})
            writeFile(games.filePath("snes/" + QString::fromLatin1(n)));
        writeFile(games.filePath("snes/zz-unknown-name.sfc"), "123456789");
        // the cached list from an earlier test run would hide the fetch
        QDir(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/reely/boxart-index").removeRecursively();
        QDir(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/reely/game-details").removeRecursively();

        GameLibrary library;
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(BoxArt::pathFor("snes", "star courier.sfc")), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(BoxArt::pathFor("snes", "the legend of moss.sfc")), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(BoxArt::pathFor("snes", "Crystal Keep (USA).smc")), 10000);
        // (Europe's box, not the USA beta's)
        QCOMPARE(QImage(BoxArt::pathFor("snes", "Crystal Keep (USA).smc")).size(), QSize(30, 40));
        QTRY_COMPARE_WITH_TIMEOUT(BoxArt::state("snes", "mario-final.sfc"), QStringLiteral("none"), 10000);
        // By its contents, whatever it's called; and from GitHub.
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(BoxArt::pathFor("snes", "zz-unknown-name.sfc")), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(BoxArt::pathFor("genesis", "blue hog.md")), 10000);
        QVERIFY(!QFile::exists(art.filePath("genesis/blue hog.md.none")));
        // The shelves carry it.
        QTRY_VERIFY(library.systems().size() == 2
                    && library.systems().at(0).toMap().value("roms").toList().at(0).toMap().value("art").toString().startsWith("file:"));
        const QVariantMap rom = library.systems().at(0).toMap().value("roms").toList().at(0).toMap();
        QCOMPARE(rom.value("title").toString(), QStringLiteral("Crystal Keep"));   // no "(USA)"
        QCOMPARE(rom.value("console").toString(), QStringLiteral("SNES"));
        QCOMPARE(rom.value("shape").toDouble(), 0.75);                         // the box's width / height
        QCOMPARE(rom.value("shape").toDouble(), 0.75);

        // What each game is: by its contents, or by its name.
        const auto romOf = [&library](const QString &file) {
            for (const QVariant &r : library.systems().at(0).toMap().value("roms").toList())
                if (r.toMap().value("name") == file)
                    return r.toMap();
            return QVariantMap();
        };
        QTRY_COMPARE_WITH_TIMEOUT(romOf("zz-unknown-name.sfc").value("kind").toString(), QStringLiteral("Platformers"), 10000);
        const QVariantMap jumper = romOf("zz-unknown-name.sfc");
        QCOMPARE(jumper.value("genre").toString(), QStringLiteral("Platform"));
        QCOMPARE(jumper.value("year").toInt(), 1992);
        QCOMPARE(jumper.value("players").toInt(), 2);
        QCOMPARE(jumper.value("maker").toString(), QStringLiteral("Moss Works"));
        QTRY_COMPARE_WITH_TIMEOUT(romOf("star courier.sfc").value("kind").toString(), QStringLiteral("Shooters"), 10000);
        QVERIFY(!romOf("star courier.sfc").contains("year"));
        QVERIFY(romOf("Crystal Keep (USA).smc").value("kind").toString().isEmpty());
        QCOMPARE(romOf("Legend of Moss, The - Green Edition (Europe).sfc").value("title").toString(),
                 QStringLiteral("The Legend of Moss - Green Edition"));
        QCOMPARE(GameDetails::kindOf("Role-playing (RPG)"), QStringLiteral("Role-playing"));
        QCOMPARE(GameDetails::kindOf("Beat'em Up"), QStringLiteral("Fighting"));

        // A picture from inside the game, or its title screen; none for the others.
        QTRY_VERIFY_WITH_TIMEOUT(library.snapOf("snes", "star courier.sfc").startsWith("file:"), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(library.snapOf("snes", "the legend of moss.sfc").startsWith("file:"), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(art.filePath("snes/Crystal Keep (USA).smc.nosnap")), 10000);
        QCOMPARE(library.snapOf("snes", "Crystal Keep (USA).smc"), QString());
        QCOMPARE(library.snapOf("snes", "../x"), QString());

        // The phone's search, and its choice.
        BoxArt *boxArt = library.boxArt();
        const QStringList found = boxArt->search("snes", "crystal");
        QCOMPARE(found.size(), 2);
        QVERIFY(BoxArt::urlFor("snes", "Tom & Jerry (USA)").endsWith("/Named_Boxarts/Tom%20_%20Jerry%20%28USA%29.png"));
        QVERIFY(boxArt->useName("snes", "mario-final.sfc", "Star Courier (Japan)"));
        QTRY_COMPARE_WITH_TIMEOUT(BoxArt::state("snes", "mario-final.sfc"), QStringLiteral("found"), 10000);
        boxArt->keepNameTile("snes", "mario-final.sfc");
        QCOMPARE(BoxArt::state("snes", "mario-final.sfc"), QStringLiteral("none"));
        // A photo from the phone: any PNG/JPEG, made card-sized.
        QImage photo(2000, 1500, QImage::Format_RGB32);
        photo.fill(Qt::blue);
        QByteArray jpeg;
        QBuffer buf(&jpeg);
        buf.open(QIODevice::WriteOnly);
        photo.save(&buf, "JPG");
        QVERIFY(boxArt->useImage("snes", "mario-final.sfc", jpeg));
        QCOMPARE(QImage(BoxArt::pathFor("snes", "mario-final.sfc")).width(), 600);
        QVERIFY(!boxArt->useImage("snes", "mario-final.sfc", "not an image"));
        // A deleted ROM takes its picture along.
        QVERIFY(library.deleteRom("snes", "mario-final.sfc"));
        QVERIFY(!QFile::exists(BoxArt::pathFor("snes", "mario-final.sfc")));

        server.kill();
        server.waitForFinished();
        for (const char *v : {"REEL_BOXART_GITHUB", "REEL_BOXART_DIR", "REEL_GAMES_DIR", "REEL_LIBRETRO_DIR"})
            qunsetenv(v);
        qputenv("REEL_BOXART_URL", "http://127.0.0.1:9");
    }

    void zippedGames()
    {
        QStandardPaths::setTestModeEnabled(true);
        QTemporaryDir games, cores, work;
        writeFile(cores.filePath("snes9x_libretro.so"));
        writeFile(cores.filePath("mgba_libretro.so"));
        const QString fake = cores.filePath("fake-retroarch");
        writeFile(fake, QStringLiteral("#!/bin/sh\nexit 0\n").toUtf8());
        qputenv("REEL_GAMES_DIR", games.path().toUtf8());
        qputenv("REEL_LIBRETRO_DIR", cores.path().toUtf8());
        qputenv("REEL_RETROARCH", fake.toUtf8());
        // Zips made with Python's zipfile: games, a readme, a folder, a game
        // for a console that isn't set up, a path that tries to get out, and
        // a "bomb" (a stored file larger than the cap would be too slow
        // here; the cap is checked by the unpacker's own streaming).
        const QString make = QStringLiteral(
            "import sys, zipfile\n"
            "z = zipfile.ZipFile(sys.argv[1], 'w', zipfile.ZIP_DEFLATED)\n"
            "z.writestr('Super Puzzle (USA)/Super Puzzle (USA).sfc', b'S' * 5000)\n"
            "z.writestr('readme.txt', b'hi')\n"
            "z.writestr('__MACOSX/._x.sfc', b'junk')\n"
            "z.writestr('../../evil.gba', b'G' * 100)\n"
            "z.writestr('Sonic.md', b'M')\n"
            "z.close()\n"
            "z = zipfile.ZipFile(sys.argv[2], 'w')\n"
            "z.writestr('readme.txt', b'nothing to play')\n"
            "z.close()\n");
        QProcess py;
        py.start("python3", {"-c", make, work.filePath("pack.zip"), work.filePath("empty.zip")});
        QVERIFY(py.waitForFinished(10000));
        QCOMPARE(py.exitCode(), 0);
        auto read = [&work](const char *n) { QFile f(work.filePath(QString::fromLatin1(n))); f.open(QIODevice::ReadOnly); return f.readAll(); };

        GameLibrary library;
        const QVariantMap r = library.importArchive("pack.zip", read("pack.zip"));
        QVERIFY2(!r.contains("error"), qPrintable(r.value("error").toString()));
        const QVariantList added = r.value("added").toList();
        QCOMPARE(added.size(), 2);
        QVERIFY(QFile::exists(games.filePath("snes/Super Puzzle (USA).sfc")));
        QCOMPARE(QFileInfo(games.filePath("snes/Super Puzzle (USA).sfc")).size(), 5000);
        QVERIFY(QFile::exists(games.filePath("gba/evil.gba")));       // the name only: nothing outside
        QVERIFY(!QFile::exists(games.filePath("../evil.gba")));
        const QVariantList skipped = r.value("skipped").toList();
        QCOMPARE(skipped.size(), 1);                                   // the readme isn't mentioned
        QCOMPARE(skipped.at(0).toMap().value("name").toString(), QStringLiteral("Sonic.md"));
        QVERIFY(skipped.at(0).toMap().value("why").toString().contains("isn't set up"));
        QVERIFY(!QDir(games.path()).exists("genesis"));

        QVERIFY(library.importArchive("empty.zip", read("empty.zip")).value("error").toString().contains("No game"));
        QVERIFY(library.importArchive("x.zip", "not a zip at all").contains("error"));
        QVERIFY(library.importArchive("x.sfc", read("pack.zip")).contains("error"));   // only .zip here

        qunsetenv("REEL_GAMES_DIR");
        qunsetenv("REEL_LIBRETRO_DIR");
        qunsetenv("REEL_RETROARCH");
    }

    void settingUpThroughTheInstaller()
    {
        QStandardPaths::setTestModeEnabled(true);
        QTemporaryDir games, cores, setup;
        qputenv("REEL_GAMES_DIR", games.path().toUtf8());
        qputenv("REEL_LIBRETRO_DIR", cores.path().toUtf8());
        const QString retroarch = cores.filePath("retroarch");   // not there yet
        qputenv("REEL_RETROARCH", retroarch.toUtf8());
        qputenv("REEL_GAMES_SETUP_DIR", setup.path().toUtf8());

        GameLibrary library;
        QVERIFY(!library.available());
        QVERIFY(!library.canSetUp());          // no inbox: no installer on this box
        QVERIFY(!library.setUp({"nes"}));
        QDir().mkpath(setup.filePath("inbox"));
        QVERIFY(library.canSetUp());

        // The list: every console, none installed; Mega Drive not suggested.
        const QVariantList consoles = library.consoles();
        QCOMPARE(consoles.size(), 5);
        QCOMPARE(consoles.at(0).toMap().value("name").toString(), QStringLiteral("NES"));
        QCOMPARE(consoles.at(1).toMap().value("nonfree").toBool(), true);
        QCOMPARE(consoles.at(4).toMap().value("id").toString(), QStringLiteral("genesis"));
        QCOMPARE(consoles.at(4).toMap().value("suggested").toBool(), false);
        QCOMPARE(consoles.at(0).toMap().value("installed").toBool(), false);

        QVERIFY(!library.setUp({"nes", "doom"}));   // unknown console
        QSignalSpy spy(&library, &GameLibrary::setupChanged);
        QVERIFY(library.setUp({"nes", "snes", "nes"}));
        QCOMPARE(library.setupState(), QStringLiteral("working"));
        QCOMPARE(library.setupStep(), QStringLiteral("waiting"));
        QVERIFY(!library.setUp({"gb"}));             // one at a time

        QFile req(setup.filePath("inbox/request"));
        QVERIFY(req.open(QIODevice::ReadOnly));
        const QJsonObject r = QJsonDocument::fromJson(req.readAll()).object();
        req.close();
        const QString id = r.value("id").toString();
        QVERIFY(!id.isEmpty());
        QCOMPARE(r.value("consoles").toArray(), QJsonArray({"nes", "snes"}));

        // The installer takes it and reports progress...
        QFile::remove(setup.filePath("inbox/request"));
        writeStatus(setup.path(), {{"id", id}, {"state", "working"}, {"step", "downloading"}, {"percent", 40}});
        QTRY_COMPARE(library.setupPercent(), 40);
        QCOMPARE(library.setupStep(), QStringLiteral("downloading"));
        // ...a status of another request isn't ours.
        writeStatus(setup.path(), {{"id", "other"}, {"state", "done"}, {"percent", 100}});
        QTest::qWait(600);
        QCOMPARE(library.setupState(), QStringLiteral("working"));

        // Done: RetroArch and the NES core landed, SNES wasn't available.
        writeFile(retroarch, "#!/bin/sh\nexit 0\n");
        writeFile(cores.filePath("nestopia_libretro.so"));
        QSignalSpy available(&library, &GameLibrary::availabilityChanged);
        writeStatus(setup.path(), {{"id", id}, {"state", "done"}, {"step", "ready"}, {"percent", 100},
                                   {"consoles", QJsonArray({"nes"})}, {"missing", QJsonArray({"snes"})}});
        QTRY_COMPARE(library.setupState(), QStringLiteral("done"));
        QVERIFY(library.available());
        QCOMPARE(available.count(), 1);
        QVERIFY(library.setupMessage().contains("SNES"));
        QCOMPARE(library.consoles().at(0).toMap().value("installed").toBool(), true);
        QCOMPARE(library.consoles().at(1).toMap().value("installed").toBool(), false);
        library.clearSetup();
        QCOMPARE(library.setupState(), QString());

        // Removing Games: RetroArch goes, so does the app.
        QVERIFY(library.setUp({}));
        QFile f(setup.filePath("inbox/request"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject r2 = QJsonDocument::fromJson(f.readAll()).object();
        QCOMPARE(r2.value("consoles").toArray(), QJsonArray());
        QFile::remove(retroarch);
        QFile::remove(cores.filePath("nestopia_libretro.so"));
        writeStatus(setup.path(), {{"id", r2.value("id").toString()}, {"state", "done"}, {"step", "removed"}, {"percent", 100}});
        QTRY_COMPARE(library.setupState(), QStringLiteral("done"));
        QVERIFY(!library.available());
        QCOMPARE(library.setupStep(), QStringLiteral("removed"));

        // A failure says what the installer said.
        QVERIFY(library.setUp({"gb"}));
        f.close();
        f.open(QIODevice::ReadOnly);
        const QString id3 = QJsonDocument::fromJson(f.readAll()).object().value("id").toString();
        writeStatus(setup.path(), {{"id", id3}, {"state", "failed"}, {"message", "Is the box online?"}});
        QTRY_COMPARE(library.setupState(), QStringLiteral("failed"));
        QCOMPARE(library.setupMessage(), QStringLiteral("Is the box online?"));

        qunsetenv("REEL_GAMES_DIR");
        qunsetenv("REEL_LIBRETRO_DIR");
        qunsetenv("REEL_RETROARCH");
        qunsetenv("REEL_GAMES_SETUP_DIR");
    }

    void anInstallerThatNeverComes()
    {
        QStandardPaths::setTestModeEnabled(true);
        QTemporaryDir setup, cores;
        QDir().mkpath(setup.filePath("inbox"));
        qputenv("REEL_GAMES_SETUP_DIR", setup.path().toUtf8());
        qputenv("REEL_LIBRETRO_DIR", cores.path().toUtf8());
        qputenv("REEL_RETROARCH", cores.filePath("none").toUtf8());
        qputenv("REEL_GAMES_PICKUP_MS", "500");
        GameLibrary library;
        QVERIFY(library.setUp({"nes"}));
        QTRY_COMPARE(library.setupState(), QStringLiteral("failed"));
        QVERIFY(library.setupMessage().contains("sudo reely-setup"));
        QVERIFY(!QFile::exists(setup.filePath("inbox/request")));   // not left to start later
        QVERIFY(library.setUp({"nes"}));                           // and may be asked again

        // reely restarted while the installer works: it follows it again.
        writeStatus(setup.path(), {{"id", "abc"}, {"state", "working"}, {"step", "installing"}, {"percent", 70}});
        GameLibrary again;
        QCOMPARE(again.setupState(), QStringLiteral("working"));
        QCOMPARE(again.setupPercent(), 70);
        qunsetenv("REEL_GAMES_PICKUP_MS");
        qunsetenv("REEL_GAMES_SETUP_DIR");
        qunsetenv("REEL_LIBRETRO_DIR");
        qunsetenv("REEL_RETROARCH");
    }
};

QTEST_GUILESS_MAIN(TestGames)
#include "test_games.moc"
