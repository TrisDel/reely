#include "AppStore.h"

#include "OutsideApp.h"
#include "videos/VideoHub.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QVersionNumber>
#include <algorithm>
#include <memory>

namespace {

constexpr int kEveryHours = 24;
constexpr int kAgainMinutes = 30;            // after it didn't work
constexpr qint64 kMaxList = 2 * 1024 * 1024;
constexpr auto kNames = {"app.json", "main.ts", "icon.png"};

QString base()
{
    const QString set = QString::fromUtf8(qgetenv("REEL_STORE"));      // tests
    return set.isEmpty() ? QStringLiteral("https://raw.githubusercontent.com/TrisDel/reely-apps/gh-pages/") : set;
}
bool matches(const char *pattern, const QString &text)
{
    return QRegularExpression(QRegularExpression::anchoredPattern(QLatin1String(pattern))).match(text).hasMatch();
}
QString sha(const QByteArray &b) { return QString::fromLatin1(QCryptographicHash::hash(b, QCryptographicHash::Sha256).toHex()); }
bool put(const QString &path, const QByteArray &what)
{
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(what) == what.size() && f.commit();
}
QByteArray contents(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

} // namespace

AppStore::AppStore(QObject *parent)
    : QObject(parent)
{
    m_net.setTransferTimeout(30000);
    m_daily.setInterval(60 * 60 * 1000);     // refresh() knows whether it's time
    connect(&m_daily, &QTimer::timeout, this, [this] { refresh(); });
    m_daily.start();
    QSettings s;
    m_serial = s.value(QStringLiteral("store/serial")).toLongLong();
    m_checkedAt = s.value(QStringLiteral("store/checkedAt")).toDateTime();
}

QString AppStore::folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/reely/apps");
}
void AppStore::moveOut(const QString &key, const QStringList &sites, bool used, const QStringList &among)
{
    QSettings s;
    QStringList moved = s.value(QStringLiteral("store/movedOut")).toStringList();
    if (moved.contains(key))
        return;
    s.setValue(QStringLiteral("store/movedOut"), moved << key);
    if (!used || s.value(QStringLiteral("home/removed")).toStringList().contains(key))
        return;                              // it's in the store for whoever wants it
    QStringList added = s.value(QStringLiteral("videos/added")).toStringList(), order = s.value(QStringLiteral("home/order")).toStringList();
    if (!added.contains(key))
        s.setValue(QStringLiteral("videos/added"), added << key);
    // Those nobody ever moved came after the others, in this order.
    const QStringList removed = s.value(QStringLiteral("home/removed")).toStringList();
    if (among.contains(key) && !order.contains(key)) {
        for (const QString &k : among)
            if (!order.contains(k) && !removed.contains(k))
                order << k;
        s.setValue(QStringLiteral("home/order"), order);
    }
    if (!order.contains(key)) {              // nobody moved anything: it was right after TV
        if (order.isEmpty())
            order << QStringLiteral("tv");
        order.insert(order.indexOf(QStringLiteral("tv")) + 1, key);
        s.setValue(QStringLiteral("home/order"), order);
    }
    s.setValue(QStringLiteral("store/sites/") + key, sites);
    s.remove(QStringLiteral("store/checkedAt"));      // look today, whenever it looked last
}

bool AppStore::waiting() const
{
    const QStringList added = QSettings().value(QStringLiteral("videos/added")).toStringList();
    return std::any_of(added.cbegin(), added.cend(), [this](const QString &key) { return !m_here.contains(key) && !m_pulled.contains(key); });
}

QString AppStore::cache()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/reely/store");
}
bool AppStore::newer(const QString &a, const QString &b)
{
    return QVersionNumber::fromString(a) > QVersionNumber::fromString(b);
}

QVariantMap AppStore::Entry::card() const
{
    const QString icon = cache() + QLatin1Char('/') + files.value(QStringLiteral("icon.png")).toString() + QStringLiteral(".png");
    return {{"key", id}, {"name", name}, {"about", about}, {"more", more}, {"by", by}, {"version", version}, {"sites", sites},
            {"icon", QFile::exists(icon) ? QUrl::fromLocalFile(icon).toString() : QString()}};
}

const AppStore::Entry *AppStore::entry(const QString &key) const
{
    const auto it = std::find_if(m_entries.cbegin(), m_entries.cend(), [&](const Entry &e) { return e.id == key; });
    return it == m_entries.cend() ? nullptr : &*it;
}

QStringList AppStore::accepted(const QString &key) const
{
    return QSettings().value(QStringLiteral("store/sites/") + key).toStringList();
}

void AppStore::setHub(VideoHub *hub)
{
    m_hub = hub;
    // The newest of what's here: in the program, or fetched before.
    QHash<QString, OutsideApp *> found;
    const auto look = [&](const QString &path) {
        QString why;
        OutsideApp *a = OutsideApp::load(path, &why);
        if (!a) {
            qWarning("reely: app %s: %s", qPrintable(path), qPrintable(why));
            return;
        }
        OutsideApp *&best = found[a->id()];
        if (best && !newer(a->about().value(QStringLiteral("version")).toString(), best->about().value(QStringLiteral("version")).toString())) {
            delete a;
            return;
        }
        delete best;
        best = a;
    };
    for (const QString &id : QDir(QStringLiteral(":/apps")).entryList(QDir::Dirs))
        look(QStringLiteral(":/apps/") + id);
    for (const QString &id : QDir(folder()).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        for (const QString &version : QDir(folder() + QLatin1Char('/') + id).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            look(folder() + QLatin1Char('/') + id + QLatin1Char('/') + version);
    for (OutsideApp *a : std::as_const(found)) {
        const QVariantMap about = a->about();
        m_here.insert(a->id(), about.value(QStringLiteral("version")).toString());
        // From before there was a store: added is agreed.
        if (accepted(a->id()).isEmpty())
            QSettings().setValue(QStringLiteral("store/sites/") + a->id(), about.value(QStringLiteral("sites")));
        m_hub->addSource(a);
    }
    take(contents(cache() + QStringLiteral("/index.json")), false);     // as it was yesterday
    // A new reely may be able to run newer versions: look now, not tomorrow.
    const bool renewed = QSettings().value(QStringLiteral("store/reely")).toString() != QCoreApplication::applicationVersion();
    QTimer::singleShot(qEnvironmentVariableIsSet("REEL_STORE") ? 0 : waiting() ? 3000 : 60000, this, [this, renewed] { refresh(waiting() || renewed); });
}

// ---------------------------------------------------------------------------
// The list

void AppStore::get(const QString &path, qint64 most, Done done)
{
    QNetworkRequest r(QUrl(base() + path));
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    r.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    QNetworkReply *reply = m_net.get(r);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply, most](qint64 now, qint64) { if (now > most) reply->abort(); });
    connect(reply, &QNetworkReply::finished, this, [reply, most, done] {
        reply->deleteLater();
        const QByteArray body = reply->readAll();
        if (reply->error() != QNetworkReply::NoError || body.size() > most)
            done({}, reply->error() != QNetworkReply::NoError ? reply->errorString() : QStringLiteral("too big"));
        else
            done(body, {});
    });
}

void AppStore::refresh(bool force)
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (m_checking || !m_hub)
        return;
    if (!force && ((m_checkedAt.isValid() && m_checkedAt <= now && m_checkedAt.secsTo(now) < kEveryHours * 3600 && !m_entries.isEmpty())
                   || (m_triedAt.isValid() && m_triedAt.secsTo(now) < kAgainMinutes * 60)))
        return;
    m_checking = true;
    m_triedAt = now;
    emit changed();
    get(QStringLiteral("index.json"), kMaxList, [this](const QByteArray &list, const QString &error) {
        if (!error.isEmpty())
            return done(error);
        get(QStringLiteral("index.json.sig"), 1024, [this, list](const QByteArray &signature, const QString &e) {
            if (!e.isEmpty())
                return done(e);
            verify(list, signature, [this, list](bool good) {
                if (!good)               // or the two were just being replaced: the next time
                    return done(QStringLiteral("the signature doesn't fit"));
                if (!take(list, true))
                    return done(QStringLiteral("the list can't be used"));
                QDir().mkpath(cache());
                put(cache() + QStringLiteral("/index.json"), list);
                m_checkedAt = QDateTime::currentDateTimeUtc();
                QSettings s;
                s.setValue(QStringLiteral("store/serial"), m_serial);
                s.setValue(QStringLiteral("store/checkedAt"), m_checkedAt);
                s.setValue(QStringLiteral("store/reely"), QCoreApplication::applicationVersion());
                done({});
                settle();
            });
        });
    });
}

void AppStore::done(const QString &problem)
{
    m_checking = false;
    if (!problem.isEmpty())
        qWarning("reely: store: %s", qPrintable(problem));
    m_problem = problem.isEmpty() ? QString() : tr("The store can't be reached right now. The apps you have keep working.");
    if (!problem.isEmpty() && waiting())     // no network yet, right after starting
        QTimer::singleShot(60000, this, [this] { refresh(true); });
    emit changed();
}

// openssl does the arithmetic; the key comes with reely.
void AppStore::verify(const QByteArray &list, const QByteArray &signature, std::function<void(bool)> done)
{
    auto dir = std::make_shared<QTemporaryDir>();
    const QByteArray set = qgetenv("REEL_STORE_KEY");      // tests
    const QByteArray key = contents(set.isEmpty() ? QStringLiteral(":/data/store-key.pub") : QString::fromUtf8(set));
    if (signature.size() != 64 || key.isEmpty() || !dir->isValid() || !put(dir->filePath(QStringLiteral("list")), list)
        || !put(dir->filePath(QStringLiteral("sig")), signature) || !put(dir->filePath(QStringLiteral("key")), key)) {
        done(false);
        return;
    }
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [p, dir, done](int code, QProcess::ExitStatus status) {
        p->deleteLater();
        done(status == QProcess::NormalExit && code == 0);
    });
    connect(p, &QProcess::errorOccurred, this, [p, done](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        qWarning("reely: store: there's no openssl to check the list with");
        p->deleteLater();
        done(false);
    });
    p->start(QStringLiteral("openssl"), {QStringLiteral("pkeyutl"), QStringLiteral("-verify"), QStringLiteral("-rawin"), QStringLiteral("-pubin"),
                                         QStringLiteral("-inkey"), dir->filePath(QStringLiteral("key")), QStringLiteral("-in"), dir->filePath(QStringLiteral("list")),
                                         QStringLiteral("-sigfile"), dir->filePath(QStringLiteral("sig"))});
}

bool AppStore::take(const QByteArray &list, bool fresh)
{
    const QJsonObject o = QJsonDocument::fromJson(list).object();
    const qint64 serial = o.value(QStringLiteral("serial")).toInteger();
    if (o.value(QStringLiteral("format")).toInt() != 1 || serial <= 0 || (fresh && serial < m_serial))
        return false;                        // an old list may still have an app that was taken back
    QList<Entry> entries;
    for (const QJsonValue &v : o.value(QStringLiteral("apps")).toArray()) {
        const auto text = [&](const char *key) { return v[QLatin1String(key)].toString().simplified().left(300); };
        Entry e{text("id"), text("name").left(24), text("version"), text("about").left(60), text("more"), text("by").left(60), text("path"),
                v[QStringLiteral("sites")].toVariant().toStringList(), v[QStringLiteral("files")].toObject().toVariantMap()};
        if (const int kit = v[QStringLiteral("reely")].toInt(); kit < 1 || kit > OutsideApp::kKit)
            continue;                        // made for a newer reely
        bool good = matches("[a-z][a-z0-9-]{1,30}", e.id) && !e.name.isEmpty() && matches("\\d{1,4}\\.\\d{1,4}\\.\\d{1,4}", e.version)
            && e.path == QStringLiteral("apps/%1/%2").arg(e.id, e.version) && e.sites.size() <= 10
            && std::all_of(e.sites.cbegin(), e.sites.cend(), OutsideApp::siteOk);
        for (const char *name : kNames)
            good = good && matches("[0-9a-f]{64}", e.files.value(QLatin1String(name)).toString());
        if (good && entries.size() < 500)
            entries << e;
        else
            qWarning("reely: store: %s in the list can't be used", qPrintable(e.id));
    }
    QHash<QString, QString> pulled;
    for (const QJsonValue &v : o.value(QStringLiteral("pulled")).toArray())
        pulled.insert(v[QStringLiteral("id")].toString(), v[QStringLiteral("why")].toString().simplified().left(300));
    m_entries = entries;
    m_pulled = pulled;
    m_serial = std::max(m_serial, serial);
    for (auto it = m_here.cbegin(); it != m_here.cend(); ++it)
        m_hub->setPulled(it.key(), m_pulled.contains(it.key()));
    emit changed();
    return true;
}

// ---------------------------------------------------------------------------
// After reading it

void AppStore::settle()
{
    const QStringList on = QSettings().value(QStringLiteral("videos/added")).toStringList();
    for (const Entry &e : std::as_const(m_entries)) {
        const QStringList yes = accepted(e.id);
        // Agreed to once, also to no sites at all (a game without the internet).
        const bool agreed = QSettings().contains(QStringLiteral("store/sites/") + e.id) && std::all_of(e.sites.cbegin(), e.sites.cend(), [&](const QString &s) { return yes.contains(s); });
        // A new version of what's here, or an app that was added on this
        // box before (a backup put back): in it comes.
        if (agreed && (m_here.contains(e.id) ? newer(e.version, m_here.value(e.id)) : on.contains(e.id)))
            fetch(e, [this, id = e.id](const QString &error) {
                if (error.isEmpty())
                    return;
                qWarning("reely: store: %s: %s", qPrintable(id), qPrintable(error));
                if (!m_here.contains(id))
                    QTimer::singleShot(5 * 60000, this, [this] { settle(); });
            });
    }
}

void AppStore::fetch(const Entry &e, std::function<void(const QString &)> done)
{
    if (m_fetching.contains(e.id))
        return done(QStringLiteral("it's being fetched already"));
    m_fetching << e.id;
    struct Job { QHash<QString, QByteArray> files; int left = 0; QString error; };
    auto job = std::make_shared<Job>();
    job->left = int(kNames.size());
    for (const char *n : kNames) {
        const QString name = QLatin1String(n);
        get(e.path + QLatin1Char('/') + name, 1024 * 1024, [this, e, name, job, done](const QByteArray &body, const QString &error) {
            if (!error.isEmpty())
                job->error = error;
            else if (sha(body) != e.files.value(name).toString())
                job->error = name + QStringLiteral(" isn't what the store approved");
            job->files.insert(name, body);
            if (--job->left > 0)
                return;
            m_fetching.removeAll(e.id);
            if (!job->error.isEmpty())
                return done(job->error);
            const QString mine = folder() + QLatin1Char('/') + e.id, now = mine + QLatin1Char('/') + e.version;
            bool good = QDir().mkpath(now);
            for (auto it = job->files.cbegin(); it != job->files.cend(); ++it)
                good = good && put(now + QLatin1Char('/') + it.key(), it.value());
            QString why = QStringLiteral("couldn't save it");
            OutsideApp *a = good ? OutsideApp::load(now, &why) : nullptr;
            const QVariantMap about = a ? a->about() : QVariantMap();
            if (a && (a->id() != e.id || about.value(QStringLiteral("version")) != e.version || about.value(QStringLiteral("sites")).toStringList() != e.sites)) {
                why = QStringLiteral("app.json says something else than the list");
                delete a;
                a = nullptr;
            }
            if (!a) {
                QDir(now).removeRecursively();
                return done(why);
            }
            for (const QString &old : QDir(mine).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                if (old != e.version)
                    QDir(mine + QLatin1Char('/') + old).removeRecursively();
            m_here.insert(e.id, e.version);
            m_hub->addSource(a);             // in the place of the old one, if there is one
            m_hub->setPulled(e.id, m_pulled.contains(e.id));
            qInfo("reely: store: %s %s", qPrintable(e.id), qPrintable(e.version));
            emit arrived(e.id);
            emit changed();
            done({});
        });
    }
}

// ---------------------------------------------------------------------------
// What the owner does

QVariantList AppStore::offers() const
{
    QVariantList out;
    for (const Entry &e : m_entries)
        if (!m_here.contains(e.id) && !m_pulled.contains(e.id)) {
            QVariantMap c = e.card();
            c.insert(QStringLiteral("store"), true);
            out << c;
        }
    return out;
}

// Its picture, once its card is on the screen: with many apps in the store,
// only those somebody looks at are fetched. Checked against the signed list.
void AppStore::wantIcon(const QString &id)
{
    const auto e = std::find_if(m_entries.cbegin(), m_entries.cend(), [&](const Entry &x) { return x.id == id; });
    if (e == m_entries.cend() || m_iconsAsked.contains(id) || !e->card().value(QStringLiteral("icon")).toString().isEmpty())
        return;
    m_iconsAsked << id;
    const QString want = e->files.value(QStringLiteral("icon.png")).toString();
    get(e->path + QStringLiteral("/icon.png"), 1024 * 1024, [this, id, want](const QByteArray &png, const QString &) {
        QDir().mkpath(cache());
        if (sha(png) == want && put(cache() + QLatin1Char('/') + want + QStringLiteral(".png"), png))
            emit changed();
        else
            QTimer::singleShot(60000, this, [this, id] { m_iconsAsked.remove(id); });    // another try later
    });
}

QVariantMap AppStore::note(const QString &key) const
{
    QVariantMap out;
    if (m_adding.contains(key))
        out.insert(QStringLiteral("adding"), true);
    if (!m_here.contains(key))
        return out;
    if (m_pulled.contains(key)) {
        out.insert(QStringLiteral("pulled"), m_pulled.value(key));
        return out;
    }
    if (const Entry *e = entry(key); e && newer(e->version, m_here.value(key))) {
        const QStringList yes = accepted(key);
        QStringList more;
        for (const QString &s : e->sites)
            if (!yes.contains(s))
                more << s;
        if (!more.isEmpty())
            out.insert(QStringLiteral("update"), QVariantMap{{"version", e->version}, {"sites", more}});
    }
    return out;
}

bool AppStore::add(const QString &key)
{
    const Entry *e = entry(key);
    const bool here = m_here.contains(key);
    if (m_adding.contains(key))
        return true;
    if (m_pulled.contains(key) || (!e && !here))
        return false;
    const auto finish = [this, key] {
        const QVariantMap about = m_hub->about(key);
        QSettings().setValue(QStringLiteral("store/sites/") + key, about.value(QStringLiteral("sites")));
        m_adding.removeAll(key);
        emit added(key, about.value(QStringLiteral("name")).toString());
        emit changed();
    };
    if (!e || (here && !newer(e->version, m_here.value(key)))) {
        finish();
        return true;
    }
    m_adding << key;
    emit changed();
    fetch(*e, [this, key, here, finish, name = e->name](const QString &error) {
        if (error.isEmpty() || here)         // the one that's here will do
            return finish();
        qWarning("reely: store: %s: %s", qPrintable(key), qPrintable(error));
        m_adding.removeAll(key);
        emit changed();
        emit failed(key, tr("%1 couldn't be downloaded. Try again in a minute.").arg(name));
    });
    return true;
}

bool AppStore::allow(const QString &key)
{
    const Entry *e = entry(key);
    if (!e || !note(key).contains(QStringLiteral("update")))
        return false;
    QSettings().setValue(QStringLiteral("store/sites/") + key, e->sites);
    m_adding << key;
    emit changed();
    fetch(*e, [this, key, name = e->name](const QString &error) {
        m_adding.removeAll(key);
        emit changed();
        if (!error.isEmpty())                // agreed all the same: it comes with the next look
            emit failed(key, tr("The update for %1 couldn't be downloaded. reely tries again later.").arg(name));
    });
    return true;
}

void AppStore::forget(const QString &key)
{
    if (!m_here.contains(key))
        return;
    QDir(folder() + QLatin1Char('/') + key).removeRecursively();
    QSettings().remove(QStringLiteral("store/sites/") + key);
    m_here.remove(key);
    if (OutsideApp *a = OutsideApp::load(QStringLiteral(":/apps/") + key)) {      // that one stays, in the program
        m_here.insert(key, a->about().value(QStringLiteral("version")).toString());
        QSettings().setValue(QStringLiteral("store/sites/") + key, a->about().value(QStringLiteral("sites")));
        m_hub->addSource(a);
        m_hub->setPulled(key, m_pulled.contains(key));
    } else {
        m_hub->removeSource(key);
    }
    emit changed();
}
