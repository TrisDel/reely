#pragma once

#include "videos/VideoSource.h"

#include <QJsonObject>

class AppRunner;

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

    // No channels to follow.
    QObject *channel(const QString &, int, Reply reply) override { reply({}, {}); return nullptr; }
    QString channelFromText(const QString &) const override { return {}; }
    bool channelIdOk(const QString &) const override { return false; }

    AppRunner *runner() const { return m_runner; }

    static bool siteOk(const QString &site);  // a real domain, nothing at home
    QString address(const QJsonValue &url) const;     // of one of its sites, or ""
    QVariantMap card(const QJsonValue &v) const;      // as a video (VideoSource); empty when it can't be
    QVariantList rows(const QJsonValue &v) const;     // [{id, title, videos}]

private:
    OutsideApp() = default;
    QString silent(const QString &error) const;

    QString m_id, m_name, m_about, m_more, m_by, m_version, m_folder;
    bool m_pulled = false;
    QStringList m_sites;
    AppRunner *m_runner = nullptr;
};
