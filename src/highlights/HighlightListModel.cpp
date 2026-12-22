#include "HighlightListModel.h"

HighlightListModel::HighlightListModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int HighlightListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_entries.size());
}

QVariant HighlightListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_entries.size())
        return {};
    const Highlights::Entry &e = m_entries.at(index.row());
    switch (role) {
    case VideoIdRole: return e.videoId;
    case TitleRole: return e.title;
    case DateRole: return e.date.toString(QStringLiteral("ddd d MMM"));
    case ThumbUrlRole:
        // YouTube's public thumbnail endpoint; no API key involved.
        return QStringLiteral("https://i.ytimg.com/vi/%1/hqdefault.jpg").arg(e.videoId);
    case WatchUrlRole: return e.watchUrl;
    case DurationRole: return e.durationSec;
    }
    return {};
}

QHash<int, QByteArray> HighlightListModel::roleNames() const
{
    return {{VideoIdRole, "videoId"}, {TitleRole, "title"}, {DateRole, "dateStr"},
            {ThumbUrlRole, "thumbUrl"}, {WatchUrlRole, "watchUrl"}, {DurationRole, "durationSec"}};
}

QVariantMap HighlightListModel::get(int row) const
{
    if (row < 0 || row >= m_entries.size())
        return {};
    const Highlights::Entry &e = m_entries.at(row);
    return {
        {"videoId", e.videoId},
        {"title", e.title},
        {"dateStr", e.date.toString(QStringLiteral("ddd d MMM"))},
        {"thumbUrl", QStringLiteral("https://i.ytimg.com/vi/%1/hqdefault.jpg").arg(e.videoId)},
        {"watchUrl", e.watchUrl},
        {"durationSec", e.durationSec},
    };
}

void HighlightListModel::setLoading(bool loading)
{
    if (m_loading == loading)
        return;
    m_loading = loading;
    emit loadingChanged();
}

void HighlightListModel::setEntries(const QList<Highlights::Entry> &entries)
{
    const bool countChange = entries.size() != m_entries.size();
    beginResetModel();
    m_entries = entries;
    endResetModel();
    if (countChange)
        emit countChanged();
}
