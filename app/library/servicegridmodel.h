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
    // ServiceList::items() entry; `firstSlide`: the item's tile index of the row's first tile (-1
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
    int columns() const { return m_shown.columns; }
    void setColumns(int columns);

    // The row showing item `itemIndex`'s slide `liveIndex`, counted as LiveState counts slides, so
    // past the disabled ones the grid lists (#533): its header's when the item is collapsed or
    // `liveIndex` is -1; -1 when there's no such slide. For following what's live.
    Q_INVOKABLE int rowOf(int itemIndex, int liveIndex) const;
    // The row showing item `itemIndex`'s tile `tile`, as rowOf, but counting every tile, disabled
    // or not.
    Q_INVOKABLE int rowOfTile(int itemIndex, int tile) const;
    // The row of item `itemIndex`'s first slide, or of its header when the item has no slides or
    // is collapsed. Returns -1 when there's no such item.
    Q_INVOKABLE int firstRowOf(int itemIndex) const;
    // The item row `row` shows, header or slides; -1 when there's no such row.
    Q_INVOKABLE int itemIndexAt(int row) const;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void servicesChanged();
    void columnsChanged();

private:
    // What the rows show. Rows read only the one shown, so while a change takes rows out
    // they still say what they were.
    struct Snapshot {
        QVariantList items;           // ServiceList::items()
        QList<QVariantList> slides;   // ServiceList::slidesFor, per item
        QSet<QString> collapsed;      // item ids
        int columns = 1;
    };
    struct Row {
        QString itemId;   // with firstSlide, which row this is from one snapshot to the next
        int item;
        int firstSlide;   // -1 on a header
    };

    // The open service as ServiceList has it now.
    Snapshot read() const;
    static QList<Row> pack(const Snapshot &snapshot);
    // Shows `next`, replacing only the rows that changed so a view keeps its place: the rows
    // the same at the start and the end stay, and those in between are taken out and the new
    // ones put in. A reorder usually replaces most rows.
    void show(Snapshot next);

    QPointer<ServiceList> m_services;
    Snapshot m_shown;
    QList<Row> m_rows;
};
