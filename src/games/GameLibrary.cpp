#include "GameLibrary.h"

#include "../core/AudioLevel.h"
#include "../search/Finder.h"
#include "BoxArt.h"
#include "GameDetails.h"

#ifdef REEL_WEB
#include "web/WebServer.h"
#endif

#include <QDateTime>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QUrl>
#include <QProcess>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QSettings>
#include <QStandardPaths>
#include <QTextStream>
#include <cmath>
#include <algorithm>

// In the order the set-up list shows them.
const QList<GameLibrary::System> GameLibrary::kSystems = {
    {"nes",     QStringLiteral("Nintendo Entertainment System"), QStringLiteral("nes"),
     QStringLiteral("nestopia_libretro.so"), {QStringLiteral("nes"), QStringLiteral("fds")},
     QStringLiteral("NES"), QStringLiteral("Nintendo Entertainment System · Nestopia"), false, true},
    {"snes",    QStringLiteral("Super Nintendo"), QStringLiteral("snes"),
     QStringLiteral("snes9x_libretro.so"), {QStringLiteral("sfc"), QStringLiteral("smc")},
     QStringLiteral("SNES"), QStringLiteral("Super Nintendo · Snes9x"), true, true},
    {"gb",      QStringLiteral("Game Boy / Color"), QStringLiteral("gb"),
     QStringLiteral("gambatte_libretro.so"), {QStringLiteral("gb"), QStringLiteral("gbc")},
     QStringLiteral("Game Boy and Game Boy Color"), QStringLiteral("Gambatte"), false, true},
    {"gba",     QStringLiteral("Game Boy Advance"), QStringLiteral("gba"),
     QStringLiteral("mgba_libretro.so"), {QStringLiteral("gba")},
     QStringLiteral("Game Boy Advance"), QStringLiteral("mGBA"), false, true},
    {"genesis", QStringLiteral("Sega Mega Drive"), QStringLiteral("genesis"),
     QStringLiteral("genesisplusgx_libretro.so"),
     {QStringLiteral("md"), QStringLiteral("bin"), QStringLiteral("gen"), QStringLiteral("smd")},
     QStringLiteral("Mega Drive / Genesis"), QStringLiteral("Genesis Plus GX"), true, false},
};

namespace {

QDir gamesRoot()
{
    // Tests point this anywhere; the box uses ~/games.
    const QByteArray overrideDir = qgetenv("REEL_GAMES_DIR");
    if (!overrideDir.isEmpty())
        return QDir(QString::fromUtf8(overrideDir));
    return QDir(QDir::home().filePath(QStringLiteral("games")));
}

QDir libretroDir()
{
    const QByteArray overrideDir = qgetenv("REEL_LIBRETRO_DIR");
    if (!overrideDir.isEmpty())
        return QDir(QString::fromUtf8(overrideDir));
    // Debian's multiarch folder: x86_64-linux-gnu on a PC, aarch64-linux-gnu
    // on a Pi or another ARM board.
    for (const char *dir : {"/usr/lib/x86_64-linux-gnu/libretro", "/usr/lib/aarch64-linux-gnu/libretro",
                            "/usr/lib/arm-linux-gnueabihf/libretro", "/usr/lib/libretro"})
        if (QFileInfo(QString::fromLatin1(dir)).isDir())
            return QDir(QString::fromLatin1(dir));
    return QDir(QStringLiteral("/usr/lib/x86_64-linux-gnu/libretro"));
}

// The Games installer's folder: its inbox (ours to write), its status.
QDir setupDir()
{
    const QByteArray overrideDir = qgetenv("REEL_GAMES_SETUP_DIR");
    return QDir(overrideDir.isEmpty() ? QStringLiteral("/var/lib/reely-games") : QString::fromUtf8(overrideDir));
}

// How long the installer may take to pick a request up (tests shorten it),
// and to say anything at all while it works.
qint64 pickupMs()
{
    const int ms = qEnvironmentVariableIntValue("REEL_GAMES_PICKUP_MS");
    return ms > 0 ? ms : 20 * 1000;
}
constexpr qint64 kSilentSecs = 15 * 60;

} // namespace

GameLibrary::~GameLibrary()
{
#ifdef REEL_WEB
    // The web server must not reach a library that's gone (one per test).
    if (WebServer::games() == this)
        WebServer::setGames(nullptr);
#endif
}

GameLibrary::GameLibrary(QObject *parent)
    : QObject(parent)
{
    m_volumeSteps.setInterval(45);   // two frames: a press and a release
    connect(&m_volumeSteps, &QTimer::timeout, this, &GameLibrary::followVolume);
    connect(AudioLevel::instance(), &AudioLevel::changed, this, &GameLibrary::followVolume);
#ifdef REEL_WEB
    WebServer::setGames(this);   // the web UI manages ROMs through /api/games
#endif
    detectRetroarch();
    m_art = new BoxArt(this);
    connect(m_art, &BoxArt::artChanged, this, &GameLibrary::updateArt);
    connect(m_art, &BoxArt::snapChanged, this, [this](const QString &system, const QString &file) {
        emit snapFound(system, file, BoxArt::snapOf(system, file));
    });
    m_details = new GameDetails(this);
    m_detailsLater.setSingleShot(true);
    m_detailsLater.setInterval(1500);
    connect(&m_detailsLater, &QTimer::timeout, this, &GameLibrary::scan);
    connect(m_details, &GameDetails::found, &m_detailsLater, qOverload<>(&QTimer::start));
    connect(this, &GameLibrary::runningChanged, this, [this] {
        m_art->setPaused(m_running || m_quiet);
        m_details->setPaused(m_running || m_quiet);
    });
    scan();

    m_setupPoll.setInterval(400);
    connect(&m_setupPoll, &QTimer::timeout, this, &GameLibrary::pollSetup);
    // reely restarted while the installer works: follow it again.
    const QVariantMap status = readStatusFile();
    const qint64 age = QDateTime::currentSecsSinceEpoch() - status.value(QStringLiteral("updated")).toLongLong();
    if (status.value(QStringLiteral("state")).toString() == QLatin1String("working") && age < kSilentSecs) {
        m_setupId = status.value(QStringLiteral("id")).toString();
        m_setupClock.start();
        setSetup(QStringLiteral("working"), status.value(QStringLiteral("step")).toString(),
                 status.value(QStringLiteral("percent")).toInt(), QString());
        m_setupPoll.start();
    }
}

void GameLibrary::detectRetroarch()
{
    const QString before = m_retroarch;
    const QByteArray overrideBin = qgetenv("REEL_RETROARCH");
    if (!overrideBin.isEmpty())
        m_retroarch = QFileInfo(QString::fromUtf8(overrideBin)).isExecutable() ? QString::fromUtf8(overrideBin) : QString();
    else
        m_retroarch = QStandardPaths::findExecutable(QStringLiteral("retroarch"));
    m_status = m_retroarch.isEmpty() ? tr("RetroArch isn't installed; the games app is unavailable") : QString();
    if (m_retroarch.isEmpty() && before.isEmpty() && !m_setupClock.isValid())
        qInfo("reely: retroarch not found; Games isn't set up");
    if (before != m_retroarch)
        emit availabilityChanged();
}

QString GameLibrary::corePath(const System &system) const
{
    const QString path = libretroDir().filePath(system.core);
    return QFile::exists(path) ? path : QString();
}

const GameLibrary::System *GameLibrary::findSystem(const QString &id) const
{
    for (const System &candidate : kSystems)
        if (candidate.id == id)
            return &candidate;
    return nullptr;
}

// A plain, visible file name: no folders, no way out, no hidden files.
bool GameLibrary::isPlainName(const QString &fileName)
{
    return !fileName.isEmpty() && fileName.size() <= 255 && !fileName.startsWith(QLatin1Char('.'))
        && !fileName.contains(QLatin1Char('/')) && !fileName.contains(QLatin1Char('\\'))
        && !fileName.contains(QLatin1String("..")) && !fileName.contains(QChar(0));
}

void GameLibrary::setQuiet(bool quiet)
{
    m_quiet = quiet;
    m_art->setPaused(m_running || m_quiet);
    m_details->setPaused(m_running || m_quiet);
}

QString GameLibrary::snapOf(const QString &systemId, const QString &fileName) const
{
    return isPlainName(fileName) ? BoxArt::snapOf(systemId, fileName) : QString();
}

QString GameLibrary::artOf(const QString &systemId, const QString &fileName) const
{
    return m_artUrls.value(systemId + QLatin1Char('/') + fileName);
}

void GameLibrary::updateArt(const QString &systemId, const QString &fileName)
{
    const System *system = findSystem(systemId);
    if (!system)
        return;
    const QVariantMap entry = romEntry(*system, fileName);
    const auto update = [&](QVariantList &roms) {
        for (QVariant &rom : roms)
            if (rom.toMap().value(QStringLiteral("name")) == fileName && rom.toMap().value(QStringLiteral("system")) == systemId)
                rom = entry;
    };
    update(m_recent);
    for (QVariantList *list : {&m_systems, &m_installed})
        for (QVariant &v : *list) {
            QVariantMap s = v.toMap();
            if (s.value(QStringLiteral("id")) != systemId)
                continue;
            QVariantList roms = s.value(QStringLiteral("roms")).toList();
            update(roms);
            s.insert(QStringLiteral("roms"), roms);
            v = s;
        }
    const QString url = entry.value(QStringLiteral("art")).toString();
    m_artUrls.insert(systemId + QLatin1Char('/') + fileName, url);
    emit artFound(systemId, fileName, url);
}

void GameLibrary::scan()
{
    const QVariantList before[] = {m_systems, m_installed, m_recent};
    m_systems.clear();
    m_installed.clear();
    m_played = QSettings().value(QStringLiteral("games/played")).toMap();
    QList<GameDetails::Rom> lookUp;
    const QDir root = gamesRoot();
    for (const System &system : kSystems) {
        if (corePath(system).isEmpty())
            continue; // core package not installed: the system stays hidden
        QStringList roms;
        const QDir dir(root.filePath(system.folder));
        // (Case-insensitive: "Zelda.SFC" counts too.)
        QStringList patterns;
        for (const QString &extension : system.extensions)
            patterns << QStringLiteral("*.") + extension;
        roms = dir.entryList(patterns, QDir::Files, QDir::Name | QDir::IgnoreCase);
        roms.removeDuplicates();
        QVariantList entries;
        entries.reserve(roms.size());
        for (const QString &rom : std::as_const(roms)) {
            entries << romEntry(system, rom);
            lookUp.append({system.id, rom, dir.filePath(rom)});
        }
        const QVariantMap entry{{QStringLiteral("id"), system.id},
                                {QStringLiteral("name"), system.name},
                                {QStringLiteral("extensions"), system.extensions},
                                {QStringLiteral("romCount"), roms.size()},
                                {QStringLiteral("roms"), entries}};
        m_installed << entry;
        if (!roms.isEmpty())
            m_systems << entry; // on the TV, only systems with something to play
    }
    // Recently played: what's still there, newest first.
    m_recent.clear();
    for (const QString &key : QSettings().value(QStringLiteral("games/recent")).toStringList()) {
        const QString id = key.section(QLatin1Char('/'), 0, 0), file = key.section(QLatin1Char('/'), 1);
        const System *system = findSystem(id);
        if (system && !corePath(*system).isEmpty() && isPlainName(file)
            && QFileInfo::exists(root.filePath(system->folder + QLatin1Char('/') + file)))
            m_recent << romEntry(*system, file);
    }
    m_artUrls.clear();
    for (const QVariant &system : std::as_const(m_installed))
        for (const QVariant &rom : system.toMap().value(QStringLiteral("roms")).toList()) {
            const QVariantMap r = rom.toMap();
            m_artUrls.insert(r.value(QStringLiteral("system")).toString() + QLatin1Char('/') + r.value(QStringLiteral("name")).toString(),
                             r.value(QStringLiteral("art")).toString());
        }
    m_details->want(lookUp);
    // The same as before: the shelves stay as they are.
    if (before[0] != m_systems || before[1] != m_installed || before[2] != m_recent)
        emit changed();
}

// One game for the shelves: its file, a clean title, its console, its box
// art (or none yet: then looked for).
QVariantMap GameLibrary::romEntry(const System &system, const QString &file) const
{
    static const QRegularExpression tags(QStringLiteral("\\s*(\\([^)]*\\)|\\[[^\\]]*\\])"));
    const QString base = QFileInfo(file).completeBaseName();
    QString title = QString(base).remove(tags).simplified();
    if (title.isEmpty())
        title = base;
    // The lists' way of sorting, "Legend of Zelda, The - Link's Awakening",
    // the way it's said: "The Legend of Zelda - Link's Awakening".
    static const QRegularExpression article(QStringLiteral("^(.+?), (The|A|An)( - .*)?$"));
    if (const auto m = article.match(title); m.hasMatch())
        title = m.captured(2) + QLatin1Char(' ') + m.captured(1) + m.captured(3);
    const QString art = BoxArt::state(system.id, file);
    if (art == QLatin1String("pending"))
        m_art->want(system.id, file, gamesRoot().filePath(system.folder + QLatin1Char('/') + file));
    else                    // the box is settled: then a picture from the game
        m_art->wantSnap(system.id, file, gamesRoot().filePath(system.folder + QLatin1Char('/') + file));
    static const QHash<QString, QString> shortNames{
        {QStringLiteral("nes"), QStringLiteral("NES")}, {QStringLiteral("snes"), QStringLiteral("SNES")},
        {QStringLiteral("gb"), QStringLiteral("Game Boy")}, {QStringLiteral("gba"), QStringLiteral("Game Boy Advance")},
        {QStringLiteral("genesis"), QStringLiteral("Mega Drive")}};
    const QString png = BoxArt::pathFor(system.id, file);
    // The box's shape, so its card can be as wide as the box is: read from
    // the file's header once.
    double shape = 0;
    if (art == QLatin1String("found")) {
        const qint64 when = QFileInfo(png).lastModified().toSecsSinceEpoch();
        const auto it = m_shapes.constFind(png);
        if (it != m_shapes.constEnd() && it->first == when) {
            shape = it->second;
        } else {
            const QSize size = QImageReader(png).size();
            shape = size.height() > 0 ? double(size.width()) / size.height() : 0;
            m_shapes.insert(png, {when, shape});
        }
    }
    QVariantMap out{{QStringLiteral("name"), file},
            {QStringLiteral("system"), system.id},
            {QStringLiteral("title"), title},
            {QStringLiteral("console"), shortNames.value(system.id, system.id)},
            {QStringLiteral("artState"), art},
            // The modification time in the address: a new picture shows at once.
            {QStringLiteral("art"), art == QLatin1String("found")
                 ? QUrl::fromLocalFile(png).toString() + QStringLiteral("?v=")
                       + QString::number(QFileInfo(png).lastModified().toSecsSinceEpoch())
                 : QString()},
            {QStringLiteral("shape"), shape},
            {QStringLiteral("played"), m_played.value(system.id + QLatin1Char('/') + file).toLongLong()}};
    out.insert(GameDetails::of(system.id, file));
    return out;
}

bool GameLibrary::hasRom(const QString &systemId, const QString &fileName) const
{
    const System *system = findSystem(systemId);
    return system && isPlainName(fileName)
        && QFileInfo(gamesRoot().filePath(system->folder + QLatin1Char('/') + fileName)).isFile();
}

void GameLibrary::refresh()
{
    scan();
}

QVariantList GameLibrary::search(const QString &text) const
{
    QVariantList out;
    for (const QVariant &system : m_systems)
        for (const QVariant &rom : system.toMap().value(QStringLiteral("roms")).toList())
            if (Finder::matches(rom.toMap().value(QStringLiteral("title")).toString(), text))
                out << rom;
    Finder::sort(out, text);
    return out;
}

bool GameLibrary::importRom(const QString &systemId, const QString &fileName, const QByteArray &data)
{
    auto fail = [this](const QString &why) { m_lastError = why; return false; };
    const System *system = findSystem(systemId);
    if (!system)
        return fail(tr("unknown system"));
    if (data.isEmpty() || data.size() > 64 * 1024 * 1024)
        return fail(tr("empty, or larger than 64 MB"));
    if (!isPlainName(fileName))
        return fail(tr("not a plain file name"));
    if (!system->extensions.contains(QFileInfo(fileName).suffix().toLower()))
        return fail(tr("%1 takes .%2 files").arg(system->name, system->extensions.join(QLatin1String(", ."))));
    if (!gamesRoot().mkpath(system->folder))
        return fail(tr("couldn't create the folder"));
    const QString path = gamesRoot().filePath(system->folder + QLatin1Char('/') + fileName);
    if (QFileInfo(path).isSymLink())
        return fail(tr("a link with that name is in the way"));
    // Written next to it and renamed when complete: a full disk or a failed
    // write never leaves half a ROM, nor destroys one with the same name.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return fail(tr("couldn't save it (disk full?)"));
    m_lastError.clear();
    scan();
    return true;
}

namespace {
// Unpacks the game files of a zip, with Python's zipfile (python3 is one of
// reely's dependencies): streamed, so a file whose real size isn't what its
// header says (a zip bomb) stops at the cap. Only plain names come out,
// numbered in the output folder; prints what it did as JSON.
const char *kUnzip = R"PY(
import json, os, sys, zipfile, zlib
src, out, cap, exts = sys.argv[1], sys.argv[2], int(sys.argv[3]), set(sys.argv[4].split(","))
res = {"files": [], "skipped": []}
try:
    z = zipfile.ZipFile(src)
except (zipfile.BadZipFile, OSError):
    print(json.dumps({"error": "bad"}))
    sys.exit(0)
total = 0
for info in z.infolist()[:500]:
    path = info.filename.replace(chr(92), "/")
    name = path.rsplit("/", 1)[-1]
    if info.is_dir() or not name or name.startswith(".") or "__MACOSX/" in path:
        continue
    ext = name.rsplit(".", 1)[-1].lower() if "." in name else ""
    if ext not in exts:
        res["skipped"].append({"name": name, "why": "other"})
        continue
    if info.flag_bits & 1:
        res["skipped"].append({"name": name, "why": "password"})
        continue
    dest = os.path.join(out, str(len(res["files"])))
    n = 0
    try:
        with z.open(info) as f, open(dest, "wb") as o:
            while True:
                b = f.read(1 << 20)
                if not b:
                    break
                n += len(b)
                total += len(b)
                if n > cap or total > 4 * cap:
                    raise OverflowError()
                o.write(b)
    except OverflowError:
        os.remove(dest)
        res["skipped"].append({"name": name, "why": "large"})
        continue
    except (zipfile.BadZipFile, NotImplementedError, RuntimeError, zlib.error, EOFError):
        os.remove(dest)
        res["skipped"].append({"name": name, "why": "broken"})
        continue
    res["files"].append({"name": name, "path": dest})
print(json.dumps(res))
)PY";
constexpr qint64 kMaxRom = 64 * 1024 * 1024;
} // namespace

QVariantMap GameLibrary::importArchive(const QString &fileName, const QByteArray &data)
{
    auto fail = [](const QString &why) { return QVariantMap{{QStringLiteral("error"), why}}; };
    if (!isPlainName(fileName) || !fileName.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive))
        return fail(tr("not a .zip file"));
    if (data.isEmpty() || data.size() > kMaxRom)
        return fail(tr("empty, or larger than 64 MB"));
    QTemporaryDir tmp;
    if (!tmp.isValid())
        return fail(tr("couldn't unpack it (disk full?)"));
    QFile zip(tmp.filePath(QStringLiteral("in.zip")));
    if (!zip.open(QIODevice::WriteOnly) || zip.write(data) != data.size())
        return fail(tr("couldn't unpack it (disk full?)"));
    zip.close();
    QDir().mkpath(tmp.filePath(QStringLiteral("out")));

    QStringList extensions;
    for (const System &system : kSystems)
        extensions << system.extensions;
    QProcess unzip;
    unzip.start(QStringLiteral("python3"), {QStringLiteral("-I"), QStringLiteral("-c"), QString::fromLatin1(kUnzip),
                                            zip.fileName(), tmp.filePath(QStringLiteral("out")),
                                            QString::number(kMaxRom), extensions.join(QLatin1Char(','))});
    if (!unzip.waitForFinished(60000) || unzip.exitCode() != 0) {
        unzip.kill();
        return fail(tr("couldn't unpack it"));
    }
    const QJsonObject result = QJsonDocument::fromJson(unzip.readAllStandardOutput()).object();
    if (result.contains(QStringLiteral("error")))
        return fail(tr("not a zip file, or a damaged one"));

    QVariantList added, skipped;
    const auto reason = [](const QString &why) {
        return why == QLatin1String("password") ? tr("needs a password")
             : why == QLatin1String("large") ? tr("larger than 64 MB")
             : why == QLatin1String("broken") ? tr("damaged in the zip")
             : tr("not a game file");
    };
    for (const QJsonValue &v : result.value(QStringLiteral("skipped")).toArray()) {
        const QString why = v[QStringLiteral("why")].toString();
        if (why != QLatin1String("other"))   // readmes and such: not worth a mention
            skipped << QVariantMap{{QStringLiteral("name"), v[QStringLiteral("name")].toString()},
                                   {QStringLiteral("why"), reason(why)}};
    }
    for (const QJsonValue &v : result.value(QStringLiteral("files")).toArray()) {
        const QString name = v[QStringLiteral("name")].toString();
        const QString suffix = QFileInfo(name).suffix().toLower();
        const System *target = nullptr;
        for (const System &system : kSystems)
            if (system.extensions.contains(suffix))
                target = &system;
        QFile part(v[QStringLiteral("path")].toString());
        if (!target || !part.open(QIODevice::ReadOnly)) {
            skipped << QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("why"), tr("couldn't unpack it")}};
            continue;
        }
        if (corePath(*target).isEmpty()) {
            skipped << QVariantMap{{QStringLiteral("name"), name},
                                   {QStringLiteral("why"), tr("%1 isn't set up").arg(target->title)}};
            continue;
        }
        if (!importRom(target->id, name, part.readAll())) {
            skipped << QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("why"), m_lastError}};
            continue;
        }
        added << QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("system"), target->id},
                             {QStringLiteral("console"), target->title}};
    }
    if (added.isEmpty() && skipped.isEmpty())
        return fail(tr("No game in %1").arg(fileName));
    return {{QStringLiteral("added"), added}, {QStringLiteral("skipped"), skipped}};
}

bool GameLibrary::deleteRom(const QString &systemId, const QString &fileName)
{
    const System *system = findSystem(systemId);
    if (!system || !isPlainName(fileName)) {
        m_lastError = tr("no such ROM");
        return false;
    }
    const QString path = gamesRoot().filePath(system->folder + QLatin1Char('/') + fileName);
    if (!QFileInfo(path).isFile() || !QFile::remove(path)) {
        m_lastError = tr("no such ROM");
        return false;
    }
    m_art->forget(system->id, fileName);
    GameDetails::forget(system->id, fileName);
    m_lastError.clear();
    scan();
    return true;
}

QString GameLibrary::writeOverrides() const
{
    // Back on the remote (Esc) leaves the game at once and returns to reely;
    // by default RetroArch wants it pressed twice. Commands come on its
    // standard input (pause, save state... from the phones). Controllers:
    // the udev driver, profiles from reely's own folder (the phone pads'
    // profile, plus the system's own profiles linked in).
    const QString base = QDir::home().filePath(QStringLiteral(".config/retroarch"));
    const QString path = base + QStringLiteral("/reely-overrides.cfg");
    const QString autoconfig = base + QStringLiteral("/reely-autoconfig");
    QDir().mkpath(base);
    writeControllerProfile(autoconfig);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return {};
    file.write("input_exit_emulator = \"escape\"\nquit_press_twice = \"false\"\n"
               "stdin_cmd_enable = \"true\"\n"
               "input_joypad_driver = \"udev\"\ninput_autodetect_enable = \"true\"\n");
    file.write("joypad_autoconfig_dir = \"" + autoconfig.toUtf8() + "\"\n");
    file.write(audioSettings());
    return file.commit() ? path : QString();
}

// The sound where films have theirs: ALSA. Left to itself, Debian's RetroArch
// looks for PulseAudio, which the box doesn't have, and plays on in silence.
// Volume and mute as reely's own stand now.
QByteArray GameLibrary::audioSettings()
{
    const AudioLevel *level = AudioLevel::instance();
    QByteArray out = "audio_driver = \"alsa\"\naudio_enable = \"true\"\naudio_out_rate = \"48000\"\n";
    // [audio] device in reely.conf is mpv's name for it ("alsa/plughw:CARD=x,DEV=5",
    // which reads as a list when unquoted). Empty: ALSA's default, like films.
    const QVariant v = QSettings().value(QStringLiteral("audio/device"));
    const QString device = (v.typeId() == QMetaType::QStringList ? v.toStringList().join(QLatin1Char(',')) : v.toString()).trimmed();
    const QString pcm = device.startsWith(QLatin1String("alsa/")) ? device.mid(5).remove(QLatin1Char('"')) : QString();
    out += "audio_device = \"" + pcm.toUtf8() + "\"\n";
    out += "audio_volume = \"" + QByteArray::number(halfDecibels(level->volume()) / 2.0, 'f', 1) + "\"\n";
    out += QByteArray("audio_mute_enable = \"") + (level->muted() || level->volume() == 0 ? "true" : "false") + "\"\n";
    return out;
}

// reely's volume (mpv's curve: the cube) in RetroArch's half-decibel steps.
int GameLibrary::halfDecibels(int volume)
{
    return volume <= 0 ? -160 : std::max(-160, int(std::lround(120.0 * std::log10(volume / 100.0))));
}

// The volume changed during a game: RetroArch takes one small step at a time.
void GameLibrary::followVolume()
{
    if (!m_running) {
        m_volumeSteps.stop();
        return;
    }
    const AudioLevel *level = AudioLevel::instance();
    const bool mute = level->muted() || level->volume() == 0;
    const int target = halfDecibels(level->volume());
    if (mute != m_gameMuted) {
        if (command("MUTE"))
            m_gameMuted = mute;
    } else if (!mute && target != m_gameVolume) {
        if (command(target > m_gameVolume ? "VOLUME_UP" : "VOLUME_DOWN"))
            m_gameVolume += target > m_gameVolume ? 1 : -1;
    } else {
        m_volumeSteps.stop();
        return;
    }
    if (!m_volumeSteps.isActive())
        m_volumeSteps.start();
}

// RetroArch's profile for the phones' gamepads ("reely phone pad", made by
// the gamepad helper). Its udev driver numbers a pad's buttons in key-code
// order: BTN_SOUTH 0, EAST 1, NORTH 2, WEST 3, TL 4, TR 5, SELECT 6,
// START 7, DPAD_UP..RIGHT 8-11. RetroArch's B is the bottom button, A the
// right one, as on a SNES pad.
void GameLibrary::writeControllerProfile(const QString &dir) const
{
    const QString udev = dir + QStringLiteral("/udev");
    QDir().mkpath(udev);
    QSaveFile file(udev + QStringLiteral("/reely-phone-pad.cfg"));
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        file.write("input_driver = \"udev\"\n"
                   "input_device = \"reely phone pad\"\n"
                   "input_device_display_name = \"Phone\"\n"
                   "input_b_btn = \"0\"\ninput_a_btn = \"1\"\ninput_x_btn = \"2\"\ninput_y_btn = \"3\"\n"
                   "input_l_btn = \"4\"\ninput_r_btn = \"5\"\n"
                   "input_select_btn = \"6\"\ninput_start_btn = \"7\"\n"
                   "input_up_btn = \"8\"\ninput_down_btn = \"9\"\ninput_left_btn = \"10\"\ninput_right_btn = \"11\"\n");
        file.commit();
    }
    // Real controllers (PlayStation, Xbox, Switch Pro...): RetroArch's own
    // layouts, which Debian doesn't have. Written out once per version.
    QFile all(QStringLiteral(":/qt/qml/Reely/data/controllers.txt"));
    QFile mark(udev + QStringLiteral("/.from-reely"));
    const QByteArray version = QCoreApplication::applicationVersion().toUtf8();
    if (!(mark.open(QIODevice::ReadOnly) && mark.readAll() == version) && all.open(QIODevice::ReadOnly)) {
        mark.close();
        QFile f;                                    // "@@name", then its lines
        for (QByteArray line = all.readLine(); !line.isEmpty(); line = all.readLine()) {
            if (line.startsWith("@@")) {
                const QString name = QString::fromUtf8(line.mid(2)).trimmed();
                f.close();
                f.setFileName(udev + QLatin1Char('/') + name);
                if (!name.endsWith(QLatin1String(".cfg")) || !isPlainName(name))
                    continue;
                f.remove();                         // maybe a link
                if (!f.open(QIODevice::WriteOnly))
                    qWarning("reely: couldn't write the layout of %s", qPrintable(name));
            } else if (f.isOpen() && !line.startsWith("input_menu_toggle")) {
                // (Without RetroArch's own menu: that button, held, leaves the game.)
                f.write(line);
            }
        }
        f.close();
        if (mark.open(QIODevice::WriteOnly))
            mark.write(version);
    }
    // And the system's, if it does ship some: linked in, one by one.
    for (const char *system : {"/usr/share/libretro/autoconfig/udev", "/usr/share/retroarch/autoconfig/udev"}) {
        const QDir from(QString::fromLatin1(system));
        if (!from.exists())
            continue;
        for (const QFileInfo &f : from.entryInfoList({QStringLiteral("*.cfg")}, QDir::Files)) {
            const QString link = udev + QLatin1Char('/') + f.fileName();
            if (!QFileInfo::exists(link) && !QFileInfo(link).isSymLink())
                QFile::link(f.absoluteFilePath(), link);
        }
    }
}

bool GameLibrary::command(const QByteArray &line)
{
    if (!m_process || m_process->state() != QProcess::Running)
        return false;
    return m_process->write(line + '\n') > 0;
}

void GameLibrary::pauseGame(bool pause)
{
    if (!m_running)
        return;
    // Ask first: someone may have paused on RetroArch's own keys. The
    // answer (readGameOutput) toggles if needed; no answer, our own count.
    m_wantPause = pause ? 1 : 0;
    command("GET_STATUS");
    QTimer::singleShot(500, this, [this] {
        if (m_wantPause < 0)
            return;
        const bool want = m_wantPause == 1;
        m_wantPause = -1;
        if (want != m_paused && command("PAUSE_TOGGLE")) {
            m_paused = want;
            emit gamePausedChanged();
        }
    });
}

void GameLibrary::readGameOutput()
{
    m_gameOutput += m_process->readAllStandardOutput();
    int nl;
    while ((nl = m_gameOutput.indexOf('\n')) >= 0) {
        const QByteArray line = m_gameOutput.left(nl).trimmed();
        m_gameOutput.remove(0, nl + 1);
        if (!line.startsWith("GET_STATUS ")) {
            if (!line.isEmpty())
                qInfo("retroarch: %s", line.constData());
            continue;
        }
        const bool paused = line.startsWith("GET_STATUS PAUSED");
        if (paused != m_paused) {
            m_paused = paused;
            emit gamePausedChanged();
        }
        if (m_wantPause >= 0) {
            const bool want = m_wantPause == 1;
            m_wantPause = -1;
            if (want != m_paused && command("PAUSE_TOGGLE")) {
                m_paused = want;
                emit gamePausedChanged();
            }
        }
    }
    if (m_gameOutput.size() > 64 * 1024)
        m_gameOutput.clear();
}

void GameLibrary::saveState() { command("SAVE_STATE"); }
void GameLibrary::loadState() { command("LOAD_STATE"); }

void GameLibrary::showMessage(const QString &text)
{
    QString clean = text;
    clean.replace(QLatin1Char('\n'), QLatin1Char(' ')).replace(QLatin1Char('\r'), QLatin1Char(' '));
    command("SHOW_MSG " + clean.left(120).toUtf8());
}

void GameLibrary::quitGame()
{
    QProcess *process = m_process;
    if (!process || !command("QUIT"))
        return;
    QTimer::singleShot(3000, process, [process] {
        if (process->state() != QProcess::NotRunning)
            process->terminate();
    });
}

void GameLibrary::ensureConfig()
{
    // A minimal retroarch.cfg on first use: fullscreen, saves/states under
    // ~/.config/retroarch. Never overwritten - the user owns it afterwards.
    const QString dir = QDir::home().filePath(QStringLiteral(".config/retroarch"));
    const QString cfg = dir + QStringLiteral("/retroarch.cfg");
    if (QFile::exists(cfg))
        return;
    QDir().mkpath(dir);
    QFile file(cfg);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return;
    QTextStream out(&file);
    out << "fullscreen = \"true\"\n"
        << "config_save_on_exit = \"true\"\n"

        << "savefile_directory = \"" << dir << "/saves\"\n"
        << "savestate_directory = \"" << dir << "/states\"\n"
        << "screenshot_directory = \"" << dir << "/screenshots\"\n";
}

void GameLibrary::play(const QString &systemId, const QString &fileName)
{
    if (m_running || !available())
        return;
    const System *system = findSystem(systemId);
    if (!system || !isPlainName(fileName))
        return;
    const QString core = corePath(*system);
    const QString rom = gamesRoot().filePath(system->folder + QLatin1Char('/') + fileName);
    if (core.isEmpty() || !QFile::exists(rom))
        return;
    ensureConfig();

    auto *process = new QProcess(this);
    m_process = process;
    process->setProgram(m_retroarch);
    // reely's own settings ride on top of retroarch.cfg every time, so they
    // also reach a config RetroArch has saved since (it rewrites the file).
    QStringList args{QStringLiteral("--fullscreen"), QStringLiteral("-L"), core};
    const QString overrides = writeOverrides();
    if (!overrides.isEmpty())
        args << QStringLiteral("--appendconfig") << overrides;
    args << rom;
    process->setArguments(args);
    // Its errors go to reely's (the journal); its output is read (answers
    // to GET_STATUS, the rest logged): left unread in a pipe, a chatty core
    // would fill it and freeze the game.
    process->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    connect(process, &QProcess::readyReadStandardOutput, this, [this, process] {
        if (m_process == process)
            readGameOutput();
    });
    auto done = [this, process] {
        if (m_process != process)
            return; // already handled (an error, then finished)
        m_process = nullptr;
        process->deleteLater();
        m_running = false;
        m_paused = false;
        m_wantPause = -1;
        m_gameOutput.clear();
        emit runningChanged();
    };
    connect(process, &QProcess::errorOccurred, this, [process, done](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return; // it ran and crashed: finished() follows
        qWarning("reely: couldn't start RetroArch: %s", qPrintable(process->errorString()));
        done();
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [done](int exitCode, QProcess::ExitStatus status) {
                if (status != QProcess::NormalExit || exitCode != 0)
                    qWarning("reely: RetroArch stopped (%s %d)",
                             status == QProcess::NormalExit ? "exit code" : "crashed,", exitCode);
                done();
            });
    // Recently played, newest first.
    QSettings settings;
    QStringList recent = settings.value(QStringLiteral("games/recent")).toStringList();
    const QString key = system->id + QLatin1Char('/') + fileName;
    recent.removeAll(key);
    recent.prepend(key);
    settings.setValue(QStringLiteral("games/recent"), recent.mid(0, 10));
    QVariantMap played = settings.value(QStringLiteral("games/played")).toMap();
    played.insert(key, QDateTime::currentSecsSinceEpoch());
    settings.setValue(QStringLiteral("games/played"), played);
    QTimer::singleShot(0, this, &GameLibrary::scan);
    m_currentSystem = system->id;
    m_currentTitle = QFileInfo(fileName).completeBaseName();
    m_paused = false;
    m_gameVolume = halfDecibels(AudioLevel::instance()->volume());
    m_gameMuted = AudioLevel::instance()->muted() || AudioLevel::instance()->volume() == 0;
    process->start();
    m_running = true;
    emit runningChanged();
}

// ---------------------------------------------------------------- setting up

QVariantList GameLibrary::consoles() const
{
    QVariantList out;
    for (const System &system : kSystems) {
        int romCount = 0;
        for (const QVariant &v : m_installed) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("id")).toString() == system.id)
                romCount = m.value(QStringLiteral("romCount")).toInt();
        }
        out << QVariantMap{{QStringLiteral("id"), system.id},
                           {QStringLiteral("name"), system.title},
                           {QStringLiteral("detail"), system.detail},
                           {QStringLiteral("nonfree"), system.nonfree},
                           {QStringLiteral("suggested"), system.suggested},
                           {QStringLiteral("installed"), !corePath(system).isEmpty()},
                           {QStringLiteral("romCount"), romCount}};
    }
    return out;
}

bool GameLibrary::canSetUp() const
{
    const QFileInfo inbox(setupDir().filePath(QStringLiteral("inbox")));
    return inbox.isDir() && inbox.isWritable();
}

QVariantMap GameLibrary::setupStatus() const
{
    return {{QStringLiteral("canSetUp"), canSetUp()},
            {QStringLiteral("state"), m_setupState},
            {QStringLiteral("step"), m_setupStep},
            {QStringLiteral("percent"), m_setupPercent},
            {QStringLiteral("message"), m_setupMessage}};
}

void GameLibrary::setSetup(const QString &state, const QString &step, int percent, const QString &message)
{
    if (state == m_setupState && step == m_setupStep && percent == m_setupPercent && message == m_setupMessage)
        return;
    m_setupState = state;
    m_setupStep = step;
    m_setupPercent = qBound(0, percent, 100);
    m_setupMessage = message;
    emit setupChanged();
}

QVariantMap GameLibrary::readStatusFile() const
{
    QFile file(setupDir().filePath(QStringLiteral("status.json")));
    if (!file.open(QIODevice::ReadOnly) || file.size() > 64 * 1024)
        return {};
    return QJsonDocument::fromJson(file.readAll()).object().toVariantMap();
}

bool GameLibrary::setUp(const QStringList &consoleIds)
{
    if (m_setupState == QLatin1String("working") || !canSetUp())
        return false;
    QJsonArray ids;
    for (const QString &id : consoleIds) {
        if (!findSystem(id))
            return false;
        if (!ids.contains(id))
            ids.append(id);
    }
    m_setupId = QString::number(QRandomGenerator::global()->generate64(), 16);
    // Written next to it and renamed: the installer never sees half of one.
    QSaveFile file(setupDir().filePath(QStringLiteral("inbox/request")));
    if (!file.open(QIODevice::WriteOnly)
        || file.write(QJsonDocument(QJsonObject{{"id", m_setupId}, {"consoles", ids}}).toJson(QJsonDocument::Compact)) < 0
        || !file.commit()) {
        qWarning("reely: couldn't ask the Games installer: %s", qPrintable(file.errorString()));
        return false;
    }
    qInfo("reely: Games set-up asked for: %s", ids.isEmpty() ? "removing Games" : qPrintable(consoleIds.join(QLatin1Char(' '))));
    m_setupClock.start();
    setSetup(QStringLiteral("working"), QStringLiteral("waiting"), 0, QString());
    m_setupPoll.start();
    return true;
}

void GameLibrary::clearSetup()
{
    if (m_setupState == QLatin1String("working"))
        return;
    setSetup(QString(), QString(), 0, QString());
}

void GameLibrary::pollSetup()
{
    const QVariantMap status = readStatusFile();
    const QString request = setupDir().filePath(QStringLiteral("inbox/request"));
    auto fail = [this](const QString &why) {
        m_setupPoll.stop();
        qWarning("reely: Games set-up: %s", qPrintable(why));
        setSetup(QStringLiteral("failed"), m_setupStep, m_setupPercent, why);
    };

    if (status.value(QStringLiteral("id")).toString() != m_setupId) {
        if (m_setupClock.elapsed() < pickupMs())
            return;
        if (QFile::exists(request)) {
            QFile::remove(request);
            fail(tr("The installer on the box didn't start. On the box, run: sudo reely-setup"));
        } else if (m_setupClock.elapsed() > 3 * pickupMs()) {
            fail(tr("The installer stopped unexpectedly. You can find its log here: /var/lib/reely-games/last.log"));
        }
        return;
    }

    const QString state = status.value(QStringLiteral("state")).toString();
    const QString step = status.value(QStringLiteral("step")).toString();
    const int percent = status.value(QStringLiteral("percent")).toInt();
    const qint64 age = QDateTime::currentSecsSinceEpoch() - status.value(QStringLiteral("updated")).toLongLong();
    if (state == QLatin1String("working")) {
        if (age > kSilentSecs)
            fail(tr("The installer has stopped responding. You can find its log here: /var/lib/reely-games/last.log"));
        else
            setSetup(state, step, percent, QString());
        return;
    }

    m_setupPoll.stop();
    detectRetroarch();
    scan();
    if (state == QLatin1String("done")) {
        QStringList missing;
        for (const QVariant &id : status.value(QStringLiteral("missing")).toList())
            if (const System *system = findSystem(id.toString()))
                missing << system->title;
        const QString note = missing.isEmpty() ? QString()
            : tr("Not available on this system: %1").arg(missing.join(QLatin1String(", ")));
        qInfo("reely: Games set-up done%s%s", note.isEmpty() ? "" : ": ", qPrintable(note));
        setSetup(QStringLiteral("done"), step, 100, note);
    } else {
        const QString message = status.value(QStringLiteral("message")).toString();
        fail(message.isEmpty() ? tr("Setting up Games failed") : message);
    }
}
