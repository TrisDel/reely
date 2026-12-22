#pragma once

#include <QAbstractListModel>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "HighlightCore.h"

class HighlightListModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created by Highlights")
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)

public:
    enum Role { VideoIdRole = Qt::UserRole + 1, TitleRole, DateRole, ThumbUrlRole, WatchUrlRole, DurationRole };

    explicit HighlightListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Whole entry as a JS object, for handing a highlight to the player.
    Q_INVOKABLE QVariantMap get(int row) const;

    bool loading() const { return m_loading; }
    void setLoading(bool loading);
    void setEntries(const QList<Highlights::Entry> &entries);

signals:
    void countChanged();
    void loadingChanged();

private:
    QList<Highlights::Entry> m_entries;
    bool m_loading = false;
};
