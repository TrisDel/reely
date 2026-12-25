#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <functional>

// What one app found: a row on the search page.
class FoundRow : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by Finder")
    Q_PROPERTY(QString key MEMBER key CONSTANT)
    Q_PROPERTY(QString name MEMBER name CONSTANT)
    Q_PROPERTY(bool slow MEMBER slow CONSTANT)          // asks the internet: say that it's looking
    Q_PROPERTY(bool hasAll MEMBER hasAll CONSTANT)      // the app has a search page of its own
    Q_PROPERTY(QVariantList items MEMBER items NOTIFY changed)
    Q_PROPERTY(QString summary MEMBER summary NOTIFY changed)   // "2 albums · 6 songs"
    Q_PROPERTY(QString error MEMBER error NOTIFY changed)
    Q_PROPERTY(bool searching MEMBER searching NOTIFY changed)

public:
    using QObject::QObject;
    QString key, name;
    bool slow = false, hasAll = true;
    QVariantList items;
    QString summary, error;
    bool searching = false;

signals:
    void changed();
};

// Searching every app at once, QML singleton `Finder`: for the home screen's
// Search on the TV (search, rows), and for the phone app (ask), which
// looks by itself, without anything moving on the TV.
//
// Each app is a Source (FinderSources.cpp). What it finds are maps:
//   kind   "item" (film, show, episode), "highlight", "game", "video",
//          "artist", "album" or "track"
//   title, sub, art (a picture's address, or empty)
//   shape  "poster", "wide" or "square"
//   data   the thing itself, as its app's own pages have it
class Finder : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged)       // FoundRow, in the tiles' order
    Q_PROPERTY(QString searchText READ searchText NOTIFY searchChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchChanged)
    Q_PROPERTY(int found READ found NOTIFY searchChanged)
    // As on the other search pages: up and typing (the phone offers its
    // keyboard), up.
    Q_PROPERTY(bool searchActive MEMBER m_searchActive NOTIFY searchActiveChanged)
    Q_PROPERTY(bool searchOpen MEMBER m_searchOpen NOTIFY searchActiveChanged)

public:
    struct Found { QVariantList items; QString summary, error; };
    using Reply = std::function<void(const Found &)>;
    using Cancel = std::function<void()>;
    struct Source {
        QString key, name;
        bool slow = false, hasAll = true;
        std::function<bool()> ready;                       // set up, signed in, switched on
        std::function<Cancel(const QString &text, Reply)> find;   // answers once, now or later
    };

    explicit Finder(QObject *parent = nullptr);
    ~Finder() override;
    void addSource(Source source);

    QVariantList rows() const;
    QString searchText() const { return m_text; }
    bool searching() const;
    int found() const;

    // The TV's search: a moment after the last letter (the slow ones wait
    // longer, and want two letters). now(): don't wait any more.
    Q_INVOKABLE void search(const QString &text);
    Q_INVOKABLE void now();

    // For the phone. apps: [{key, name, slow, hasAll}]; ask: what one app
    // finds, as {items: [{id, title, sub, shape, pic}], summary} or {error};
    // a newer question to the same app ends the older one.
    QJsonObject apps() const;
    bool ask(const QString &app, const QString &text, std::function<void(QJsonObject)> reply);
    QString pictureUrl(const QString &key) const { return m_pictures.value(key); }
    bool openOnTv(const QString &id);
    bool openAll(const QString &app, const QString &text);

    // Every word of `text` is somewhere in the title: capitals, accents and
    // (over the whole text) spaces don't matter.
    static bool matches(const QString &title, const QString &text);
    // The best first: titles that start with it, then a word that does.
    static void sort(QVariantList &items, const QString &text);

signals:
    void rowsChanged();
    void searchChanged();
    void searchActiveChanged();
    void searchSubmitted();              // the search key on the phone's keyboard
    void openRequested(const QVariantMap &item);
    void allRequested(const QString &app, const QString &text);

private:
    struct App {
        Source source;
        FoundRow *row = nullptr;
        QTimer *wait = nullptr;
        Cancel cancel;
        int gen = 0;
        // The phone's question that's still out.
        Cancel askCancel;
        std::function<void(QJsonObject)> askReply;
        int askGen = 0;
    };
    App *app(const QString &key) const;
    void look(App *a);
    void clear(App *a);
    static bool wants(const App &a, const QString &text);

    QList<App *> m_apps;
    QString m_text;
    bool m_searchActive = false, m_searchOpen = false;
    QHash<QString, QVariantMap> m_known;      // handed to a phone: id → item
    QHash<QString, QString> m_pictures;       // key → address
};
