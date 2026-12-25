#include "Finder.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>
#include <utility>

namespace {

constexpr int kPause = 300, kSlowPause = 900;   // ms after the last letter
constexpr int kForPhone = 12;                   // of each app
constexpr int kMaxKnown = 4000;

// Small letters, without accents: "Amélie" is found by "amelie".
QString plain(const QString &text)
{
    QString out;
    const QString apart = text.normalized(QString::NormalizationForm_KD);
    for (const QChar c : apart)
        if (c.category() != QChar::Mark_NonSpacing)
            out += c.isLetterOrNumber() ? c.toCaseFolded() : QLatin1Char(' ');
    return out.simplified();
}

QString hash(const QByteArray &of)
{
    return QString::fromLatin1(QCryptographicHash::hash(of, QCryptographicHash::Sha1).toHex().left(24));
}

} // namespace

Finder::Finder(QObject *parent)
    : QObject(parent)
{
}

Finder::~Finder()
{
    qDeleteAll(m_apps);
}

bool Finder::matches(const QString &title, const QString &text)
{
    const QString in = plain(title), all = plain(text);
    if (all.isEmpty())
        return false;
    if (QString(in).remove(QLatin1Char(' ')).contains(QString(all).remove(QLatin1Char(' '))))
        return true;
    const QStringList words = all.split(QLatin1Char(' '));
    return std::all_of(words.cbegin(), words.cend(), [&in](const QString &w) { return in.contains(w); });
}

void Finder::sort(QVariantList &items, const QString &text)
{
    const QString what = plain(text);
    const auto rank = [&what](const QVariant &v) {
        const QString title = plain(v.toMap().value(QStringLiteral("title")).toString());
        return title.startsWith(what) ? 0 : (QLatin1Char(' ') + title).contains(QLatin1Char(' ') + what) ? 1 : 2;
    };
    std::stable_sort(items.begin(), items.end(), [&rank](const QVariant &a, const QVariant &b) { return rank(a) < rank(b); });
}

void Finder::addSource(Source source)
{
    auto *a = new App;
    a->row = new FoundRow(this);
    a->row->key = source.key;
    a->row->name = source.name;
    a->row->slow = source.slow;
    a->row->hasAll = source.hasAll;
    a->wait = new QTimer(this);
    a->wait->setSingleShot(true);
    a->wait->setInterval(source.slow ? kSlowPause : kPause);
    a->source = std::move(source);
    connect(a->wait, &QTimer::timeout, this, [this, a] { look(a); });
    m_apps.append(a);
    emit rowsChanged();
}

Finder::App *Finder::app(const QString &key) const
{
    for (App *a : m_apps)
        if (a->source.key == key)
            return a;
    return nullptr;
}

QVariantList Finder::rows() const
{
    QVariantList out;
    for (const App *a : m_apps)
        out.append(QVariant::fromValue(a->row));
    return out;
}

bool Finder::searching() const
{
    return std::any_of(m_apps.cbegin(), m_apps.cend(), [](const App *a) { return a->row->searching; });
}

int Finder::found() const
{
    int n = 0;
    for (const App *a : m_apps)
        n += int(a->row->items.size());
    return n;
}

bool Finder::wants(const App &a, const QString &text)
{
    return text.trimmed().size() >= (a.source.slow ? 2 : 1) && a.source.ready();
}

// ---------------------------------------------------------------------------
// The TV

void Finder::clear(App *a)
{
    ++a->gen;                       // an answer still on its way is ignored
    a->wait->stop();
    if (const Cancel cancel = std::exchange(a->cancel, {}))
        cancel();
}

void Finder::search(const QString &text)
{
    if (text == m_text)
        return;
    const bool same = text.trimmed() == m_text.trimmed();
    m_text = text;
    for (App *a : std::as_const(m_apps)) {
        if (same)
            break;                  // only a space: the same question
        clear(a);
        FoundRow *row = a->row;
        row->error.clear();
        // What was there stays until the new answer comes: no flicker.
        row->searching = wants(*a, text);
        if (row->searching) {
            a->wait->start();
        } else {
            row->items.clear();
            row->summary.clear();
        }
        emit row->changed();
    }
    emit searchChanged();
}

void Finder::now()
{
    for (App *a : std::as_const(m_apps))
        if (a->wait->isActive()) {
            a->wait->stop();
            look(a);
        }
}

void Finder::look(App *a)
{
    const int gen = ++a->gen;
    const Cancel cancel = a->source.find(m_text.trimmed(), [this, a, gen](const Found &found) {
        if (gen != a->gen)
            return;
        a->cancel = {};
        FoundRow *row = a->row;
        row->searching = false;
        row->items = found.items;
        row->summary = found.summary;
        row->error = found.error;
        emit row->changed();
        emit searchChanged();
    });
    if (gen == a->gen && a->row->searching)     // not answered on the spot
        a->cancel = cancel;
}

// ---------------------------------------------------------------------------
// The phone

QJsonObject Finder::apps() const
{
    QJsonArray out;
    for (const App *a : m_apps)
        if (a->source.ready())
            out.append(QJsonObject{{"key", a->source.key}, {"name", a->source.name},
                                   {"slow", a->source.slow}, {"hasAll", a->source.hasAll}});
    return {{"apps", out}};
}

bool Finder::ask(const QString &key, const QString &text, std::function<void(QJsonObject)> reply)
{
    App *a = app(key);
    if (!a)
        return false;
    ++a->askGen;
    if (const Cancel cancel = std::exchange(a->askCancel, {}))
        cancel();
    if (const auto old = std::exchange(a->askReply, {}))
        old({{"items", QJsonArray()}, {"summary", QString()}, {"replaced", true}});
    if (!wants(*a, text)) {
        reply({{"items", QJsonArray()}, {"summary", QString()}});
        return true;
    }
    const int gen = a->askGen;
    a->askReply = std::move(reply);
    const Cancel cancel = a->source.find(text.trimmed(), [this, a, gen](const Found &found) {
        if (gen != a->askGen || !a->askReply)
            return;
        a->askCancel = {};
        if (m_known.size() > kMaxKnown) {
            m_known.clear();
            m_pictures.clear();
        }
        QJsonArray items;
        for (const QVariant &v : found.items.mid(0, kForPhone)) {
            const QVariantMap item = v.toMap();
            const QString id = hash(a->source.key.toUtf8()
                + QJsonDocument(QJsonObject::fromVariantMap(item.value(QStringLiteral("data")).toMap())).toJson(QJsonDocument::Compact));
            m_known.insert(id, item);
            QJsonObject o{{"id", id}, {"title", item.value(QStringLiteral("title")).toString()},
                          {"sub", item.value(QStringLiteral("sub")).toString()},
                          {"shape", item.value(QStringLiteral("shape")).toString()}};
            if (const QString art = item.value(QStringLiteral("art")).toString(); !art.isEmpty()) {
                const QString pic = hash(art.toUtf8());
                m_pictures.insert(pic, art);
                o.insert(QStringLiteral("pic"), pic);
            }
            items.append(o);
        }
        QJsonObject out{{"items", items}, {"summary", found.summary}, {"more", found.items.size() > kForPhone}};
        if (!found.error.isEmpty())
            out.insert(QStringLiteral("error"), found.error);
        std::exchange(a->askReply, {})(out);
    });
    if (gen == a->askGen && a->askReply)
        a->askCancel = cancel;
    return true;
}

bool Finder::openOnTv(const QString &id)
{
    const QVariantMap item = m_known.value(id);
    if (item.isEmpty())
        return false;
    emit openRequested(item);
    return true;
}

bool Finder::openAll(const QString &key, const QString &text)
{
    const App *a = app(key);
    if (!a || !a->source.hasAll || !a->source.ready())
        return false;
    emit allRequested(key, text.trimmed());
    return true;
}
