#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QProcess>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class BoxArt;
class GameDetails;

// The games app: which emulated systems reely knows, what ROMs live in
// ~/games/<system>, and launching them through RetroArch (fullscreen,
// straight into the game; quitting the emulator returns to reely).
// One instance, exposed to QML as the singleton `Games`.
//
// ROMs are plain files in subfolders of ~/games (REEL_GAMES_DIR in tests):
//
//   ~/games/nes/     *.nes *.fds      (Nestopia)
//   ~/games/snes/    *.sfc *.smc      (Snes9x)
//   ~/games/genesis/ *.md *.bin *.gen (Genesis Plus GX)
//   ~/games/gb/      *.gb *.gbc       (Gambatte: Game Boy + Color)
//   ~/games/gba/     *.gba            (mGBA)
//
// Cores come from the libretro packages; a system only shows once its core
// file exists in the libretro directory, so a system whose package is
// missing appears nowhere rather than broken.
//
// Setting Games up (installing RetroArch and the cores) happens from the TV
// or the phone: setUp() drops a request for the box's Games installer
// (deploy/reely-games-helper, run as root by reely-games.path) into its
// inbox, /var/lib/reely-games/inbox (REEL_GAMES_SETUP_DIR in tests), and
// follows its progress in status.json there.
class GameLibrary : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Games)
    QML_SINGLETON

    Q_PROPERTY(bool available READ available NOTIFY availabilityChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QVariantList systems READ systems NOTIFY changed)
    // The last games played, newest first (at most 10), like a shelf's roms.
    Q_PROPERTY(QVariantList recent READ recent NOTIFY changed)
    Q_PROPERTY(QString statusText READ statusText NOTIFY availabilityChanged)
    // Every console reely knows, for the set-up list: [{id, name, detail,
    // nonfree, installed, suggested, romCount}].
    Q_PROPERTY(QVariantList consoles READ consoles NOTIFY changed)
    // Whether this box has the Games installer (reely may ask it).
    Q_PROPERTY(bool canSetUp READ canSetUp NOTIFY setupChanged)
    // The installer's progress: state "" (nothing going on), "working",
    // "done" or "failed"; step waiting, preparing, removing, downloading,
    // installing, ready or removed; percent 0-100; message on failure (or
    // which consoles this system doesn't offer).
    Q_PROPERTY(QString setupState READ setupState NOTIFY setupChanged)
    Q_PROPERTY(QString setupStep READ setupStep NOTIFY setupChanged)
    Q_PROPERTY(int setupPercent READ setupPercent NOTIFY setupChanged)
    Q_PROPERTY(QString setupMessage READ setupMessage NOTIFY setupChanged)

public:
    explicit GameLibrary(QObject *parent = nullptr);
    ~GameLibrary() override;

    bool available() const { return !m_retroarch.isEmpty(); }
    bool running() const { return m_running; }
    QVariantList systems() const { return m_systems; }
    QVariantList recent() const { return m_recent; }
    BoxArt *boxArt() const { return m_art; }
    // Whether this console has a ROM by this name (for the web page's box art calls).
    bool hasRom(const QString &systemId, const QString &fileName) const;
    // Every system whose core is installed, with or without ROMs (the web
    // page lists these, so the first ROM of a system can be uploaded).
    QVariantList installedSystems() const { return m_installed; }
    QString statusText() const { return m_status; }
    QVariantList consoles() const;
    bool canSetUp() const;
    QString setupState() const { return m_setupState; }
    QString setupStep() const { return m_setupStep; }
    int setupPercent() const { return m_setupPercent; }
    QString setupMessage() const { return m_setupMessage; }
    // All of the above for the web page.
    QVariantMap setupStatus() const;

    // Asks the installer to make the installed consoles exactly these (ids
    // from `consoles`); an empty list removes Games. False when it can't
    // ask (no installer, one already running, an unknown console).
    Q_INVOKABLE bool setUp(const QStringList &consoleIds);
    // Forgets a finished set-up's result (back to state "").
    Q_INVOKABLE void clearSetup();

    // The game running now (while running()): its console and its name.
    QString currentSystem() const { return m_currentSystem; }
    QString currentTitle() const { return m_currentTitle; }
    bool gamePaused() const { return m_paused; }
    // RetroArch, through its standard input (stdin_cmd_enable): pause or
    // go on (for every player), save or load the state, a message on the
    // TV, and quitting (ended by force if it doesn't within 3 s).
    void pauseGame(bool pause);
    void saveState();
    void loadState();
    void showMessage(const QString &text);
    void quitGame();

    Q_INVOKABLE void refresh();
    // The games whose title has all of these words, the best match first.
    Q_INVOKABLE QVariantList search(const QString &text) const;
    // A game's picture as it is now ("" without one). A picture that arrives
    // is only said with artFound: `systems` stays as it is, or every shelf
    // would be built anew each time.
    Q_INVOKABLE QString artOf(const QString &systemId, const QString &fileName) const;
    // A picture from inside the game, for the big area above the rows ("" without one).
    Q_INVOKABLE QString snapOf(const QString &systemId, const QString &fileName) const;
    // No looking up of pictures now: a video plays.
    Q_INVOKABLE void setQuiet(bool quiet);
    // Launches the ROM fullscreen; no-op while one is running or when
    // RetroArch is missing.
    Q_INVOKABLE void play(const QString &systemId, const QString &fileName);

    // Web UI (and tests): store an uploaded ROM / remove one. The name must
    // be a plain file with one of the system's extensions; 64 MB cap
    // (covers GBA's 32 MB max; revisit for disc-based systems).
    bool importRom(const QString &systemId, const QString &fileName, const QByteArray &data);
    bool deleteRom(const QString &systemId, const QString &fileName);
    // A .zip of games (as most downloads are): every game file inside goes
    // to its console by extension, unpacked; the zip isn't kept. Returns
    // {added: [{name, system, console}], skipped: [{name, why}]}, or
    // {error} when it isn't a zip or holds no game at all.
    QVariantMap importArchive(const QString &fileName, const QByteArray &data);
    // Why the last importRom/deleteRom failed, for the web page.
    QString lastError() const { return m_lastError; }

signals:
    void availabilityChanged();
    void runningChanged();
    void changed();
    void setupChanged();
    void gamePausedChanged();
    void artFound(const QString &system, const QString &name, const QString &url);
    void snapFound(const QString &system, const QString &name, const QString &url);

private:
    struct System {
        QString id;
        QString name;
        QString folder;
        QString core;           // libretro core file name
        QStringList extensions;
        QString title;          // in the set-up list
        QString detail;
        bool nonfree;           // its core is in Debian's non-free
        bool suggested;         // ticked when setting up the first time
    };
    static const QList<System> kSystems;

    void scan();
    QVariantMap romEntry(const System &system, const QString &file) const;
    QString corePath(const System &system) const;
    const System *findSystem(const QString &id) const;
    static bool isPlainName(const QString &fileName);
    void ensureConfig();
    QString writeOverrides() const;
    static QByteArray audioSettings();
    static int halfDecibels(int volume);
    void followVolume();
    QTimer m_volumeSteps;
    int m_gameVolume = 0;            // what RetroArch has, in half decibels
    bool m_gameMuted = false;
    void detectRetroarch();
    bool command(const QByteArray &line);
    void readGameOutput();
    void writeControllerProfile(const QString &dir) const;
    void pollSetup();
    void setSetup(const QString &state, const QString &step, int percent, const QString &message);
    QVariantMap readStatusFile() const;

    QString m_retroarch;
    QVariantList m_systems;
    QVariantList m_recent;
    BoxArt *m_art = nullptr;
    GameDetails *m_details = nullptr;
    QTimer m_detailsLater;              // details came: the shelves again, once
    QVariantMap m_played;               // "system/file" -> when it was last played
    mutable QHash<QString, QPair<qint64, double>> m_shapes;   // a box's file -> its mtime, width / height
    void updateArt(const QString &systemId, const QString &fileName);
    QHash<QString, QString> m_artUrls;   // "system/file" -> its picture
    bool m_quiet = false;
    QVariantList m_installed;
    QString m_lastError;
    QString m_status;
    QProcess *m_process = nullptr;
    bool m_running = false;
    QString m_currentSystem, m_currentTitle;
    bool m_paused = false;
    int m_wantPause = -1;               // asked for, waiting for RetroArch's status
    QByteArray m_gameOutput;

    QString m_setupId;          // the request being followed
    QString m_setupState, m_setupStep, m_setupMessage;
    int m_setupPercent = 0;
    QElapsedTimer m_setupClock; // since the request went in
    QTimer m_setupPoll;
};
