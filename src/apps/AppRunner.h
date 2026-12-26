#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QTimer>
#include <functional>

// Runs an app from outside reely (apps/reely.ts): a Deno process of its own,
// started when something is asked and stopped after a while of nothing.
//
// Locked up twice. Deno lets it reach its own websites and nothing else: no
// files, programs, settings or other code (an import of a file would read
// it: the import map says no to all of them). And Linux itself (Landlock)
// keeps the process out of the home folder, whatever Deno would allow.
class AppRunner : public QObject
{
    Q_OBJECT
public:
    using Reply = std::function<void(const QJsonValue &answer, const QString &error)>;

    // code: main.ts; sites: the hosts it may reach.
    AppRunner(const QString &id, const QByteArray &code, const QStringList &sites, QObject *parent = nullptr);
    ~AppRunner() override;

    // Answered once, later; error is in words for the TV ("" for "it didn't
    // answer"). The number is for cancel(): then nothing comes.
    // part: what it has so far, before the answer (never after it).
    using Part = std::function<void(const QJsonValue &soFar)>;
    int ask(const QString &what, const QString &of, Reply reply, Part part = {}, int count = 0);      // count: how many it should give
    void cancel(int id);
    void stop();                              // whatever was asked fails
    void forget();                            // and its folder goes
    void setBlocked(bool blocked);            // taken back by the store: it never starts

    // What the app may ask of reely (youtube.channel(...) in apps/reely.ts):
    // answered once, later. Its own answer may take as long as this does.
    using Helper = std::function<void(const QJsonObject &wish, Reply reply)>;
    void setHelper(Helper helper) { m_helper = std::move(helper); }

    bool running() const { return m_process != nullptr; }
    QStringList can() const { return m_can; }     // known once it has started
    static QString deno();                    // where it is, or ""

    // Tests: how long an answer may take, and nothing may be asked.
    void setTimes(int answerMs, int restMs) { m_answerMs = answerMs; m_idle.setInterval(restMs); }

private:
    struct Asked { Reply reply; Part part; qint64 at; };
    bool start();
    void read();
    void ended(const QString &why);
    void help(const QJsonObject &wish);

    QString m_id;
    QByteArray m_code;
    QStringList m_sites, m_can;
    QProcess *m_process = nullptr;
    QByteArray m_rest;
    qsizetype m_logged = 0;
    QHash<int, Asked> m_asked;
    int m_last = 0;
    Helper m_helper;
    int m_helping = 0;                        // wishes still open
    int m_answerMs = 30000;
    bool m_blocked = false;
    QElapsedTimer m_clock;
    QTimer m_idle, m_watch;
};
