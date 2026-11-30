#pragma once

#include "library/servicelist.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QSet>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

// Show mode's whole service (#155): each item of the open service as a header row, then its
// slides in rows of `columns` tiles, so a ListView recycles a screenful of delegates however
// long the service is. A collapsed item (ServiceList::collapsed) is its header alone.
class ServiceGridModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(ServiceList *services READ services WRITE setServices NOTIFY servicesChanged)
    // Tiles per slide row, at least 1.
    Q_PROPERTY(int columns READ columns WRITE setColumns NOTIFY columnsChanged)

public:
    // Every row has all of them. `rowType`: "header" or "slides"; `item`: the item's
    // ServiceList::items() entry; `firstSlide`: the item's slide in the row's first tile (-1
    // on a header); `slides`: the row's tiles, as ServiceList::slidesFor (empty on a header).
    enum Role {
        RowTypeRole = Qt::UserRole + 1,
        ItemIndexRole,
        ItemRole,
        CollapsedRole,
        SlideCountRole,
        FirstSlideRole,
        SlidesRole,
    };

    explicit ServiceGridModel(QObject *parent = nullptr);

    ServiceList *services() const { return m_services; }
    void setServices(ServiceList *services);
    int columns() const { return m_columns; }
    void setColumns(int columns);

    // The row showing item `itemIndex`'s slide `slideIndex`: its header's when the item is
    // collapsed or `slideIndex` is -1; -1 when there's no such slide. For following what's live.
    Q_INVOKABLE int rowOf(int itemIndex, int slideIndex) const;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void servicesChanged();
    void columnsChanged();

private:
    struct Row {
        QString itemId;   // with firstSlide, which row this is across a repack
        int item;
        int firstSlide;   // -1 on a header
    };

    // Reads the open service's items and slides again, then repacks.
    void reload();
    // Replaces only the rows that changed, so a view keeps its place: what's the same at the
    // start and the end stays, and the rest in between is removed and inserted.
    void repack();

    QPointer<ServiceList> m_services;
    int m_columns = 1;
    QVariantList m_items;             // ServiceList::items()
    QList<QVariantList> m_slides;     // ServiceList::slidesFor, per item
    QSet<QString> m_collapsed;        // item ids
    QList<Row> m_rows;
    QList<int> m_headerRows;          // per item
};
