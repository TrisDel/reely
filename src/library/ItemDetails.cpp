#include "ItemDetails.h"
#include "LibraryClient.h"


ItemDetails::ItemDetails(LibraryClient *client, const QString &itemId)
    : m_client(client)
    , m_itemId(itemId)
    , m_seasons(new ItemListModel(this))
    , m_episodes(new ItemListModel(this))
    , m_people(new ItemListModel(this))
    , m_similar(new ItemListModel(this))
{
    connect(client, &LibraryClient::userDataChanged, this, &ItemDetails::reload);
    reload();
}

void ItemDetails::reload()
{
    Backend *backend = m_client ? m_client->backend() : nullptr;
    if (!backend)
        return;
    QPointer<ItemDetails> self(this);
    backend->fetchItem(m_itemId, [self](const MediaItem &item, const QList<MediaItem> &people) {
        if (!self || !self->m_client)
            return;
        self->m_item = item;
        self->m_people->setItems(people);
        self->m_loading = false;
        emit self->changed();
        if (self->isSeries())
            self->loadSeriesParts();
    });
    m_client->fillModel(m_similar, backend->similarSource(m_itemId));
}

void ItemDetails::loadSeriesParts()
{
    Backend *backend = m_client ? m_client->backend() : nullptr;
    if (!backend)
        return;
    m_pending = 2;
    QPointer<ItemDetails> self(this);
    auto partDone = [self] {
        if (self && --self->m_pending == 0)
            self->pickInitialSeason();
    };
    m_client->fillModel(m_seasons, backend->seasonsSource(m_itemId), partDone);
    backend->nextUp(m_itemId, [self, partDone](const MediaItem &next) {
        if (!self)
            return;
        self->m_nextUp = next;
        emit self->nextUpChanged();
        partDone();
    });
}

void ItemDetails::pickInitialSeason()
{
    const QList<MediaItem> &seasons = m_seasons->items();
    if (seasons.isEmpty())
        return;

    int index = -1;
    // Keep the season the user is looking at across refreshes.
    if (m_userPickedSeason && m_seasonIndex >= 0 && m_seasonIndex < seasons.size())
        index = m_seasonIndex;
    // Otherwise open on the season of the episode to watch next...
    if (index < 0 && !m_nextUp.seasonId.isEmpty())
        index = m_seasons->indexOf(m_nextUp.seasonId);
    // ...or the first regular season with something unwatched. Specials
    // (season 0) are usually unwatched extras, so they never win this; a
    // finished series opens on its first regular season.
    auto isSpecials = [](const MediaItem &s) { return s.indexNumber == 0; };
    for (int i = 0; index < 0 && i < seasons.size(); ++i)
        if (!isSpecials(seasons.at(i)) && !seasons.at(i).played)
            index = i;
    for (int i = 0; index < 0 && i < seasons.size(); ++i)
        if (!isSpecials(seasons.at(i)))
            index = i;
    if (index < 0)
        index = 0; // only specials

    if (index != m_seasonIndex) {
        m_seasonIndex = index;
        emit seasonIndexChanged();
    }
    loadEpisodes();
}

void ItemDetails::selectSeason(int index)
{
    if (index < 0 || index >= m_seasons->rowCount() || index == m_seasonIndex)
        return;
    m_userPickedSeason = true;
    m_seasonIndex = index;
    emit seasonIndexChanged();
    loadEpisodes();
}

void ItemDetails::loadEpisodes()
{
    Backend *backend = m_client ? m_client->backend() : nullptr;
    if (!backend || m_seasonIndex < 0)
        return;
    QPointer<ItemDetails> self(this);
    m_client->fillModel(m_episodes, backend->episodesSource(m_itemId, m_seasons->items().at(m_seasonIndex).id),
                        [self] { if (self) emit self->episodesLoaded(); });
}

int ItemDetails::nextUpEpisodeIndex() const
{
    if (!m_nextUp.id.isEmpty()) {
        const int i = m_episodes->indexOf(m_nextUp.id);
        if (i >= 0)
            return i;
    }
    const QList<MediaItem> &eps = m_episodes->items();
    for (int i = 0; i < eps.size(); ++i)
        if (!eps.at(i).played)
            return i;
    return 0;
}
