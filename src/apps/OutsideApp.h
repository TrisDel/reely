#pragma once

#include "videos/VideoSource.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>

class AppRunner;
class PeerTubeSource;
class YouTubeSource;

// An app that doesn't come from reely's own code: a folder with app.json
// (what it is), main.ts (what it does, see apps/reely.ts) and icon.png. To
// the rest of reely it's a video app like YouTube, with a first page and
// pages of its own (VideoSource::outside).
//
// Nothing it answers is taken as it is: only the fields there are, as text
// of a sane length, and addresses only of the websites it named.
class OutsideApp : public VideoSource
{
    Q_OBJECT
public:
    // The app in this folder (also in the program itself, ":/apps/..."), or
    // null, with why.
    static OutsideApp *load(const QString &folder, QString *error = nullptr);

    QString id() const override { return m_id; }
    QString name() const override { return m_name; }
    bool outside() const override { return true; }
    QVariantMap about() const override;       // {key, name, about, more, by, version, sites, icon}
    void rest() override;
    void forget() override;
    void setPulled(bool pulled) override;

    void home(PageReply reply) override;
    void page(const QString &id, PageReply reply) override;
    QObject *search(const QString &text, Reply reply) override;
    void cancel(QObject *job) override;
    bool resolve(const QVariantMap &video, bool simple, StreamReply reply) override;

    // "follow": true in app.json: it has channels, and the app knows what
    // somebody typed to follow one.
    bool follows() const override { return m_follow; }
    QObject *channel(const QString &channelId, int count, Reply reply) override;
    QString channelFromText(const QString &text) const override { return channelIdOk(text.simplified()) ? text.simplified() : QString(); }
    bool channelIdOk(const QString &channelId) const override;
    static QString memoryPath(const QString &id);        // what it remembers (memory in apps/reely.ts)
    static QString settingsPath(const QString &id);      // what people chose in its settings

    // Its settings ("reely": 8), as app.json declares them, with what was
    // chosen: [{id, label, kind: choice | switch, choices: [{value, label}], value}].
    QVariantList settings() const override;
    bool setSetting(const QString &id, const QVariant &value) override;
    QJsonObject settingValues() const;                   // {id: value}, as the app gets them

    AppRunner *runner() const { return m_runner; }

    // What apps ask of YouTube goes through this one (main.cpp).
    static void setYouTube(YouTubeSource *youtube);
    static void setPeerTube(PeerTubeSource *peertube);
    static constexpr int kKit = 12;            // what this reely offers apps: "reely" in app.json, 1 up to this

    static bool siteOk(const QString &site);  // a real domain, nothing at home
    QString address(const QJsonValue &url) const;     // of one of its sites, or ""
    QVariantMap card(const QJsonValue &v) const;      // as a video (VideoSource); empty when it can't be
    QVariantList rows(const QJsonValue &v) const;     // [{id, title, videos}]
    // A page to read ("reely": 6): [{kind: heading | text | picture | quote |
    // list | link, text, url, caption, by, items, id}]; whatever isn't one of
    // those, or is too long in all, is left out.
    QVariantList reading(const QJsonValue &v) const;
    QVariantMap chart(const QJsonValue &c) const;      // "reely": 11

    QVariantMap map(const QJsonValue &m) const;
    // A screen of its own ("reely": 9): {background, shapes: [{kind: box |
    // circle | line | text | picture, …}], after (ms until tick), say, done}.
    QVariantMap scene(const QJsonValue &v) const;
    // what: "start" (of: the card's id), "key" (of: up, down, left, right,
    // ok, menu, play, previous, next) or "tick".
    bool listens() const override;                    // "reely": 12, with voice
    void ask(const QString &words, PageReply reply) override;
    void screen(const QString &what, const QString &of, PageReply reply) override;
    // "watch" in app.json ("reely": 10): every so many minutes reely asks
    // watch(), which answers up to 5 short messages: [{id, text, sub, art}].
    int watchEvery() const override { return m_watchEvery; }
    void watch(Reply reply) override;
    QVariantList notes(const QJsonValue &v) const;

private:
    OutsideApp() = default;
    void help(const QJsonObject &wish, std::function<void(const QJsonValue &, const QString &)> reply);
    void helpYouTube(const QString &what, const QString &of, int count, std::function<void(const QJsonValue &, const QString &)> reply);
    void helpPeerTube(const QString &what, const QString &of, int count, std::function<void(const QJsonValue &, const QString &)> reply);
    void remember(const QString &key, const QJsonValue &value, std::function<void(const QJsonValue &, const QString &)> reply);
    void endSearch();
    QString silent(const QString &error) const;

    QString m_id, m_name, m_about, m_more, m_by, m_version, m_folder;
    bool m_pulled = false, m_follow = false;
    int m_watchEvery = 0;
    int m_kit = 1;                             // "reely" in its app.json
    // The search it asked YouTube for: one at a time, since each is a program
    // that keeps a small box busy.
    QPointer<QObject> m_search;
    std::function<void(const QJsonValue &, const QString &)> m_searchReply;
    int m_searchGen = 0;
    QStringList m_sites;
    QJsonArray m_settings;                               // as app.json says, checked
    AppRunner *m_runner = nullptr;
};
