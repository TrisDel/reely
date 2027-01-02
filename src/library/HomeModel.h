#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QPointer>
#include <QVariantMap>
#include <QUrlQuery>
#include <QtQml/qqmlregistration.h>

class ItemListModel;

// Where a home row's items come from, so the row can be refreshed in place.
// (Declared outside HomeModel: GCC can't use a nested struct with default
// member initializers as a default argument inside its own class.)
struct HomeRowSource {
    QString path;
    QUrlQuery query;
    bool itemsKey = true; // response is {Items: [...]} rather than [...]
};

struct HomeRowOptions {
    bool landscape = false;
    bool playDirect = false; // Select plays (Continue Watching), not details
};

// The home screen: an ordered list of rows, each backed by an ItemListModel.
// Rows load asynchronously and in any order, but only appear once they have
// content, and always in their intended position. Empty rows never show,
// so remote focus can never land on nothing.
class HomeModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by LibraryClient")

public:
    enum Role { TitleRole = Qt::UserRole + 1, ItemsRole, LandscapeRole, PlayDirectRole };

    using Source = HomeRowSource;
    using RowOptions = HomeRowOptions;

    explicit HomeModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void clear();
    bool isEmpty() const { return m_rows.isEmpty(); }
    // Creates a (hidden) row; it becomes visible when its model gets items.
    ItemListModel *addRow(const QString &title, int order, RowOptions options, Source source = {});
    // Where to go back to after watching: {row, index} of that item, or
    // (finished) of what comes next in its series, in the rows' order. {}
    // when it isn't in any row (yet).
    Q_INVOKABLE QVariantMap find(const QString &itemId, const QString &seriesId, bool finished) const;
    // Every row that can be reloaded, with where its data comes from.
    QList<std::pair<ItemListModel *, Source>> sources() const;

private:
    struct Row {
        QString title;
        int order = 0;
        RowOptions options;
        Source source;
        bool visible = false;
        QPointer<ItemListModel> items;
    };
    void onRowCountChanged(ItemListModel *model);

    QList<Row> m_rows;      // all rows, sorted by order
    QList<int> m_visible;   // indexes into m_rows, in display order
};
