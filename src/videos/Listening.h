#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QSet>
#include <functional>

class QNetworkReply;

// Radio and podcasts for apps ("reely": 7). Radio stations and podcasts are
// on thousands of sites, more than an app could name in app.json, so reely
// asks the directories for them: Radio Browser (radio-browser.info, run by
// volunteers) for stations, and Apple's podcast search (itunes.apple.com) for
// podcasts, whose feeds reely then reads itself. Neither needs an account or a
// key. An app only gets the answers, and says which one to play; reely looks
// up where it is again, so an app can't make it play anything else.
//
// A station's id is Radio Browser's uuid; a podcast's is Apple's number, and
// an episode is "<podcast>/<its guid>".
class Listening : public QObject
{
    Q_OBJECT
public:
    using Reply = std::function<void(const QJsonValue &answer, const QString &error)>;
    using Found = std::function<void(const QVariantMap &sound, const QString &error)>;

    explicit Listening(QObject *parent = nullptr);
    static Listening *the();                  // the one main.cpp made, or null

    // Cards, as an app gets them: {kind: "sound", id, title, sub, art, live}.
    void radioSearch(const QString &text, int count, Reply reply);
    void radioTag(const QString &tag, int count, Reply reply);
    void radioTop(const QString &country, int count, Reply reply);   // "" for everywhere, or "NL"
    // Cards of podcasts: {kind: "album", id, title, sub, art}.
    void podcastSearch(const QString &text, int count, Reply reply);
    // A podcast: {id, title, sub, text, art, episodes: [sound cards]}.
    void podcast(const QString &id, Reply reply);

    // What to play: {url, title, sub, art, live, seconds}, from the
    // directory or the feed itself, never from the app.
    void station(const QString &id, Found found);
    void episode(const QString &id, Found found);

    // A picture reely handed out (a station's logo, a podcast's cover), which
    // an app may show although it's on none of its sites.
    bool gave(const QString &url) const { return m_given.contains(url); }

    static bool stationIdOk(const QString &id);
    static bool podcastIdOk(const QString &id);
    // Something reely may fetch or play: http(s), a real domain, nothing at home.
    static bool outsideOk(const QUrl &url);

private:
    QNetworkReply *get(const QUrl &url);
    void json(const QUrl &url, std::function<void(const QJsonDocument &, const QString &)> done);
    void stations(const QString &pathAndQuery, Reply reply);
    QJsonObject stationCard(const QJsonObject &s);
    QString picture(const QString &url);
    void feed(const QString &id, std::function<void(const QJsonObject &, const QString &)> done);
    QUrl radio(const QString &pathAndQuery) const;
    QUrl apple(const QString &pathAndQuery) const;

    QNetworkAccessManager m_net;
    QSet<QString> m_given;
    // Feeds read in the last half hour: {when, podcast, urls of the episodes}.
    struct Feed { qint64 at = 0; QJsonObject podcast = {}; QHash<QString, QVariantMap> episodes = {}; };
    QHash<QString, Feed> m_feeds;
};
