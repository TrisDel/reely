#pragma once

#include "VoiceWords.h"

#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QtQml/qqmlregistration.h>
#include <functional>

class QProcess;

// Voice control: the phone's microphone, understood on the box itself. QML
// singleton `Voice`; the phone comes in through /api/voice (WebServer).
//
// The listening is a program of its own (deploy/reely-voice), fetched
// together with its English model when somebody switches this on (about
// 50 MB, in ~/.local/share/reely/voice). It runs while it's used and for ten
// minutes after that. Nothing that's said is kept or sent anywhere.
class Voice : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString state READ state NOTIFY changed)      // "off", "installing", "on", "failed"
    Q_PROPERTY(int percent READ percent NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // What the TV shows: "", "awake" (it heard its name), "listening", "thinking", "done", "lost"
    Q_PROPERTY(QString phase READ phase NOTIFY changed)
    Q_PROPERTY(QString heard READ heard NOTIFY changed)      // the words
    Q_PROPERTY(QString did READ did NOTIFY changed)          // what came of it
    Q_PROPERTY(int took READ took NOTIFY changed)            // ms after the last word; -1: not used yet

public:
    Q_INVOKABLE void tell(const QString &did, bool ok = true);
    using Reply = std::function<void(const QJsonObject &)>;
    explicit Voice(QObject *parent = nullptr);
    ~Voice() override;

    static QString folder();
    static QString helper();
    QString state() const;
    int percent() const { return m_percent; }
    QString error() const { return m_error; }
    QString phase() const { return m_phase; }
    QString heard() const { return m_heard; }
    QString did() const { return m_did; }
    int took() const { return m_took; }
    QJsonObject status() const;

    // What there is to say: the apps on the home screen, and the titles of
    // the films and series (asked now and then, answered later).
    void setApps(std::function<QList<VoiceWords::App>()> apps) { m_apps = std::move(apps); }
    void setTitles(std::function<void(std::function<void(const QList<VoiceWords::Title> &)>)> titles) { m_askTitles = std::move(titles); }
    void forgetTitles();                      // another server

    Q_INVOKABLE void setOn(bool on);          // off: the program and the model go too

    // Somebody holds the button. 0: can't right now (status() says why).
    int begin(double rate);
    void sound(int id, const QByteArray &base64);
    void finish(int id, Reply reply);         // {ok, heard, did, ms}
    void drop(int id);
    // Hands-free: sound comes all the time, from the phone on the table. When
    // somebody says the name, the TV gets softer and a command follows. Ends
    // with drop, or when no sound comes any more. 0: can't right now.
    int room(double rate);
    // {on, woke: how often it heard its name, awake, heard, did, load, error}
    QJsonObject roomStatus(int id) const;
    static QString name() { return QStringLiteral("Okay Nabu"); }

    static constexpr int kQuietMs = 8000, kRestMs = 10 * 60 * 1000;

signals:
    void changed();
    void listening(bool on);
    // VoiceWords::Wish, with play and show already matched to a title: arg is
    // its id then, and app its type.
    void wished(const QString &what, const QString &arg, const QString &app, int number);

private:
    void setPhase(const QString &phase);
    bool start();
    void stop();
    void read();
    void send(const QJsonObject &line);
    void sendPhrases();
    void refreshTitles();
    void understood(const QString &text, const QString &free, int took);
    void answer(bool ok, const QString &did);
    void leaveRoom(const QString &error = {});

    std::function<QList<VoiceWords::App>()> m_apps;
    std::function<void(std::function<void(const QList<VoiceWords::Title> &)>)> m_askTitles;
    QList<VoiceWords::Title> m_titles;
    QStringList m_phrases;                    // as the program has them
    QElapsedTimer m_titlesAt;
    QPointer<QProcess> m_process, m_installer;
    QTimer m_quiet, m_rest, m_hide, m_roomQuiet;
    int m_room = 0, m_lastRoom = 0, m_woke = 0;
    double m_load = 0;
    QString m_roomError, m_roomHeard, m_roomDid;
    QByteArray m_buffer;
    bool m_on = false;
    int m_percent = 0, m_id = 0, m_current = 0, m_took = -1;
    QElapsedTimer m_since;
    Reply m_reply;
    QString m_error, m_phase, m_heard, m_did;
};
