#include "PadHub.h"

#include "WebServer.h"
#include "games/GameLibrary.h"

#include <QFile>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTimer>
#include <QWebSocket>

namespace {
QString helperPath()
{
    const QByteArray p = qgetenv("REEL_GAMEPAD_SOCKET");
    return p.isEmpty() ? QStringLiteral("/run/reely-gamepad.sock") : QString::fromUtf8(p);
}
constexpr int kMaxPlayers = 4;
constexpr quint32 kAllButtons = (1u << 12) - 1;
} // namespace

PadHub::PadHub(QObject *parent)
    : QObject(parent)
{
    connect(&m_helper, &QLocalSocket::readyRead, this, &PadHub::onHelperReply);
    connect(&m_helper, &QLocalSocket::disconnected, this, [this] {
        // The helper went (restarted): its pads went with it.
        for (Player *p : std::as_const(m_players))
            p->open = false;
        m_waitingOpen.clear();
    });
}

PadHub::~PadHub()
{
    qDeleteAll(m_players);
}

GameLibrary *PadHub::games() const
{
    return WebServer::games();
}

void PadHub::connectGames()
{
    GameLibrary *g = games();
    if (m_gamesConnected || !g)
        return;
    m_gamesConnected = true;
    connect(g, &GameLibrary::gamePausedChanged, this, [this, g] {
        broadcast({{"t", "state"}, {"paused", g->gamePaused()}});
    });
    connect(g, &GameLibrary::runningChanged, this, [this, g] {
        if (g->running())
            return;
        // The game ended: every phone back to the remote, every pad unplugged.
        broadcast({{"t", "ended"}});
        const QList<Player *> players = m_players;
        for (Player *p : players)
            remove(p);
    });
}

int PadHub::realControllers()
{
    const QByteArray path = qgetenv("REEL_INPUT_DEVICES");
    QFile f(path.isEmpty() ? QStringLiteral("/proc/bus/input/devices") : QString::fromUtf8(path));
    if (!f.open(QIODevice::ReadOnly))
        return 0;
    int count = 0;
    QString name;
    static const QRegularExpression js(QStringLiteral("\\bjs\\d+\\b"));
    for (const QByteArray &raw : f.readAll().split('\n')) {
        const QString line = QString::fromUtf8(raw);
        if (line.startsWith(QLatin1String("N: Name=")))
            name = line.mid(8).remove(QLatin1Char('"'));
        else if (line.startsWith(QLatin1String("H: Handlers=")) && js.match(line).hasMatch()
                 && name != QLatin1String("reely phone pad"))
            ++count;
    }
    return count;
}

QJsonArray PadHub::buttonsFor(const QString &system)
{
    // Names on the phone's buttons, by RetroArch's buttons behind them.
    // The Mega Drive's A B C are RetroArch's Y B A (Genesis Plus GX).
    if (system == QLatin1String("snes"))
        return {"a", "b", "x", "y", "l", "r"};
    if (system == QLatin1String("gba"))
        return {"a", "b", "l", "r"};
    if (system == QLatin1String("genesis"))
        return {"y:A", "b:B", "a:C"};
    return {"a", "b"};   // NES, Game Boy
}

QJsonObject PadHub::gameState() const
{
    GameLibrary *g = games();
    if (!g || !g->running())
        return {};
    QJsonArray players;
    const int real = realControllers();
    for (int n = 1; n <= real && n <= kMaxPlayers; ++n)
        players.append(QJsonObject{{"player", n}, {"name", "Controller"}, {"phone", false}});
    for (const Player *p : m_players)
        if (p->number > 0)
            players.append(QJsonObject{{"player", p->number}, {"name", p->name}, {"phone", true}});
    return {{"title", g->currentTitle()}, {"system", g->currentSystem()}, {"paused", g->gamePaused()},
            {"players", players}, {"buttons", buttonsFor(g->currentSystem())}};
}

int PadHub::freeNumber() const
{
    const int real = realControllers();
    for (int n = real + 1; n <= kMaxPlayers; ++n) {
        bool taken = false;
        for (const Player *p : m_players)
            taken = taken || p->number == n;
        if (!taken)
            return n;
    }
    return 0;
}

int PadHub::newId() const
{
    for (int id = 1; id < 100; ++id)
        if (!byId(id))
            return id;
    return 0;
}

PadHub::Player *PadHub::byId(int id) const
{
    for (Player *p : m_players)
        if (p->id == id)
            return p;
    return nullptr;
}

void PadHub::add(std::unique_ptr<QWebSocket> socket)
{
    QWebSocket *ws = socket.release();
    ws->setParent(this);
    auto *player = new Player;
    player->ws = ws;
    m_players.append(player);
    connect(ws, &QWebSocket::textMessageReceived, this, [this, ws](const QString &text) {
        for (Player *p : std::as_const(m_players))
            if (p->ws == ws)
                return onMessage(p, text);
    });
    connect(ws, &QWebSocket::disconnected, this, [this, ws] {
        ws->deleteLater();
        for (Player *p : std::as_const(m_players))
            if (p->ws == ws)
                return drop(p);
    });
}

void PadHub::send(Player *p, const QJsonObject &msg)
{
    if (p->ws)
        p->ws->sendTextMessage(QString::fromUtf8(QJsonDocument(msg).toJson(QJsonDocument::Compact)));
}

void PadHub::broadcast(const QJsonObject &msg)
{
    for (Player *p : std::as_const(m_players))
        if (p->number > 0)
            send(p, msg);
}

bool PadHub::helper(const QByteArray &line)
{
    if (m_helper.state() != QLocalSocket::ConnectedState) {
        m_helper.connectToServer(helperPath());
        if (!m_helper.waitForConnected(1000))
            return false;
    }
    return m_helper.write(line + '\n') > 0 && m_helper.flush();
}

void PadHub::onMessage(Player *p, const QString &text)
{
    if (text.size() > 2000)
        return;
    const QJsonObject msg = QJsonDocument::fromJson(text.toUtf8()).object();
    const QString t = msg.value(QStringLiteral("t")).toString();
    GameLibrary *g = games();
    if (t == QLatin1String("s")) {
        if (p->open)
            helper(QStringLiteral("set %1 %2").arg(p->id).arg(quint32(msg.value(QStringLiteral("m")).toInt()) & kAllButtons).toLatin1());
        return;
    }
    if (t == QLatin1String("join"))
        return join(p, msg);
    if (p->number == 0 || !g)
        return;     // the rest only for players
    if (t == QLatin1String("menu"))
        g->pauseGame(true);
    else if (t == QLatin1String("resume"))
        g->pauseGame(false);
    else if (t == QLatin1String("save")) {
        g->saveState();
        g->showMessage(tr("Saved by player %1").arg(p->number));
    } else if (t == QLatin1String("load")) {
        g->loadState();
        g->showMessage(tr("Loaded by player %1").arg(p->number));
    } else if (t == QLatin1String("exit"))
        g->quitGame();
    else if (t == QLatin1String("leave")) {
        g->showMessage(tr("Player %1 left").arg(p->number));
        send(p, {{"t", "left"}});
        QWebSocket *ws = p->ws;
        remove(p);
        if (ws)
            ws->close();
    }
}

void PadHub::join(Player *p, const QJsonObject &msg)
{
    connectGames();
    GameLibrary *g = games();
    auto refuse = [this, p](const QString &why) { send(p, {{"t", "error"}, {"error", why}}); };
    if (!g || !g->running())
        return refuse(tr("No game is playing on the TV."));
    if (p->number > 0)
        return;     // joined already

    // Coming back (the screen was locked): the same pad and number.
    const QString key = msg.value(QStringLiteral("key")).toString();
    if (!key.isEmpty()) {
        for (Player *parked : std::as_const(m_players)) {
            if (parked != p && !parked->ws && parked->key == key && parked->open) {
                parked->ws = p->ws;
                p->ws = nullptr;
                m_players.removeOne(p);
                delete p;
                if (parked->grace)
                    parked->grace->stop();
                send(parked, {{"t", "joined"}, {"player", parked->number}, {"key", parked->key},
                              {"system", g->currentSystem()}, {"title", g->currentTitle()},
                              {"paused", g->gamePaused()}, {"buttons", buttonsFor(g->currentSystem())}});
                return;
            }
        }
    }

    const int number = freeNumber();
    const int id = newId();
    if (number == 0 || id == 0)
        return refuse(tr("Four players are playing already."));
    QString name = msg.value(QStringLiteral("name")).toString().left(30);
    name.remove(QRegularExpression(QStringLiteral("[^\\w .'-]")));
    p->name = name.trimmed().isEmpty() ? tr("Phone") : name.trimmed();
    p->id = id;
    p->number = number;     // held while the helper answers
    if (!helper(QStringLiteral("open %1").arg(id).toLatin1())) {
        p->number = 0;
        p->id = 0;
        qWarning("reely: no gamepad helper at %s", qPrintable(helperPath()));
        return refuse(tr("This box can't make game controllers yet. On the box, run: sudo reely-setup"));
    }
    m_waitingOpen.append(id);
}

void PadHub::onHelperReply()
{
    m_helperBuffer += m_helper.readAll();
    int nl;
    while ((nl = m_helperBuffer.indexOf('\n')) >= 0) {
        const QString line = QString::fromLatin1(m_helperBuffer.left(nl));
        m_helperBuffer.remove(0, nl + 1);
        static const QRegularExpression re(QStringLiteral("^(ok|err) (\\d+)(.*)$"));
        const auto m = re.match(line);
        if (!m.hasMatch())
            continue;
        const int id = m.captured(2).toInt();
        if (!m_waitingOpen.removeOne(id))
            continue;       // answers to set/close: nothing to do
        Player *p = byId(id);
        if (!p)
            continue;
        GameLibrary *g = games();
        if (m.captured(1) == QLatin1String("ok") && g && g->running()) {
            p->open = true;
            p->key = QString::number(QRandomGenerator::global()->generate64(), 36);
            send(p, {{"t", "joined"}, {"player", p->number}, {"key", p->key},
                     {"system", g->currentSystem()}, {"title", g->currentTitle()},
                     {"paused", g->gamePaused()}, {"buttons", buttonsFor(g->currentSystem())}});
            g->showMessage(tr("Player %1 joined · %2").arg(p->number).arg(p->name));
            qInfo("reely: player %d joined from a phone (%s)", p->number, qPrintable(p->name));
        } else {
            qWarning("reely: the gamepad helper said: %s", qPrintable(line));
            send(p, {{"t", "error"}, {"error", tr("Couldn't make a game controller for this phone.")}});
            p->number = 0;
            p->id = 0;
        }
    }
}

void PadHub::drop(Player *p)
{
    p->ws = nullptr;
    if (!p->open) {
        remove(p);
        return;
    }
    helper(QStringLiteral("set %1 0").arg(p->id).toLatin1());   // nothing stays held
    if (!p->grace) {
        p->grace = new QTimer(this);
        p->grace->setSingleShot(true);
        connect(p->grace, &QTimer::timeout, this, [this, p] {
            if (!m_players.contains(p) || p->ws)
                return;
            if (GameLibrary *g = games())
                g->showMessage(tr("Player %1 left").arg(p->number));
            remove(p);
        });
    }
    p->grace->start(kGraceMs);
}

void PadHub::remove(Player *p)
{
    if (!m_players.removeOne(p))
        return;
    if (p->open)
        helper(QStringLiteral("close %1").arg(p->id).toLatin1());
    if (p->grace) {
        p->grace->stop();
        p->grace->deleteLater();
    }
    if (p->ws)
        p->ws->close();
    delete p;
}
