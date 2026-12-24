#pragma once

#include "service/itemorder.h"
#include "song/song.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <functional>

class ServiceList;
class SongLibrary;

// Inline Show-mode arrangement controller (#189): shared by Library song headers (SlideGrid)
// and Service song headers (ItemHeaderRow / ServiceGridView). All mutations save via
// Lock::NowOrBusy so live output is never blocked or unexpectedly jumped.
class ArrangementEditor : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString songId READ songId WRITE setSongId NOTIFY targetChanged)
    Q_PROPERTY(QString serviceId READ serviceId WRITE setServiceId NOTIFY targetChanged)
    Q_PROPERTY(QString itemId READ itemId WRITE setItemId NOTIFY targetChanged)
    Q_PROPERTY(QString itemArrangementId READ itemArrangementId WRITE setItemArrangementId NOTIFY targetChanged)
    Q_PROPERTY(bool hasCustomSequence READ hasCustomSequence WRITE setHasCustomSequence NOTIFY targetChanged)
    // Only loads and listens while the drawer is open and visible, avoiding work for closed headers.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY targetChanged)

    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    Q_PROPERTY(bool inService READ inService NOTIFY targetChanged)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // Master groups palette: [{ id, label, color, slideCount }].
    Q_PROPERTY(QVariantList groups READ groups NOTIFY changed)
    // Dropdown options: [{ id, name, isDefault, isMaster, isCustom, followsDefault, groupIds }]. `groupIds` is
    // the order that the entry plays, with the blank steps of a Planning Center order. AirGuard reads it (#591).
    Q_PROPERTY(QVariantList arrangements READ arrangements NOTIFY changed)
    Q_PROPERTY(QString activeArrangementId READ activeArrangementId NOTIFY changed)
    Q_PROPERTY(QString activeArrangementName READ activeArrangementName NOTIFY changed)
    Q_PROPERTY(bool activeIsDefault READ activeIsDefault NOTIFY changed)
    Q_PROPERTY(bool activeIsCustom READ activeIsCustom NOTIFY changed)
    Q_PROPERTY(bool activeIsNamed READ activeIsNamed NOTIFY changed)
    // The play order of the active arrangement: [{ stepIndex, groupId, label, color, slideCount, isBlank }].
    // A blank step of a Planning Center order has the `groupId` of its group in the live copy (#596).
    Q_PROPERTY(QVariantList sequence READ sequence NOTIFY changed)

public:
    explicit ArrangementEditor(QObject *parent = nullptr);

    // Optional injection for C++ unit tests without a QML engine.
    void setStores(SongLibrary *songs, ServiceList *services = nullptr);

    QString songId() const { return m_songId; }
    void setSongId(const QString &id);
    QString serviceId() const { return m_serviceId; }
    void setServiceId(const QString &id);
    QString itemId() const { return m_itemId; }
    void setItemId(const QString &id);
    QString itemArrangementId() const { return m_itemArrangementId; }
    void setItemArrangementId(const QString &id);
    bool hasCustomSequence() const { return m_hasCustomSequence; }
    void setHasCustomSequence(bool custom);
    bool active() const { return m_active; }
    void setActive(bool active);

    bool loaded() const { return !m_song.id.isNull(); }
    bool inService() const { return !m_serviceId.isEmpty() && !m_itemId.isEmpty(); }
    QString error() const { return m_error; }
    QVariantList groups() const;
    QVariantList arrangements() const;
    QString activeArrangementId() const;
    QString activeArrangementName() const;
    bool activeIsDefault() const;
    bool activeIsCustom() const;
    bool activeIsNamed() const;
    QVariantList sequence() const;

    // Selects an arrangement for this service item (in Service mode) or makes it the song's
    // default (in Library mode). Passing "" in Service mode unbinds to follow the song default.
    Q_INVOKABLE bool selectArrangement(const QString &arrangementId);
    // Creates a new named arrangement initialized to the active play order and selects it.
    // Returns the new arrangement id, or "" on failure.
    Q_INVOKABLE QString createArrangement(const QString &name);
    Q_INVOKABLE bool renameArrangement(const QString &arrangementId, const QString &name);
    Q_INVOKABLE bool deleteArrangement(const QString &arrangementId);
    Q_INVOKABLE bool makeDefaultArrangement(const QString &arrangementId);
    // Resets the active arrangement's play order back to all groups in Master order.
    Q_INVOKABLE bool resetToMasterOrder();

    // These edit the sequence of the active arrangement. If Master is active, they create a named
    // arrangement first. They edit a Planning Center order on the service item, so the order keeps
    // its blank steps and the song doesn't change (#596). Such an order refuses a group if looking up
    // its label doesn't find that group (ItemOrder::canHold). `error` then says what to do.
    Q_INVOKABLE bool insertStep(const QString &groupId, int atIndex = -1);
    Q_INVOKABLE bool moveStep(int fromIndex, int toIndex);
    Q_INVOKABLE bool removeStep(int index);
    // Returns the groups that the order has after removeStep, for AirGuard. If removeStep would refuse,
    // returns the groups of the unchanged order.
    Q_INVOKABLE QStringList groupIdsAfterRemove(int index) const;
    // Returns the groups that createArrangement gives the new arrangement, for AirGuard.
    Q_INVOKABLE QStringList newArrangementGroupIds() const;

    Q_INVOKABLE void reload();

signals:
    void targetChanged();
    void changed();

private:
    SongLibrary *songs();
    ServiceList *services();
    void connectStores();
    QList<QUuid> masterOrder() const;
    // Returns the play order without its blank steps, because an arrangement can't hold them.
    QList<QUuid> effectiveSequence() const;
    bool hasOwnOrder() const { return !m_order.steps().isEmpty(); }
    bool commitOrder(const visualis::ItemOrder &order);
    bool refuse(const QString &why);   // sets `error`; always false
    QUuid effectiveNamedId() const;
    QUuid defaultNamedId() const;
    // Makes sure `candidate` has a mutable named arrangement that matches the active view. Don't call
    // it for an item with its own order. commitOrder changes that order.
    visualis::Arrangement *ensureMutableArrangement(visualis::Song &candidate, QUuid &outId, bool &bindServiceItem);
    bool mutateActiveSequence(const std::function<bool(visualis::Arrangement &)> &edit);
    bool commitSong(visualis::Song &&candidate, const QUuid &bindServiceTo = {}, bool clearServiceToDefault = false);

    QString m_songId;
    QString m_serviceId;
    QString m_itemId;
    QString m_itemArrangementId;
    bool m_hasCustomSequence = false;
    bool m_active = false;
    bool m_committing = false;

    QPointer<SongLibrary> m_songs;
    QPointer<ServiceList> m_services;
    bool m_songsConnected = false;
    bool m_servicesConnected = false;

    visualis::Song m_song;
    visualis::ItemOrder m_order;   // the service item's Planning Center order; no steps if it has none
    QString m_error;
};
