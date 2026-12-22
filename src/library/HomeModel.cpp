#include "HomeModel.h"
#include "ItemListModel.h"

#include <algorithm>

HomeModel::HomeModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int HomeModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_visible.size());
}

QVariant HomeModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_visible.size())
        return {};
    const Row &r = m_rows.at(m_visible.at(index.row()));
    switch (role) {
    case TitleRole: return r.title;
    case ItemsRole: return QVariant::fromValue(r.items.data());
    case LandscapeRole: return r.options.landscape;
    case PlayDirectRole: return r.options.playDirect;
    }
    return {};
}

QHash<int, QByteArray> HomeModel::roleNames() const
{
    return {{TitleRole, "title"}, {ItemsRole, "items"}, {LandscapeRole, "landscape"},
            {PlayDirectRole, "playDirect"}};
}

void HomeModel::clear()
{
    beginResetModel();
    for (Row &r : m_rows)
        if (r.items)
            r.items->deleteLater();
    m_rows.clear();
    m_visible.clear();
    endResetModel();
}

ItemListModel *HomeModel::addRow(const QString &title, int order, RowOptions options, Source source)
{
    auto *model = new ItemListModel(this);
    model->setLoading(true);

    // Keep m_rows sorted by order. Visible indexes shift, so rebuild them.
    auto it = std::upper_bound(m_rows.begin(), m_rows.end(), order,
                               [](int o, const Row &r) { return o < r.order; });
    m_rows.insert(it, Row{title, order, options, std::move(source), false, model});
    m_visible.clear();
    for (int i = 0; i < m_rows.size(); ++i)
        if (m_rows[i].visible)
            m_visible.append(i);

    connect(model, &ItemListModel::countChanged, this, [this, model] { onRowCountChanged(model); });
    return model;
}

QList<std::pair<ItemListModel *, HomeModel::Source>> HomeModel::sources() const
{
    QList<std::pair<ItemListModel *, Source>> out;
    for (const Row &r : m_rows)
        if (r.items && !r.source.path.isEmpty())
            out.append({r.items.data(), r.source});
    return out;
}

void HomeModel::onRowCountChanged(ItemListModel *model)
{
    int idx = -1;
    for (int i = 0; i < m_rows.size(); ++i)
        if (m_rows[i].items == model) { idx = i; break; }
    if (idx < 0)
        return;

    Row &row = m_rows[idx];
    const bool hasItems = model->rowCount() > 0;
    // Position among visible rows = number of visible rows before it.
    const int pos = int(std::count_if(m_visible.begin(), m_visible.end(), [idx](int v) { return v < idx; }));

    if (hasItems && !row.visible) {
        beginInsertRows({}, pos, pos);
        row.visible = true;
        m_visible.insert(pos, idx);
        endInsertRows();
    } else if (!hasItems && row.visible) {
        beginRemoveRows({}, pos, pos);
        row.visible = false;
        m_visible.removeAt(pos);
        endRemoveRows();
    }
}
