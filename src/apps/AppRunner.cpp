#include "AppRunner.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFileInfo>
#include <QPointer>
#include <QStandardPaths>
#include <QUrl>

#include <vector>

#include <fcntl.h>
#include <linux/landlock.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace {

constexpr qsizetype kMaxLine = 4 * 1024 * 1024;      // an answer
constexpr int kMaxWishes = 40;                        // open at once
constexpr qsizetype kMaxLog = 64 * 1024;             // what it prints, per run

QByteArray dataUrl(const QByteArray &code) { return "data:application/typescript;base64," + code.toBase64(); }

// Runs in the new process, before Deno: only plain system calls here.
void lockFiles(const std::vector<QByteArray> &read, const QByteArray &own)
{
    setpriority(PRIO_PROCESS, 0, 5);                 // the film comes first
    const rlimit none{0, 0};
    setrlimit(RLIMIT_CORE, &none);
    const long abi = syscall(SYS_landlock_create_ruleset, nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION);
    if (abi < 1)
        return;                                      // an older Linux: Deno's lock is there all the same
    constexpr __u64 look = LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
    __u64 all = (LANDLOCK_ACCESS_FS_MAKE_SYM << 1) - 1;
#ifdef LANDLOCK_ACCESS_FS_REFER
    if (abi >= 2)
        all |= LANDLOCK_ACCESS_FS_REFER;
#endif
#ifdef LANDLOCK_ACCESS_FS_TRUNCATE
    if (abi >= 3)
        all |= LANDLOCK_ACCESS_FS_TRUNCATE;
#endif
    landlock_ruleset_attr rules{};
    rules.handled_access_fs = all;
    const int set = int(syscall(SYS_landlock_create_ruleset, &rules, sizeof rules, 0));
    if (set < 0)
        return;
    const auto allow = [set](const char *path, __u64 what) {
        const int fd = open(path, O_PATH | O_CLOEXEC);
        if (fd < 0)
            return;
        landlock_path_beneath_attr rule{};
        rule.allowed_access = what;
        rule.parent_fd = fd;
        if (syscall(SYS_landlock_add_rule, set, LANDLOCK_RULE_PATH_BENEATH, &rule, 0) != 0) {
            // A file, not a folder: only what files have.
            rule.allowed_access = what & (LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE);
            syscall(SYS_landlock_add_rule, set, LANDLOCK_RULE_PATH_BENEATH, &rule, 0);
        }
        close(fd);
    };
    for (const QByteArray &path : read)
        allow(path.constData(), look);
    allow("/dev", look | LANDLOCK_ACCESS_FS_WRITE_FILE);
    allow(own.constData(), all);
    prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    syscall(SYS_landlock_restrict_self, set, 0);
    close(set);
}

} // namespace

AppRunner::AppRunner(const QString &id, const QByteArray &code, const QStringList &sites, QObject *parent)
    : QObject(parent), m_id(id), m_code(code), m_sites(sites)
{
    m_idle.setSingleShot(true);
    m_idle.setInterval(5 * 60 * 1000);
    connect(&m_idle, &QTimer::timeout, this, &AppRunner::stop);
    m_watch.setInterval(250);
    connect(&m_watch, &QTimer::timeout, this, [this] {
        if (m_helping > 0)
            return;                          // it waits for reely, not the other way round
        for (const Asked &a : std::as_const(m_asked))
            if (m_clock.elapsed() - a.at > m_answerMs) {
                ended(QStringLiteral("it took too long to answer"));     // may be stuck: a new one next time
                return;
            }
    });
    m_clock.start();
}

AppRunner::~AppRunner()
{
    m_asked.clear();
    stop();
}

QString AppRunner::deno()
{
    const QString set = QString::fromUtf8(qgetenv("REEL_DENO"));
    return set.isEmpty() ? QStandardPaths::findExecutable(QStringLiteral("deno")) : set;
}

bool AppRunner::start()
{
    if (m_blocked)
        return false;
    if (m_process)
        return true;
    const QString program = deno();
    if (program.isEmpty()) {
        qWarning("reely: app %s: there's no Deno to run it (sudo reely-setup fetches it)", qPrintable(m_id));
        return false;
    }
    const QString own = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/reely/apps/") + m_id;
    const auto write = [&](const QString &name, const QByteArray &what) {
        QFile f(own + QLatin1Char('/') + name);
        return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(what) == what.size();
    };
    QFile sdk(QStringLiteral(":/apps/reely.ts"));
    if (!QDir().mkpath(own) || !sdk.open(QIODevice::ReadOnly))
        return false;
    // The app's code travels inside boot.ts, as data: so it has no folder
    // of its own to import from, and boot.ts is the one file there is.
    const QString boot = QUrl::fromLocalFile(own + QStringLiteral("/boot.ts")).toString(QUrl::FullyEncoded);
    QByteArray first = "import { serve } from \"reely\";\n";
    QStringList net = m_sites;
    // Tests: "https://archive.org=http://127.0.0.1:18095", a stand-in for a site.
    if (const QByteArray standIn = qgetenv("REEL_APPS_SITE"); standIn.contains('=')) {
        const QByteArray site = standIn.left(standIn.indexOf('=')), at = standIn.mid(standIn.indexOf('=') + 1);
        first += "const real = fetch; globalThis.fetch = (u: any, o?: any) => real(String(u).replace(\"" + site + "\", \"" + at + "\"), o);\n";
        net << QUrl(QString::fromUtf8(at)).authority();
    }
    first += "await import(\"" + dataUrl(m_code) + "\");\nawait serve();\n";
    const QJsonObject map{{"imports", QJsonObject{{"reely", QString::fromLatin1(dataUrl(sdk.readAll()))},
                                                  {"file:///", QJsonValue::Null}, {boot, boot}}}};
    if (!write(QStringLiteral("boot.ts"), first) || !write(QStringLiteral("map.json"), QJsonDocument(map).toJson()))
        return false;

    m_process = new QProcess(this);
    m_process->setWorkingDirectory(own);
    m_process->setProgram(program);
    QStringList args{QStringLiteral("run"), QStringLiteral("--quiet"), QStringLiteral("--no-prompt"), QStringLiteral("--no-remote"),
                     QStringLiteral("--no-npm"), QStringLiteral("--no-lock"), QStringLiteral("--no-config"),
                     QStringLiteral("--import-map=map.json"), QStringLiteral("--v8-flags=--max-old-space-size=128")};
    // An app without sites gets no network at all: "--allow-net=" with
    // nothing after it would be all of it.
    if (!net.isEmpty())
        args << QStringLiteral("--allow-net=") + net.join(QLatin1Char(','));
    args << QStringLiteral("boot.ts");
    m_process->setArguments(args);
    QProcessEnvironment env;                         // nothing of reely's own
    env.insert(QStringLiteral("HOME"), own);
    env.insert(QStringLiteral("DENO_DIR"), own + QStringLiteral("/deno"));
    env.insert(QStringLiteral("DENO_NO_UPDATE_CHECK"), QStringLiteral("1"));
    env.insert(QStringLiteral("NO_COLOR"), QStringLiteral("1"));
    m_process->setProcessEnvironment(env);
    const std::vector<QByteArray> read{"/usr", "/lib", "/lib64", "/etc", "/sys", "/proc/self", "/proc/sys", "/proc/meminfo", "/proc/cpuinfo",
                                       "/proc/stat", "/run/systemd/resolve", "/run/NetworkManager", "/run/resolvconf",
                                       QFile::encodeName(QFileInfo(program).canonicalFilePath())};
    m_process->setChildProcessModifier([read, ownName = QFile::encodeName(own)] { lockFiles(read, ownName); });
    m_process->setUnixProcessParameters(QProcess::UnixProcessFlag::CloseFileDescriptors);

    m_rest.clear();
    m_logged = 0;
    connect(m_process, &QProcess::readyReadStandardOutput, this, &AppRunner::read);
    connect(m_process, &QProcess::readyReadStandardError, this, [this] {
        const QByteArray text = m_process->readAllStandardError();
        if (m_logged < kMaxLog)
            for (const QByteArray &line : text.left(kMaxLog).split('\n'))
                if (!line.trimmed().isEmpty())
                    qInfo("reely: app %s: %s", qPrintable(m_id), line.left(300).constData());
        m_logged += text.size();
    });
    connect(m_process, &QProcess::finished, this, [this](int code) { ended(QStringLiteral("it stopped (%1)").arg(code)); });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            ended(QStringLiteral("it couldn't be started"));
    });
    m_process->start();
    m_watch.start();
    return true;
}

int AppRunner::ask(const QString &what, const QString &of, Reply reply, Part part, int count)
{
    const int id = ++m_last;
    m_asked.insert(id, {std::move(reply), std::move(part), m_clock.elapsed()});
    if (!start()) {
        QTimer::singleShot(0, this, [this, id] {
            if (const Asked a = m_asked.take(id); a.reply)
                a.reply({}, {});
        });
        return id;
    }
    m_idle.start();
    QJsonObject q{{"id", id}, {"ask", what}};
    if (!of.isNull())
        q.insert(QStringLiteral("of"), of);
    if (count > 0)
        q.insert(QStringLiteral("count"), count);
    m_process->write(QJsonDocument(q).toJson(QJsonDocument::Compact) + '\n');
    return id;
}

void AppRunner::cancel(int id) { m_asked.remove(id); }

void AppRunner::read()
{
    m_rest += m_process->readAllStandardOutput();
    if (m_rest.size() > kMaxLine) {
        ended(QStringLiteral("it said far too much"));
        return;
    }
    while (true) {
        const qsizetype end = m_rest.indexOf('\n');
        if (end < 0)
            return;
        const QByteArray line = m_rest.left(end);
        m_rest.remove(0, end + 1);
        const qsizetype mark = line.indexOf("\x1ereely ");
        if (mark < 0)
            continue;
        const QJsonObject o = QJsonDocument::fromJson(line.mid(mark + 7)).object();
        if (const QJsonValue can = o.value(QStringLiteral("can")); can.isArray()) {
            m_can = can.toVariant().toStringList();
            continue;
        }
        if (o.contains(QStringLiteral("want"))) {
            help(o);
            if (!m_process)
                return;
            continue;
        }
        if (o.contains(QStringLiteral("part"))) {
            const auto it = m_asked.find(o.value(QStringLiteral("id")).toInt());
            if (it == m_asked.end())
                continue;
            it->at = m_clock.elapsed();
            const QPointer<AppRunner> alive(this);
            if (const Part part = it->part)
                part(o.value(QStringLiteral("part")));
            if (!alive || !m_process)
                return;
            continue;
        }
        const Asked a = m_asked.take(o.value(QStringLiteral("id")).toInt());
        if (!a.reply)
            continue;
        m_idle.start();
        const QPointer<AppRunner> alive(this);
        if (o.contains(QStringLiteral("answer")))
            a.reply(o.value(QStringLiteral("answer")), {});
        else
            a.reply({}, o.value(QStringLiteral("error")).toString().simplified().left(200));
        if (!alive || !m_process)
            return;
    }
}

void AppRunner::help(const QJsonObject &wish)
{
    const QPointer<QProcess> asker(m_process);      // a new run doesn't get the old one's answers
    const QJsonValue number = wish.value(QStringLiteral("want"));
    const auto tell = [asker, number](const QJsonValue &answer, const QString &error) {
        QJsonObject o{{"got", number}};
        if (error.isEmpty())
            o.insert(QStringLiteral("answer"), answer);
        else
            o.insert(QStringLiteral("error"), error);
        if (asker)
            asker->write(QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n');
    };
    if (!m_helper || m_helping >= kMaxWishes) {
        tell({}, m_helper ? QStringLiteral("too many questions at once")
                          : QStringLiteral("this app can't use YouTube: \"youtube.com\" isn't in its sites"));
        return;
    }
    ++m_helping;
    m_helper(wish, [self = QPointer<AppRunner>(this), asker, tell](const QJsonValue &answer, const QString &error) {
        if (!self || !asker || self->m_process != asker)
            return;
        --self->m_helping;
        for (Asked &a : self->m_asked)       // the clock starts again
            a.at = self->m_clock.elapsed();
        self->m_idle.start();
        tell(answer, error);
    });
}

void AppRunner::setBlocked(bool blocked)
{
    m_blocked = blocked;
    if (blocked)
        stop();
}

void AppRunner::forget()
{
    stop();
    QDir(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/reely/apps/") + m_id).removeRecursively();
}

void AppRunner::ended(const QString &why)
{
    if (!m_asked.isEmpty())
        qWarning("reely: app %s: %s", qPrintable(m_id), qPrintable(why));
    stop();
}

void AppRunner::stop()
{
    m_idle.stop();
    m_watch.stop();
    m_helping = 0;
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        // Its own end is waited for by Qt, not by the screens.
        connect(m_process, &QProcess::finished, m_process, &QObject::deleteLater);
        if (m_process->state() == QProcess::NotRunning)
            m_process->deleteLater();
        m_process->setParent(nullptr);
        m_process = nullptr;
    }
    const QHash<int, Asked> asked = std::exchange(m_asked, {});
    for (const Asked &a : asked)
        a.reply({}, {});
}
