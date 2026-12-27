#include "Voice.h"

#ifdef REEL_WEB
#include "web/WebServer.h"
#endif

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTime>
#include <utility>

QString Voice::folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/reely/voice");
}

QString Voice::helper()
{
    const QString set = qEnvironmentVariable("REEL_VOICE_HELPER");
    return set.isEmpty() ? QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../libexec/reely/reely-voice")) : set;
}

Voice::Voice(QObject *parent)
    : QObject(parent)
    , m_on(QSettings().value(QStringLiteral("voice/on"), false).toBool())
{
    m_quiet.setSingleShot(true);
    m_quiet.setInterval(kQuietMs);
    connect(&m_quiet, &QTimer::timeout, this, [this] {        // the phone went away while speaking
        if (m_reply)
            answer(false, tr("That took too long. Try it once more."));
        else
            drop(m_current);
    });
    m_rest.setSingleShot(true);
    m_rest.setInterval(kRestMs);
    connect(&m_rest, &QTimer::timeout, this, &Voice::stop);
    m_hide.setSingleShot(true);
    m_roomQuiet.setSingleShot(true);
    m_roomQuiet.setInterval(kQuietMs);
    connect(&m_roomQuiet, &QTimer::timeout, this, [this] { leaveRoom(); });
    connect(&m_hide, &QTimer::timeout, this, [this] { setPhase({}); });
#ifdef REEL_WEB
    WebServer::setVoice(this);
#endif
}

Voice::~Voice()
{
#ifdef REEL_WEB
    WebServer::setVoice(nullptr);
#endif
    for (QProcess *p : {m_process.data(), m_installer.data()})
        if (p) {
            p->disconnect(this);
            p->kill();
            p->waitForFinished(1000);
        }
}

QString Voice::state() const
{
    if (m_installer)
        return QStringLiteral("installing");
    if (!m_error.isEmpty())
        return QStringLiteral("failed");
    return m_on && QFile::exists(folder() + QStringLiteral("/libvosk.so")) ? QStringLiteral("on") : QStringLiteral("off");
}

QJsonObject Voice::status() const
{
    return {{"state", state()}, {"percent", m_percent}, {"error", m_error}, {"name", name()}};
}

void Voice::setPhase(const QString &phase)
{
    const auto ears = [](const QString &p) { return p == QLatin1String("listening") || p == QLatin1String("awake"); };
    const bool was = ears(m_phase), is = ears(phase);
    m_phase = phase;
    if (was != is)
        emit listening(is);
    emit changed();
}

// ---------------------------------------------------------------- on and off
void Voice::setOn(bool on)
{
    m_error.clear();
    if (!on) {
        if (m_installer) {
            m_installer->disconnect(this);
            m_installer->kill();
            m_installer->deleteLater();
            m_installer = nullptr;
        }
        drop(m_current);
        leaveRoom();
        stop();
        m_on = false;
        QSettings().setValue(QStringLiteral("voice/on"), false);
        QDir(folder()).removeRecursively();
        QDir(folder() + QStringLiteral(".new")).removeRecursively();
        emit changed();
        return;
    }
    if (m_installer || state() == QLatin1String("on"))
        return;
    m_percent = 0;
    QDir().mkpath(QFileInfo(folder()).path());
    auto *p = new QProcess(this);
    m_installer = p;
    connect(p, &QProcess::readyReadStandardOutput, this, [this, p] {
        while (p->canReadLine()) {
            const QJsonObject o = QJsonDocument::fromJson(p->readLine()).object();
            if (o.contains(QStringLiteral("percent")))
                m_percent = o.value(QStringLiteral("percent")).toInt();
            if (const QString e = o.value(QStringLiteral("error")).toString(); !e.isEmpty()) {
                qWarning("reely: voice: %s", qPrintable(e));
                m_error = tr("The speech software couldn't be fetched. Check the internet connection, and try again.");
            }
        }
        emit changed();
    });
    const auto ended = [this, p](bool ok) {
        p->deleteLater();
        if (m_installer != p)
            return;
        m_installer = nullptr;
        if (!ok && m_error.isEmpty())
            m_error = tr("The speech software couldn't be installed.");
        m_on = ok;
        QSettings().setValue(QStringLiteral("voice/on"), ok);
        if (ok) {
            m_error.clear();
            refreshTitles();
        }
        emit changed();
    };
    connect(p, &QProcess::finished, this, [ended](int code, QProcess::ExitStatus s) { ended(s == QProcess::NormalExit && code == 0); });
    connect(p, &QProcess::errorOccurred, this, [ended](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) ended(false); });
    p->start(QStringLiteral("python3"), {QStringLiteral("-I"), helper(), QStringLiteral("--install"), folder()});
    emit changed();
}

// ---------------------------------------------------------------- the program that listens
bool Voice::start()
{
    if (m_process)
        return true;
    auto *p = new QProcess(this);
    m_process = p;
    m_buffer.clear();
    m_phrases.clear();
    connect(p, &QProcess::readyReadStandardOutput, this, &Voice::read);
    connect(p, &QProcess::readyReadStandardError, this, [p] { qWarning("reely: voice: %s", p->readAllStandardError().trimmed().left(500).constData()); });
    const auto ended = [this, p] {
        p->deleteLater();
        if (m_process != p)
            return;
        m_process = nullptr;
        leaveRoom(tr("The box stopped listening. Try it once more."));
        if (m_current)
            answer(false, tr("Listening stopped. Try it once more."));
    };
    connect(p, &QProcess::finished, this, ended);
    connect(p, &QProcess::errorOccurred, this, [ended](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) ended(); });
    p->start(QStringLiteral("python3"), {QStringLiteral("-I"), helper(), folder()});
    return true;
}

void Voice::stop()
{
    m_rest.stop();
    if (QProcess *p = m_process) {
        m_process = nullptr;
        p->disconnect(this);
        connect(p, &QProcess::finished, p, &QObject::deleteLater);
        p->setParent(nullptr);
        p->kill();
    }
}

void Voice::send(const QJsonObject &line)
{
    if (m_process)
        m_process->write(QJsonDocument(line).toJson(QJsonDocument::Compact) + '\n');
}

void Voice::sendPhrases()
{
    const QList<VoiceWords::App> apps = m_apps ? m_apps() : QList<VoiceWords::App>();
    const QStringList now = VoiceWords::phrases(apps, m_titles);
    if (now == m_phrases)
        return;
    m_phrases = now;
    send({{"commands", QJsonArray::fromStringList(VoiceWords::phrases(apps, {}))}, {"phrases", QJsonArray::fromStringList(now)}});
}

void Voice::refreshTitles()
{
    if (!m_askTitles || (m_titlesAt.isValid() && m_titlesAt.elapsed() < 6 * 3600 * 1000))
        return;
    m_titlesAt.start();
    m_askTitles([self = QPointer<Voice>(this)](const QList<VoiceWords::Title> &titles) {
        if (!self)
            return;
        if (titles.isEmpty()) {
            self->m_titlesAt.invalidate();           // the server was away: ask again the next time
            return;
        }
        self->m_titles = titles;
        qInfo("reely: voice: %lld films and series by name", qlonglong(titles.size()));
        if (!self->m_current)
            self->sendPhrases();
    });
}

void Voice::forgetTitles()
{
    m_titles.clear();
    m_titlesAt.invalidate();
}

// ---------------------------------------------------------------- somebody speaks
int Voice::begin(double rate)
{
    if (state() != QLatin1String("on") || !start())
        return 0;
    if (m_reply)
        answer(false, tr("Something else was said after it."));
    leaveRoom(tr("Somebody used the microphone button. Start it again."));
    m_hide.stop();
    m_rest.stop();
    refreshTitles();
    sendPhrases();
    m_current = ++m_id;
    m_heard.clear();
    m_did.clear();
    send({{"start", m_current}, {"rate", rate}});
    m_quiet.start();
    setPhase(QStringLiteral("listening"));
    return m_current;
}

int Voice::room(double rate)
{
    if (state() != QLatin1String("on") || !start())
        return 0;
    drop(m_current);
    leaveRoom(tr("Another phone started to listen."));
    m_rest.stop();
    refreshTitles();
    sendPhrases();
    m_room = m_lastRoom = ++m_id;
    m_woke = 0;
    m_load = 0;
    m_roomError.clear();
    m_roomHeard.clear();
    m_roomDid.clear();
    send({{"room", m_room}, {"rate", rate}});
    m_roomQuiet.start();
    qInfo("reely: voice: hands-free");
    return m_room;
}

void Voice::leaveRoom(const QString &error)
{
    if (!m_room)
        return;
    send({{"drop", m_room}});
    m_room = 0;
    m_roomError = error;
    m_roomQuiet.stop();
    m_rest.start();
    if (m_phase == QLatin1String("awake"))
        setPhase({});
}

QJsonObject Voice::roomStatus(int id) const
{
    if (!id || id != m_lastRoom)
        return {{"on", false}, {"error", m_room ? tr("Another phone started to listen.") : QString()}};
    return {{"on", id == m_room}, {"woke", m_woke}, {"awake", m_room && m_phase == QLatin1String("awake")},
            {"heard", m_roomHeard}, {"did", m_roomDid}, {"load", m_load}, {"error", m_roomError}};
}

void Voice::sound(int id, const QByteArray &base64)
{
    if (id && id == m_room) {
        m_roomQuiet.start();
        send({{"sound", QString::fromLatin1(base64)}});
        return;
    }
    if (id != m_current || !id || m_reply)
        return;
    m_quiet.start();
    send({{"sound", QString::fromLatin1(base64)}});
}

void Voice::finish(int id, Reply reply)
{
    if (id != m_current || !id || m_reply) {
        reply({{"ok", false}, {"heard", ""}, {"did", tr("Try it once more.")}, {"ms", 0}});
        return;
    }
    m_reply = std::move(reply);
    m_since.start();
    m_quiet.start(3 * kQuietMs);                       // the model may still be loading
    send({{"stop", id}});
    setPhase(QStringLiteral("thinking"));
}

void Voice::drop(int id)
{
    if (id && id == m_room)
        leaveRoom();
    if (!id || id != m_current)
        return;
    send({{"drop", id}});
    m_current = 0;
    m_quiet.stop();
    m_rest.start();
    if (const Reply reply = std::exchange(m_reply, nullptr))
        reply({{"ok", false}, {"heard", ""}, {"did", ""}, {"ms", 0}});
    setPhase({});
}

void Voice::read()
{
    m_buffer += m_process->readAllStandardOutput();
    for (qsizetype end; (end = m_buffer.indexOf('\n')) >= 0;) {
        const QJsonObject o = QJsonDocument::fromJson(m_buffer.left(end)).object();
        m_buffer.remove(0, end + 1);
        if (const QString e = o.value(QStringLiteral("error")).toString(); !e.isEmpty())
            qWarning("reely: voice: %s", qPrintable(e));
        if (m_room && o.value(QStringLiteral("woke")).toInt() == m_room) {
            ++m_woke;
            m_hide.stop();
            m_heard.clear();
            m_did.clear();
            setPhase(QStringLiteral("awake"));
        } else if (m_room && o.value(QStringLiteral("noroom")).toInt() == m_room) {
            leaveRoom(tr("The part that listens for its name couldn't be fetched. Check the box's internet connection, and try again."));
        } else if (m_room && o.value(QStringLiteral("room")).toInt() == m_room) {
            m_load = o.value(QStringLiteral("load")).toDouble();
        } else if (m_room && o.value(QStringLiteral("heard")).toInt() == m_room) {
            const QString text = o.value(QStringLiteral("text")).toString(), free = o.value(QStringLiteral("free")).toString().simplified();
            if (QString(text).remove(QStringLiteral("[unk]")).trimmed().isEmpty() && free.isEmpty()) {
                setPhase({});                          // nothing followed: as if nothing happened
            } else {
                understood(text, free, o.value(QStringLiteral("ms")).toInt());
                m_roomHeard = m_heard;
                m_roomDid = m_did;
            }
        }
        if (m_current && m_reply && o.value(QStringLiteral("heard")).toInt() == m_current)
            understood(o.value(QStringLiteral("text")).toString(), o.value(QStringLiteral("free")).toString().simplified(), int(m_since.elapsed()));
        if (!m_process)
            return;
    }
}

void Voice::understood(const QString &text, const QString &free, int took)
{
    m_took = took;
    const QList<VoiceWords::App> apps = m_apps ? m_apps() : QList<VoiceWords::App>();
    VoiceWords::Wish w = VoiceWords::understand(text, free, apps);
    m_heard = free.isEmpty() || (w.what != QLatin1String("search") && !w.what.isEmpty() && !text.contains(QLatin1String("[unk]"))) ? QString(text).remove(QStringLiteral("[unk]")).simplified() : free;
    m_heard.replace(QStringLiteral("you tube"), QStringLiteral("YouTube"));
    const auto appName = [&](const QString &key) {
        for (const VoiceWords::App &a : apps)
            if (a.key == key)
                return a.name;
        return key;
    };
    const QString &k = w.what;
    if (k.isEmpty()) {
        answer(false, m_heard.isEmpty() ? tr("I didn't hear anything.") : tr("I don't know what to do with that. Try it once more, or say \"search for\"."));
        return;
    }
    if (k == QLatin1String("play") || k == QLatin1String("show")) {
        // "Star Wars episode four" is a film, "Breaking Bad episode four" isn't.
        int at = w.episode ? VoiceWords::find(w.whole, m_titles, QStringLiteral("Movie")) : -1;
        if (at >= 0)
            w.number = 0, w.episode = false;
        const QString only = w.episode ? QStringLiteral("Series") : QString();
        if (at < 0)
            at = VoiceWords::find(w.arg, m_titles, only);
        if (at < 0 && !free.isEmpty()) {
            VoiceWords::Wish again = VoiceWords::understand(free, {}, {});
            at = VoiceWords::find(again.arg, m_titles, again.episode ? QStringLiteral("Series") : QString());
            if (at >= 0)
                w.number = again.number, w.episode = again.episode;
        }
        if (at < 0) {
            answer(false, w.episode && !w.arg.isEmpty() ? tr("I can't find a series called \"%1\".").arg(w.arg)
                                                        : tr("I can't find that. Try it once more, or say \"search for\"."));
            return;
        }
        const VoiceWords::Title &t = m_titles.at(at);
        if (w.number == VoiceWords::Wish::kFromStart && t.type == QLatin1String("Series"))
            w.number = 1001, w.episode = true;
        emit wished(k, t.id, t.type, w.number);
        const int season = w.number / 1000, episode = w.number % 1000;
        answer(true, k != QLatin1String("play") ? t.name : !w.episode ? tr("Playing %1").arg(t.name)
            : w.number < 0 ? tr("The newest episode of %1").arg(t.name) : w.number == 0 ? tr("The next episode of %1").arg(t.name)
            : !episode ? tr("%1, season %2").arg(t.name).arg(season) : !season ? tr("%1, episode %2").arg(t.name).arg(episode)
            : tr("%1, season %2, episode %3").arg(t.name).arg(season).arg(episode));
        return;
    }
    if (k == QLatin1String("ask")) {
        if (w.arg.isEmpty()) {
            answer(false, tr("Say what to ask %1, for example \"ask %1 to …\".").arg(appName(w.app)));
            return;
        }
        emit wished(k, w.arg, w.app, 0);
        // The app's own answer comes a little later: tell().
        answer(true, tr("Asking %1…").arg(appName(w.app)));
        return;
    }
    if (k == QLatin1String("search")) {
        if (w.arg.isEmpty() && w.app.isEmpty()) {
            answer(false, tr("Say what you want to search for."));
            return;
        }
        // A title of your own, as it's written.
        if (const int at = w.app.isEmpty() || w.app == QLatin1String("tv") ? VoiceWords::find(w.arg, m_titles) : -1; at >= 0)
            w.arg = m_titles.at(at).name;
        emit wished(k, w.arg, w.app, 0);
        answer(true, w.app.isEmpty() ? tr("Searching for \"%1\"").arg(w.arg) : w.arg.isEmpty() ? appName(w.app) : tr("Searching %1 for \"%2\"").arg(appName(w.app), w.arg));
        return;
    }
    emit wished(k, w.arg, w.app, w.number);
    const int n = std::abs(w.number);
    const auto length = [](int minutes) {
        const int h = minutes / 60, m = minutes % 60;
        const QString hours = h == 1 ? tr("one hour") : tr("%1 hours").arg(h), rest = m == 1 ? tr("one minute") : tr("%1 minutes").arg(m);
        return !h ? rest : !m ? hours : tr("%1 and %2").arg(hours, rest);
    };
    const QString time = n >= 60 && n % 60 == 0 ? length(n / 60) : n == 1 ? tr("one second") : tr("%1 seconds").arg(n);
    answer(true, k == QLatin1String("pause") ? tr("Pause") : k == QLatin1String("resume") ? tr("Play") : k == QLatin1String("stop") ? tr("Stop")
        : k == QLatin1String("next") ? (w.arg.isEmpty() ? tr("Next") : tr("Next episode"))
        : k == QLatin1String("restart") ? tr("From the beginning") : k == QLatin1String("subtitles") ? (w.number ? tr("Subtitles on") : tr("Subtitles off"))
        : k == QLatin1String("time") ? QTime::currentTime().toString(QStringLiteral("HH:mm")) : k == QLatin1String("playing") ? tr("What's playing") : k == QLatin1String("previous") ? tr("Previous")
        : k == QLatin1String("seek") ? (w.number < 0 ? tr("Back %1").arg(time) : tr("Forward %1").arg(time))
        : k == QLatin1String("volume") ? (w.number < 0 ? tr("Quieter") : tr("Louder")) : k == QLatin1String("volumeTo") ? tr("Volume %1").arg(w.number)
        : k == QLatin1String("mute") ? tr("Sound off") : k == QLatin1String("unmute") ? tr("Sound on")
        : k == QLatin1String("open") ? (w.arg == QLatin1String("settings") ? tr("Settings") : appName(w.arg))
        : k == QLatin1String("standby") ? tr("Good night") : k == QLatin1String("shutdown") ? tr("Shut down")
        : k == QLatin1String("sleep") ? (w.number > 0 ? tr("Sleep timer: %1").arg(length(w.number)) : tr("Sleep timer off"))
        : w.arg == QLatin1String("ok") ? tr("OK") : w.arg.left(1).toUpper() + w.arg.mid(1));
}

// What an app answered when it was spoken to, in the same place as reely's
// own answer.
void Voice::tell(const QString &did, bool ok)
{
    m_did = did;
    setPhase(QString());
    setPhase(ok ? QStringLiteral("done") : QStringLiteral("lost"));
    m_hide.start(ok ? 4000 : 6000);
}

void Voice::answer(bool ok, const QString &did)
{
    m_did = did;
    m_current = 0;
    m_quiet.stop();
    if (!m_room)
        m_rest.start();
    qInfo("reely: voice: %s, after %d ms", ok ? "understood" : "not understood", m_took);
    setPhase(ok ? QStringLiteral("done") : QStringLiteral("lost"));
    m_hide.start(ok ? 2500 : 5000);
    if (const Reply reply = std::exchange(m_reply, nullptr))
        reply({{"ok", ok}, {"heard", m_heard}, {"did", did}, {"ms", m_took}});
}
