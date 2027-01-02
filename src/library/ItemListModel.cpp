#include "ItemListModel.h"

#include <algorithm>

ItemListModel::ItemListModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int ItemListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_items.size());
}

QVariant ItemListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_items.size())
        return {};
    const MediaItem &m = m_items.at(index.row());
    switch (role) {
    case ItemIdRole: return m.id;
    case TypeRole: return m.type;
    case NameRole: return m.name;
    case TitleRole: return m.title;
    case SubtitleRole: return m.subtitle;
    case OverviewRole: return m.overview;
    case PosterUrlRole: return m.posterUrl;
    case ThumbUrlRole: return m.thumbUrl;
    case BackdropUrlRole: return m.backdropUrl;
    case ProgressRole: return m.progress;
    case ResumeSecondsRole: return m.resumeSeconds;
    case PlayedRole: return m.played;
    case FavoriteRole: return m.favorite;
    case PlayableRole: return m.isPlayable();
    case IndexNumberRole: return m.indexNumber;
    case UnplayedCountRole: return m.unplayedCount;
    }
    return {};
}

QHash<int, QByteArray> ItemListModel::roleNames() const
{
    return {
        {ItemIdRole, "itemId"}, {TypeRole, "type"}, {NameRole, "name"}, {TitleRole, "title"},
        {SubtitleRole, "subtitle"}, {OverviewRole, "overview"},
        {PosterUrlRole, "posterUrl"}, {ThumbUrlRole, "thumbUrl"},
        {BackdropUrlRole, "backdropUrl"}, {ProgressRole, "progress"},
        {ResumeSecondsRole, "resumeSeconds"}, {PlayedRole, "played"},
        {FavoriteRole, "favorite"}, {PlayableRole, "playable"},
        {IndexNumberRole, "indexNumber"}, {UnplayedCountRole, "unplayedCount"},
    };
}

QVariantMap ItemListModel::get(int row) const
{
    if (row < 0 || row >= m_items.size())
        return {};
    return m_items.at(row).toVariantMap();
}

int ItemListModel::indexOfSeries(const QString &seriesId, const QString &notId) const
{
    if (seriesId.isEmpty())
        return -1;
    for (int i = 0; i < m_items.size(); ++i)
        if (m_items.at(i).seriesId == seriesId && m_items.at(i).id != notId)
            return i;
    return -1;
}

int ItemListModel::indexOf(const QString &itemId) const
{
    for (int i = 0; i < m_items.size(); ++i)
        if (m_items.at(i).id == itemId)
            return i;
    return -1;
}

void ItemListModel::setItems(QList<MediaItem> items)
{
    const bool sameItems = !m_items.isEmpty() && items.size() == m_items.size()
        && std::equal(items.cbegin(), items.cend(), m_items.cbegin(),
                      [](const MediaItem &a, const MediaItem &b) { return a.id == b.id; });
    if (sameItems) {
        m_items = std::move(items);
        emit dataChanged(index(0), index(int(m_items.size()) - 1));
    } else {
        const bool countChange = items.size() != m_items.size();
        beginResetModel();
        m_items = std::move(items);
        endResetModel();
        if (countChange)
            emit countChanged();
    }
    setLoading(false);
}

void ItemListModel::setLoading(bool loading)
{
    if (m_loading == loading)
        return;
    m_loading = loading;
    emit loadingChanged();
}
