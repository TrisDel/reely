#pragma once

#include <QHash>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrlQuery>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <functional>

#include "Backend.h"
#include "DeviceProfile.h"
#include "HomeModel.h"
#include "ItemDetails.h"
#include "ItemListModel.h"
#include "PlexLink.h"

class QNetworkReply;
class QUdpSocket;


// The media servers reely is signed in to, and the one in use: its home
// rows, search, details and playback. One instance, exposed to QML as the
// singleton `Library`. What each kind of server does differently is in its
// Backend (JellyfinBackend, ...); the screens don't see which kind it is.
class LibraryClient : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Library)
    QML_SINGLETON

    Q_PROPERTY(bool loggedIn READ loggedIn NOTIFY sessionChanged)
    Q_PROPERTY(QString serverUrl READ serverUrl NOTIFY sessionChanged)
    Q_PROPERTY(QString userName READ userName NOTIFY sessionChanged)
    // The server in use, by its own name ("Jellyfin at home").
    Q_PROPERTY(QString serverName READ serverName NOTIFY serversChanged)
    // Every server signed in to on this box: [{id, name, url, userName,
    // active, state}], state "unknown" / "checking" / "online" / "offline"
    // (see checkServers).
    Q_PROPERTY(QVariantList servers READ servers NOTIFY serversChanged)
    Q_PROPERTY(QVariantList discoveredServers READ discoveredServers NOTIFY discoveredServersChanged)
    Q_PROPERTY(QString quickConnectCode READ quickConnectCode NOTIFY quickConnectChanged)
    Q_PROPERTY(HomeModel *home READ home CONSTANT)
    // Search (the TV's search page, and the phone typing for it): results
    // per kind, for searchText; recent searches, newest first.
    Q_PROPERTY(ItemListModel *searchMovies READ searchMovies CONSTANT)
    Q_PROPERTY(ItemListModel *searchShows READ searchShows CONSTANT)
    Q_PROPERTY(ItemListModel *searchEpisodes READ searchEpisodes CONSTANT)
    Q_PROPERTY(QString searchText READ searchText NOTIFY searchChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchChanged)
    // True while the search page is on screen (the phone opens its keyboard).
    Q_PROPERTY(bool searchActive READ searchActive WRITE setSearchActive NOTIFY searchActiveChanged)
    // The page is up, also when typing is done (searchSubmitted).
    Q_PROPERTY(bool searchOpen MEMBER m_searchOpen NOTIFY searchActiveChanged)
    Q_PROPERTY(QStringList recentSearches READ recentSearches NOTIFY recentSearchesChanged)
    // Audio/subtitle language settings from the user's Jellyfin profile.
    Q_PROPERTY(QVariantMap playbackPreferences READ playbackPreferences NOTIFY playbackPreferencesChanged)
    // The server in use knows favorites (Plex doesn't).
    Q_PROPERTY(bool canFavorite READ canFavorite NOTIFY sessionChanged)
    // "jellyfin" or "plex" (empty when signed out).
    Q_PROPERTY(QString serverKind READ serverKind NOTIFY sessionChanged)
    // Signing in to Plex (see PlexLink).
    Q_PROPERTY(PlexLink *plex READ plex CONSTANT)

public:
    explicit LibraryClient(QObject *parent = nullptr);

    bool loggedIn() const { return m_backend; }
    QString serverUrl() const { return m_backend ? m_backend->account().url : QString(); }
    QString userName() const { return m_backend ? m_backend->account().userName : QString(); }
    QString serverName() const;
    QVariantList servers() const;
    QVariantList discoveredServers() const { return m_discovered; }
    QString quickConnectCode() const { return m_qcCode; }
    HomeModel *home() const { return m_home; }
    ItemListModel *searchMovies() const { return m_searchMovies; }
    ItemListModel *searchShows() const { return m_searchShows; }
    ItemListModel *searchEpisodes() const { return m_searchEpisodes; }
    QString searchText() const { return m_searchText; }
    bool searching() const { return m_searchPending > 0 || m_searchTimer.isActive(); }
    bool searchActive() const { return m_searchActive; }
    void setSearchActive(bool active);
    QStringList recentSearches() const;

    // Searches the server in use for movies, shows and episodes, a moment
    // after the last change (so typing doesn't send a request per letter).
    Q_INVOKABLE void search(const QString &text);
    Q_INVOKABLE void rememberSearch(const QString &text);
    // The first results, for the phone: [{id, title, sub, kind}].
    Q_INVOKABLE QVariantList searchSummary() const;
    // Something chosen on the phone: the TV opens it (openRequested).
    // "Next episode", by voice: the one after this (an item, as in the lists).
    Q_INVOKABLE void playEpisodeAfter(const QVariantMap &episode);
    Q_INVOKABLE void requestOpen(const QString &itemId) { emit openRequested(itemId); }
    QVariantMap playbackPreferences() const { return m_playbackPrefs; }
    bool canFavorite() const { return m_backend && m_backend->canFavorite(); }
    QString serverKind() const { return m_backend ? m_backend->account().kind : QString(); }

    // For the backends.
    QNetworkAccessManager *nam() { return &m_nam; }
    QString deviceId() const { return m_deviceId; }
    QString deviceName() const { return m_deviceName; }
    const HardwareCaps &hardwareCaps() const { return m_caps; }
    const PlaybackSettings &playbackSettings() const { return m_playback; }
    Backend *backend() const { return m_backend; }
    // Another one for the server in use, with a playback session of its own
    // (watching on a phone while the TV plays something else). The caller's.
    Backend *separateBackend();
    // Any signed-in server's (the music player may use another one).
    Backend *backendFor(const QString &accountId) const { return m_backends.value(accountId); }
    QString activeId() const { return m_activeId; }
    // Fills a list from a backend source (loading, then the items).
    void fillModel(ItemListModel *model, const HomeRowSource &source, std::function<void()> done = {});
    // A 401 from a server: signed out there.
    void sessionExpired(const QString &accountId);
    // A server answered at another of its addresses: use that from now on.
    void updateAccountUrl(const QString &accountId, const QString &url);
    // Plex servers chosen after signing in; the first is used from now on.
    void addAccounts(const QList<Account> &accounts);
    PlexLink *plex() const { return m_plex; }
    // plex.tv (REEL_PLEX_TV in tests).
    static QString plexTvUrl();

    // --- Login -----------------------------------------------------------
    Q_INVOKABLE void discoverServers();                  // UDP broadcast, port 7359
    Q_INVOKABLE void startQuickConnect(const QString &server);
    Q_INVOKABLE void cancelQuickConnect();
    Q_INVOKABLE void login(const QString &server, const QString &user, const QString &password);
    // Signs out of the server in use and forgets it; the next one in the
    // list (if any) is used from then on.
    Q_INVOKABLE void logout();

    // --- More than one server --------------------------------------------
    // login() / Quick Connect add a server to the list and switch to it.
    // addServer() signs in to one without leaving the one in use (the phone
    // remote's settings); answers with addServerFinished.
    Q_INVOKABLE void addServer(const QString &server, const QString &user, const QString &password);
    Q_INVOKABLE void switchServer(const QString &id);
    Q_INVOKABLE void removeServer(const QString &id);
    // Asks each server whether it's there right now (a few seconds at most);
    // the answers update `servers`.
    Q_INVOKABLE void checkServers();
    Q_INVOKABLE void readPlayback();                     // reely.conf's [audio]: what may be sent as it is

    // --- Browsing --------------------------------------------------------
    // Builds the home rows the first time; afterwards refreshes them in place.
    Q_INVOKABLE void loadHome();
    Q_INVOKABLE ItemListModel *libraryItems(const QString &parentId);
    Q_INVOKABLE ItemDetails *details(const QString &itemId);
    // Random items with backdrops, for the screensaver.
    Q_INVOKABLE ItemListModel *screensaverItems();
    // Videos from a library or collection named "Screensaver" (empty if none).
    Q_INVOKABLE ItemListModel *screensaverVideos();
    // Movies and shows a person appears in.
    Q_INVOKABLE ItemListModel *personItems(const QString &personId);

    // --- User data -------------------------------------------------------
    Q_INVOKABLE void setPlayed(const QString &itemId, bool played);
    Q_INVOKABLE void setFavorite(const QString &itemId, bool favorite);

    // --- Playback --------------------------------------------------------
    // Asks Jellyfin how to play an item given what this box can decode
    // (direct play, or a server transcode), plus its external subtitle
    // files; then emits playbackReady. forceTranscode: retry after direct
    // play failed.
    Q_INVOKABLE void preparePlayback(const QString &itemId, bool forceTranscode = false);
    Q_INVOKABLE QString streamUrl(const QString &itemId) const; // original file, as-is
    // The same, for a screensaver clip: emits screensaverClipReady; no
    // playback session or reports (a screensaver isn't "watching").
    Q_INVOKABLE void prepareScreensaverClip(const QString &itemId);
    // Ends a server transcode (screensaver clips; playback does it itself).
    Q_INVOKABLE void stopTranscode(const QString &playSessionId);
    // HTTP header lines mpv sends with streams of the server in use.
    Q_INVOKABLE QString authHeader() const;
    Q_INVOKABLE void reportStart(const QString &itemId, double seconds);
    Q_INVOKABLE void reportProgress(const QString &itemId, double seconds, bool paused);
    Q_INVOKABLE void reportStopped(const QString &itemId, double seconds);

signals:
    // Signed in, signed out, or switched to another server.
    void sessionChanged();
    void serversChanged();
    void addServerFinished(bool ok, const QString &message);
    void discoveredServersChanged();
    void quickConnectChanged();
    void quickConnectUnavailable();
    void errorOccurred(const QString &message);
    // Watched state, progress or favorites changed on the server.
    void userDataChanged();
    void playbackPreferencesChanged();
    void searchChanged();
    void searchActiveChanged();
    void searchSubmitted();   // the search key on the phone's keyboard: on to the results
    void recentSearchesChanged();
    void openRequested(const QString &itemId);
    // The phone app's Play (PhoneLibrary): play this item on the TV now.
    void playRequested(const QVariantMap &item, bool fromStart);
    // info: {url, method ("DirectPlay"/"Transcode"), externalSubtitles: [{url, title, lang}]}
    void playbackReady(const QString &itemId, const QVariantMap &info);
    void screensaverClipReady(const QString &itemId, const QVariantMap &info);

private:
    using JsonCallback = std::function<void(const QJsonDocument &)>;

    // Jellyfin sign-in (password or Quick Connect), before there's an account.
    QNetworkReply *jellyfinSignInRequest(const QString &server, const QByteArray &verb, const QString &path,
                                         const QUrlQuery &query, const QByteArray &body);
    // A Jellyfin sign-in answered: remember the server, and use it when `use`.
    // Returns the account's id, empty when the answer had no token.
    QString applyAuthResult(const QString &server, const QJsonDocument &doc, bool use = true);
    void refreshUser();
    void pollQuickConnect();
    static QString normalizeServer(QString url);

    static QString accountId(const Account &a);
    void loadAccounts();
    void saveAccounts() const;
    int accountIndex(const QString &id) const;
    // Adds or updates an account (and its backend); returns its index.
    int storeAccount(const Account &account);
    void use(const Account &account);
    void useNone();
    void checkServer(const QString &id);

    QNetworkAccessManager m_nam;
    QUdpSocket *m_udp = nullptr;
    HomeModel *m_home = nullptr;
    void runSearch();
    void clearSearch();
    ItemListModel *m_searchMovies = nullptr;
    ItemListModel *m_searchShows = nullptr;
    ItemListModel *m_searchEpisodes = nullptr;
    QString m_searchText;
    int m_searchGen = 0;
    int m_searchPending = 0;
    bool m_searchActive = false;
    bool m_searchOpen = false;
    QTimer m_searchTimer;

    QString m_deviceId, m_deviceName;
    QList<Account> m_accounts;
    QHash<QString, Backend *> m_backends;   // account id -> its backend
    QPointer<Backend> m_backend;            // the one in use
    QString m_activeId;
    QHash<QString, QString> m_reach;   // account id -> checking/online/offline
    QVariantList m_discovered;
    QVariantMap m_playbackPrefs;
    HardwareCaps m_caps;
    PlaybackSettings m_playback;

    QTimer m_qcTimer;
    QString m_qcServer, m_qcSecret, m_qcCode;
    PlexLink *m_plex = nullptr;
    void readDiscovery();
};
