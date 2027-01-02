#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QtQml/qqmlregistration.h>

#include "MediaItem.h"

class ItemListModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created by LibraryClient")
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)

public:
    enum Role {
        ItemIdRole = Qt::UserRole + 1,
        TypeRole, NameRole, TitleRole, SubtitleRole, OverviewRole,
        PosterUrlRole, ThumbUrlRole, BackdropUrlRole,
        ProgressRole, ResumeSecondsRole, PlayedRole, FavoriteRole, PlayableRole,
        IndexNumberRole, UnplayedCountRole,
    };

    explicit ItemListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Whole entry as a JS object, for handing an item to another view.
    Q_INVOKABLE QVariantMap get(int row) const;
    Q_INVOKABLE int indexOf(const QString &itemId) const;
    // The first item of that series but not notId (the episode just watched).
    int indexOfSeries(const QString &seriesId, const QString &notId) const;

    // Replaces the content. When the same items come back in the same order
    // (a refresh), only their data changes, so views keep focus and scroll.
    void setItems(QList<MediaItem> items);
    const QList<MediaItem> &items() const { return m_items; }

    bool loading() const { return m_loading; }
    void setLoading(bool loading);

signals:
    void countChanged();
    void loadingChanged();

private:
    QList<MediaItem> m_items;
    bool m_loading = false;
};
