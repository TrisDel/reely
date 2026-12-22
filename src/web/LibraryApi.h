#pragma once

#include <QJsonObject>
#include <QString>
#include <functional>

// The library, for the phone app (/api/library/...): browse, search, open
// an item, play it on the TV. Implemented by PhoneLibrary (src/library) on
// top of the backend the TV uses; the web server only needs this, so its
// tests can use a stand-in.
//
// Answers come later (the server is asked first): each call gets a Reply,
// called exactly once, with an HTTP status and the JSON body.
class LibraryApi
{
public:
    using Reply = std::function<void(int status, QJsonObject body)>;
    virtual ~LibraryApi() = default;

    // Signed in to a server (else: 409 "sign in on the TV first").
    virtual bool available() const = 0;

    // {rows: [{title, kind: "landscape" | "poster" | "libraries", items: [...]}], server}
    virtual void home(Reply reply) = 0;
    // A library's (or a collection's) items: {items: [...]}
    virtual void items(const QString &parentId, Reply reply) = 0;
    // One item: {item, people}, and for a series also {seasons, seasonIndex,
    // episodes (of that season), nextUp}. season -1: the season to watch next.
    virtual void item(const QString &id, int season, Reply reply) = 0;
    // {movies, shows, episodes}
    virtual void search(const QString &text, Reply reply) = 0;

    // The server's address for a picture key that was handed out in an item
    // ("" when unknown: only pictures already listed are fetched).
    virtual QString imageUrl(const QString &key) const = 0;

    // Play on the TV (an item listed before); false when unknown.
    virtual bool play(const QString &id, bool fromStart) = 0;
    virtual bool setPlayed(const QString &id, bool played) = 0;
    virtual bool setFavorite(const QString &id, bool favorite) = 0;
};
