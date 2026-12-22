#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QLocalSocket>
#include <QObject>
#include <memory>

class GameLibrary;
class QTimer;
class QWebSocket;

// Phones as game controllers. A phone playing along keeps a WebSocket open
// (/api/pad, see WebServer); each one gets a virtual gamepad from the box's
// gamepad helper (deploy/reely-gamepad-helper, over /run/reely-gamepad.sock,
// REEL_GAMEPAD_SOCKET in tests), which RetroArch takes for a controller.
//
// The phone says (JSON):
//   {"t":"join","name":"iPhone","key":"..."}   key: to come back as the same player
//   {"t":"s","m":<mask>}                       buttons down (bits as the helper's)
//   {"t":"menu"} / {"t":"resume"}              pause / go on, for everyone
//   {"t":"save"} / {"t":"load"}                RetroArch's save state
//   {"t":"exit"}                               end the game, for everyone
//   {"t":"leave"}                              stop playing along
// reely says:
//   {"t":"joined","player":2,"key","system","title","paused"}
//   {"t":"state","paused":true}   {"t":"ended"}   {"t":"error","error":"..."}
//
// Player numbers follow RetroArch's: controllers plugged in first, then
// each phone the lowest number free. A phone that drops (screen locked,
// Wi-Fi blip) keeps its pad and number for 20 s, its buttons let go.
class PadHub : public QObject
{
    Q_OBJECT
public:
    explicit PadHub(QObject *parent = nullptr);
    ~PadHub() override;

    void add(std::unique_ptr<QWebSocket> socket);

    // For the remote's state: the game and who plays it, or {} when none.
    QJsonObject gameState() const;

    // Controllers plugged in (not reely's phone pads), from
    // /proc/bus/input/devices (REEL_INPUT_DEVICES in tests).
    static int realControllers();
    // Which buttons the phone shows for a console.
    static QJsonArray buttonsFor(const QString &system);

    static constexpr int kGraceMs = 20000;

private:
    struct Player {
        QWebSocket *ws = nullptr;
        int id = 0;              // the helper's pad id
        int number = 0;          // player 2...
        QString name;
        QString key;
        bool open = false;       // the pad exists
        QTimer *grace = nullptr;
    };

    GameLibrary *games() const;
    void connectGames();
    void onMessage(Player *p, const QString &text);
    void join(Player *p, const QJsonObject &msg);
    void drop(Player *p);            // the phone went away: park, then remove
    void remove(Player *p);          // unplug its pad and forget it
    void send(Player *p, const QJsonObject &msg);
    void broadcast(const QJsonObject &msg);
    bool helper(const QByteArray &line);
    void onHelperReply();
    int freeNumber() const;
    int newId() const;
    Player *byId(int id) const;

    QList<Player *> m_players;
    QLocalSocket m_helper;
    QByteArray m_helperBuffer;
    QList<int> m_waitingOpen;        // pads asked for, in order
    bool m_gamesConnected = false;
};
