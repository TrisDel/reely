#pragma once

#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "ItemListModel.h"

class LibraryClient;

// Everything the detail page shows for one movie or series. For a series it
// also holds the seasons, the episodes of the selected season, and the
// episode to play next. Created by Jellyfin.details(id); refreshes itself
// whenever watched state changes (after playback, mark watched, ...).
class ItemDetails : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created by Library.details()")

    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(QVariantMap item READ item NOTIFY changed)
    Q_PROPERTY(bool isSeries READ isSeries NOTIFY changed)
    Q_PROPERTY(QVariantMap nextUp READ nextUp NOTIFY nextUpChanged)
    Q_PROPERTY(ItemListModel *seasons READ seasons CONSTANT)
    Q_PROPERTY(ItemListModel *episodes READ episodes CONSTANT)
    Q_PROPERTY(ItemListModel *people READ people CONSTANT)    // cast & crew
    Q_PROPERTY(ItemListModel *similar READ similar CONSTANT)  // more like this
    Q_PROPERTY(int seasonIndex READ seasonIndex NOTIFY seasonIndexChanged)
    Q_PROPERTY(int nextUpEpisodeIndex READ nextUpEpisodeIndex NOTIFY episodesLoaded)

public:
    ItemDetails(LibraryClient *client, const QString &itemId);

    bool loading() const { return m_loading; }
    QVariantMap item() const { return m_item.toVariantMap(); }
    bool isSeries() const { return m_item.type == QLatin1String("Series"); }
    QVariantMap nextUp() const { return m_nextUp.id.isEmpty() ? QVariantMap{} : m_nextUp.toVariantMap(); }
    ItemListModel *seasons() const { return m_seasons; }
    ItemListModel *episodes() const { return m_episodes; }
    ItemListModel *people() const { return m_people; }
    ItemListModel *similar() const { return m_similar; }
    int seasonIndex() const { return m_seasonIndex; }
    int nextUpEpisodeIndex() const;

    Q_INVOKABLE void selectSeason(int index);
    Q_INVOKABLE void reload();

signals:
    void changed();
    void nextUpChanged();
    void seasonIndexChanged();
    void episodesLoaded();

private:
    void loadSeriesParts();
    void loadEpisodes();
    void pickInitialSeason();

    QPointer<LibraryClient> m_client;
    QString m_itemId;
    MediaItem m_item;
    MediaItem m_nextUp;
    ItemListModel *m_seasons;
    ItemListModel *m_episodes;
    ItemListModel *m_people;
    ItemListModel *m_similar;
    int m_seasonIndex = -1;
    bool m_loading = true;
    bool m_userPickedSeason = false;
    int m_pending = 0; // series requests in flight before choosing a season
};
