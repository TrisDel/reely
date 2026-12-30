#include <QSet>
#include <QSettings>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QStandardPaths>
#include <QFile>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QTimer>
#include <QElapsedTimer>
#include <clocale>

#include "core/DiskCacheNamFactory.h"
#include "core/DisplayMode.h"
#include "core/Installer.h"
#include "core/Updater.h"
#include "core/Power.h"
#include "core/Standby.h"
#include "core/ScreensaverClips.h"
#include "core/SoundCheck.h"
#include "core/Prefs.h"
#include "core/AudioLevel.h"
#include "library/Backend.h"
#include "library/Episodes.h"
#include "voice/Voice.h"
#include "highlights/HighlightsProvider.h"
#include "music/MusicPlayer.h"
#include "weather/Weather.h"
#include "moments/Moments.h"
#include "moments/MomentsImages.h"
#include "apps/AppStore.h"
#include "apps/OutsideApp.h"
#include "videos/VideoHub.h"
#include "search/Finder.h"
#include "ui/AppShelf.h"
#include "search/FinderSources.h"
#include "games/GameLibrary.h"
#include "videos/Listening.h"
#include "videos/PeerTubeSource.h"
#include "videos/YouTubeSource.h"
#include "player/TestTone.h"
#include "input/RemoteControl.h"
#include "input/Gamepads.h"
#include "input/Bluetooth.h"
#include "library/LibraryClient.h"
#ifdef REEL_WEB
#include "library/PhoneLibrary.h"
#endif
#include "input/RemoteInput.h"
#ifdef REEL_WEB
#include "web/WebServer.h"

#include <malloc.h>
#endif

int main(int argc, char *argv[])
{
    // Big pictures (backdrops on the screensaver, photos in Moments) are
    // decoded on several threads. glibc then keeps the freed memory of each
    // one for later instead of giving it back, and raises the size from which
    // it would give it back: over a few hours on the screensaver reely grew
    // to 3 GB and the kernel stopped it (out of memory). A fixed threshold
    // makes every big picture's memory go back when it's freed.
    mallopt(M_MMAP_THRESHOLD, 4 * 1024 * 1024);
    mallopt(M_ARENA_MAX, 4);

    // mpv renders through OpenGL inside the Qt Quick scene graph.
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);

    // On X11 (or XWayland), Qt uses GLX by default, and mpv can't hand VA-API
    // frames to GLX directly. EGL lets the GPU-decoded frames stay on the GPU.
    // Has no effect on Wayland (the box) where EGL is already used.
    if (!qEnvironmentVariableIsSet("QT_XCB_GL_INTEGRATION"))
        qputenv("QT_XCB_GL_INTEGRATION", "xcb_egl");

    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName(QStringLiteral("reely"));
    QGuiApplication::setApplicationName(QStringLiteral("reely"));
    QGuiApplication::setApplicationVersion(QStringLiteral(REEL_VERSION));
    qInfo("reely %s", REEL_VERSION);

    // libmpv requires the C numeric locale (Qt may have changed it).
    std::setlocale(LC_NUMERIC, "C");

    // This is a TV app: never show a mouse cursor.
    if (!qEnvironmentVariableIsSet("REEL_SHOW_CURSOR"))
        QGuiApplication::setOverrideCursor(Qt::BlankCursor);

    DiskCacheNamFactory namFactory; // must outlive the engine
    const bool newBox = !QSettings().contains(QStringLiteral("device/id"));
    // NBA (0.39) and MLB (0.40) moved to the store. They listed their games on
    // every start, so a box that had one on the home screen has its list.
    for (const char *sport : {"mlb", "nba"}) {
        const QString list = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
            + QStringLiteral("/reely/highlights-%1.json").arg(QLatin1String(sport));
        AppStore::moveOut(QString::fromLatin1(sport), {QStringLiteral("youtube.com")}, QFile::exists(list));
        QFile::remove(list);
    }
    // YouTube and PeerTube (0.43): a box that had them on the home screen keeps
    // them there. What was saved in them stays where it is (VideoHub).
    const QStringList off = QSettings().value(QStringLiteral("videos/off")).toStringList();
    for (const auto &[moved, site] : {std::pair{"youtube", "youtube.com"}, std::pair{"peertube", "sepiasearch.org"}})
        AppStore::moveOut(QString::fromLatin1(moved), {QString::fromLatin1(site)}, !newBox && !off.contains(QLatin1String(moved)),
                          {QStringLiteral("tv"), QStringLiteral("games"), QStringLiteral("youtube"), QStringLiteral("peertube"), QStringLiteral("music"), QStringLiteral("weather"), QStringLiteral("moments")});
    QQmlApplicationEngine engine;
    engine.setNetworkAccessManagerFactory(&namFactory);
    engine.addImageProvider(QStringLiteral("moments"), new MomentsImages);

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
                     &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("Reely", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;

    // The screen mode for reely itself: a 4K TV that the box can drive at
    // 30 Hz at most runs at 1080p 60 Hz instead (see RefreshRate::uiMode).
    if (auto *display = engine.singletonInstance<DisplayMode *>("Reely", "Display"))
        display->setUpScreen();

    // Long-press handling for the remote (see RemoteInput.h).
    if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
        auto *input = new RemoteInput(window, &app);
#ifdef REEL_WEB
        // The phone remote (web page) presses keys in this window.
        WebServer::setRemote(new RemoteControl(window, &app));
#endif
        // Main.qml's idle timer (screensaver) restarts on any key.
        QObject::connect(input, &RemoteInput::activity, window,
                         [window] { QMetaObject::invokeMethod(window, "userActivity"); });
        QObject::connect(input, &RemoteInput::powerPressed, window,
                         [window] { QMetaObject::invokeMethod(window, "powerButton"); });
    }

    // Controllers: the remote in reely, and leaving a game with one.
    auto *gamepads = engine.singletonInstance<Gamepads *>("Reely", "Gamepads");
    auto *games = engine.singletonInstance<GameLibrary *>("Reely", "Games");
    QObject::connect(games, &GameLibrary::runningChanged, gamepads, [games, gamepads] {
        gamepads->setInGame(games->running());
        if (games->running())
            QTimer::singleShot(3000, games, [games, gamepads] {
                if (const QString hint = gamepads->leaveHint(); games->running() && !hint.isEmpty())
                    games->showMessage(hint);
            });
    });
    QObject::connect(gamepads, &Gamepads::leaveGame, games, &GameLibrary::quitGame);
    gamepads->setWindow(qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()));

    // The music on the same server.
    auto *music = engine.singletonInstance<MusicPlayer *>("Reely", "Music");
    music->setLibrary(engine.singletonInstance<LibraryClient *>("Reely", "Library"));
#ifdef REEL_WEB
    // The phone remote lists, adds and switches Jellyfin servers through it.
    WebServer::setJellyfin(engine.singletonInstance<LibraryClient *>("Reely", "Library"));
    // The phone app's library: browse, search, play on the TV.
    PhoneLibrary phoneLibrary(engine.singletonInstance<LibraryClient *>("Reely", "Library"));
    WebServer::setLibrary(&phoneLibrary);
    WebServer::setMusic(music);
    WebServer::setWeather(engine.singletonInstance<Weather *>("Reely", "Weather"));
    // On the live stick, the page installs reely on the box (registers itself).
    engine.singletonInstance<Installer *>("Reely", "Installer");
    // The management UI: a phone/browser on the LAN configures the box.
    // Does nothing when [web] enabled=false in reely.conf.
    WebServer webServer;
    QObject::connect(&webServer, &WebServer::restartRequested, &app, [] { QCoreApplication::exit(0); });
#endif
    // The sleep timer and "when nothing happens" end in the same shutdown.
    auto *updater = engine.singletonInstance<Updater *>("Reely", "Updater");
    auto *power = engine.singletonInstance<Power *>("Reely", "Power");
    auto *standby = engine.singletonInstance<Standby *>("Reely", "Standby");
    standby->setUpdater(updater);
    standby->setTonePlayer(playTestTone);
    QObject::connect(power, &Power::shutDownNow, updater, [updater, standby] {
        if (!standby->on() || !standby->sleep())
            updater->shutDownBox();
    });
    QObject::connect(standby, &Standby::woke, power, [power] { power->activity(); power->clearSleep(); });
    // Bluetooth: what's paired may wake the box, and the helper lifts a block.
    auto *bluetooth = engine.singletonInstance<Bluetooth *>("Reely", "Bluetooth");
    standby->setBluetooth([bluetooth] { return bluetooth->canWake(); });
    bluetooth->setUnblock([updater, bluetooth] {
        const QString id = updater->ask(QStringLiteral("bluetooth"), {});
        if (id.isEmpty()) {
            bluetooth->unblocked();              // no helper here: try once more, then say so
            return;
        }
        QObject::connect(updater, &Updater::answered, bluetooth, [bluetooth, id](const QString &answered) {
            if (answered == id)
                bluetooth->unblocked();
        });
    });
    bluetooth->setKernelReport([updater, bluetooth](const std::function<void(const QString &)> &reply) {
        const QString id = updater->ask(QStringLiteral("bluetooth-report"), {});
        if (id.isEmpty()) {
            reply({});
            return;
        }
        auto *once = new QObject(bluetooth);
        QObject::connect(updater, &Updater::answered, once, [once, id, reply](const QString &answered, bool, const QString &message) {
            if (answered != id)
                return;
            once->deleteLater();
            reply(message);
        });
    });
    // The video apps: each is a source; the rest is shared (VideoHub).
    auto *highlights = engine.singletonInstance<HighlightsProvider *>("Reely", "Highlights");
    auto *videos = engine.singletonInstance<VideoHub *>("Reely", "Videos");
    // What the apps can ask of reely.
    OutsideApp::setYouTube(new YouTubeSource([highlights] { return highlights->program(); }, videos));
    OutsideApp::setPeerTube(new PeerTubeSource(videos));
    new Listening(videos);                  // radio and podcasts, for the apps
    // Apps from outside reely's own code: what's here already, and the store.
    auto *store = engine.singletonInstance<AppStore *>("Reely", "Store");
    store->setHub(videos);
    // The apps there are; which are on the home screen, and where, is Shelf's.
    auto *shelf = engine.singletonInstance<AppShelf *>("Reely", "Shelf");
    const auto tr = [](const char *text) { return QCoreApplication::translate("Apps", text); };
    shelf->addApp(QStringLiteral("tv"), QStringLiteral("TV"), tr("Movies and shows"));
    shelf->addApp(QStringLiteral("games"), tr("Games"), tr("Retro consoles"));
    // A video app can be switched on the web page too: the two keep in step.
    const auto followVideos = [shelf, videos] {
        for (const QVariant &v : videos->allApps())
            if (const QString id = v.toMap().value(QStringLiteral("id")).toString(); v.toMap().value(QStringLiteral("on")).toBool())
                shelf->place(id);
            else
                shelf->setOn(id, false);
    };
    for (const QVariant &v : videos->allApps()) {
        const QString id = v.toMap().value(QStringLiteral("id")).toString();
        if (const QVariantMap about = videos->about(id); !about.isEmpty()) {
            shelf->addApp(id, about.value(QStringLiteral("name")).toString(), about.value(QStringLiteral("about")).toString(), about);
            continue;
        }
        shelf->addApp(id, v.toMap().value(QStringLiteral("name")).toString(), {});
    }
    shelf->addApp(QStringLiteral("music"), tr("Music"), tr("Albums and playlists"));
    shelf->addApp(QStringLiteral("weather"), tr("Weather"), tr("Today and this week"));
    shelf->addApp(QStringLiteral("moments"), tr("Moments"), tr("Your photos and videos"));
    // Moments' singleton, made now: its pictures are asked for from the first page.
    if (auto *moments = engine.singletonInstance<Moments *>("Reely", "Moments"); moments && moments->signedIn())
        QTimer::singleShot(20000, moments, &Moments::refresh);
    followVideos();
    QObject::connect(videos, &VideoHub::appsChanged, shelf, followVideos);
    QObject::connect(shelf, &AppShelf::switched, videos, [videos, music](const QString &key, bool on) {
        videos->setAppOn(key, on);              // nothing for the others
        if (key == QLatin1String("music") && !on)
            music->stop();
    });
    // TV, Games, Music and Weather belong to reely; the others can go for good.
    QStringList erasable;
    for (const QVariant &v : videos->allApps())
        erasable << v.toMap().value(QStringLiteral("id")).toString();
    shelf->setErasable(erasable, [videos](const QString &key) { return videos->kept(key); },
                       [videos, store](const QString &key) {
                           videos->forget(key);
                           store->forget(key);
                       });
    shelf->setStore([store] { return store->offers(); }, [store](const QString &key) { return store->note(key); },
                    [store](const QString &key) { return store->add(key); }, [store](const QString &key) { return store->allow(key); });
    QObject::connect(store, &AppStore::changed, shelf, &AppShelf::touch);
    QObject::connect(store, &AppStore::added, shelf, [shelf](const QString &key) { shelf->place(key); });
    // Searching all of it at once, from the home screen or the phone.
    auto *finder = engine.singletonInstance<Finder *>("Reely", "Finder");
    const auto searchable = [shelf, store](const QString &key) { return shelf->isOn(key) && !store->note(key).contains(QStringLiteral("pulled")); };
    addFinderSources(finder, engine.singletonInstance<LibraryClient *>("Reely", "Library"),
                     engine.singletonInstance<GameLibrary *>("Reely", "Games"), videos, music, searchable);
    // An app that comes in while reely runs, or a new version of one.
    auto *arrivals = new QSet<QString>;
    for (const QVariant &v : videos->allApps())
        arrivals->insert(v.toMap().value(QStringLiteral("id")).toString());
    const auto arrive = [=](const QString &key) {
        const QVariantMap about = videos->about(key);
        const QString name = about.value(QStringLiteral("name")).toString();
        shelf->addApp(key, name, about.value(QStringLiteral("about")).toString(), about);
        if (!arrivals->contains(key)) {
            arrivals->insert(key);
            addVideoApp(finder, videos, key, name, searchable);
        }
        followVideos();                      // on this box before (a backup): on it again
    };
    QObject::connect(store, &AppStore::arrived, shelf, arrive);
    // Off the box: only in the store now.
    QObject::connect(videos, &VideoHub::appsChanged, shelf, [shelf, videos] {
        for (const QString &key : shelf->outsideKeys())
            if (videos->about(key).isEmpty())
                shelf->dropApp(key);
    });
#ifdef REEL_WEB
    WebServer::setFinder(finder);
#endif
    // Voice control: what there is to say, and softer sound while it listens.
    auto *voice = engine.singletonInstance<Voice *>("Reely", "Voice");
    voice->setApps([shelf] {
        QList<VoiceWords::App> apps;
        for (const QVariant &v : shelf->all())
            if (const QVariantMap a = v.toMap(); a.value(QStringLiteral("on")).toBool())
                apps << VoiceWords::App{a.value(QStringLiteral("key")).toString(), a.value(QStringLiteral("name")).toString()};
        return apps;
    });
    auto *library = engine.singletonInstance<LibraryClient *>("Reely", "Library");
    voice->setTitles([library](const std::function<void(const QList<VoiceWords::Title> &)> &done) {
        if (!library->backend()) {
            done({});
            return;
        }
        library->backend()->titles([done](const QList<MediaItem> &items) {
            QList<VoiceWords::Title> titles;
            for (const MediaItem &it : items)
                titles << VoiceWords::Title{it.id, it.name, it.type};
            done(titles);
        });
    });
    QObject::connect(library, &LibraryClient::sessionChanged, voice, &Voice::forgetTitles);
    QObject::connect(voice, &Voice::listening, voice, [](bool on) { AudioLevel::instance()->setHushed(on); });
    // Keys, the volume, and playing a title; the rest is Main.qml's.
    QObject::connect(voice, &Voice::wished, voice, [library](const QString &what, const QString &arg, const QString &type, int number) {
        AudioLevel *level = AudioLevel::instance();
        if (what == QLatin1String("volume"))
            level->step(number);
        else if (what == QLatin1String("volumeTo"))
            level->setVolume(number);
        else if (what == QLatin1String("mute") || what == QLatin1String("unmute"))
            level->setMuted(what == QLatin1String("mute"));
#ifdef REEL_WEB
        else if (what == QLatin1String("key") && WebServer::remote())
            WebServer::remote()->press(arg);
#endif
        else if (what == QLatin1String("play") && library->backend()) {
            const bool fromStart = number == VoiceWords::Wish::kFromStart;
            const auto play = [library = QPointer<LibraryClient>(library), fromStart](const MediaItem &item) {
                if (library && !item.id.isEmpty())
                    emit library->playRequested(item.toVariantMap(), fromStart);
                else if (library)
                    emit library->errorOccurred(QCoreApplication::translate("Voice", "That episode isn't on your server."));
            };
            if (type == QLatin1String("Series"))
                Episodes::pick(library->backend(), arg, number, play);
            else
                library->backend()->fetchItem(arg, [play](const MediaItem &item, const QList<MediaItem> &) { play(item); });
        }
    });
    // Made now, so the web page can manage screensaver videos straight away.
    engine.singletonInstance<ScreensaverClips *>("Reely", "ScreensaverClips");
    // The Sound check (settings and web page): where the sound goes, test tones.
    auto *sound = engine.singletonInstance<SoundCheck *>("Reely", "Sound");
    sound->setUpdater(updater);
    sound->setTonePlayer(playTestTone);
    QObject::connect(sound, &SoundCheck::restartRequested, &app, [] { QCoreApplication::exit(0); });
#ifdef REEL_WEB
    WebServer::setSound(sound);
#endif

    // For measuring: how long the thread that draws the screens was held up.
    if (qEnvironmentVariableIsSet("REEL_STALLS")) {
        auto *tick = new QTimer(&app);
        auto *clock = new QElapsedTimer;
        clock->start();
        QObject::connect(tick, &QTimer::timeout, tick, [clock] {
            if (const qint64 ms = clock->restart(); ms > 30)
                qInfo("reely: held up for %lld ms", qlonglong(ms));
        });
        tick->setTimerType(Qt::PreciseTimer);
        tick->start(5);
    }

    return app.exec();
}
