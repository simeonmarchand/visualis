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
    // Active arrangement play order: [{ stepIndex, groupId, label, color, slideCount, isBlank }]. A blank step of a
    // Planning Center order has the `groupId` of its group in the live copy (#596).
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

    // Sequence mutations on the active arrangement. If currently on Master, automatically
    // materializes a real named arrangement first. A Planning Center order changes on the service
    // item, so it keeps its blank steps and the song stays as it is (#596). The exception is adding
    // a group whose label doesn't lead back to it, such as one of two with the same label. The order
    // then becomes an arrangement of the song, which can't hold blank steps.
    Q_INVOKABLE bool insertStep(const QString &groupId, int atIndex = -1);
    Q_INVOKABLE bool moveStep(int fromIndex, int toIndex);
    Q_INVOKABLE bool removeStep(int index);
    // The groups in the order after insertStep or removeStep, for AirGuard. If removeStep would
    // refuse, the order stays as it is.
    Q_INVOKABLE QStringList groupIdsAfterInsert(const QString &groupId) const;
    Q_INVOKABLE QStringList groupIdsAfterRemove(int index) const;

    Q_INVOKABLE void reload();

signals:
    void targetChanged();
    void changed();

private:
    SongLibrary *songs();
    ServiceList *services();
    void connectStores();
    QList<QUuid> masterOrder() const;
    // The play order without blank steps, which an arrangement can hold.
    QList<QUuid> effectiveSequence() const;
    bool hasOwnOrder() const { return !m_orderSteps.isEmpty(); }
    // Whether the item's own order can hold the group, because its label leads back to it.
    bool orderCanHold(const visualis::Group &group) const;
    void setOrder(const QStringList &labels);
    bool commitOrder(const QStringList &labels);
    QUuid effectiveNamedId() const;
    QUuid defaultNamedId() const;
    // Ensures `candidate` has a mutable named arrangement matching the active view; preserves
    // the song's Master order as "Default" when creating a service-specific arrangement on a
    // song that had no arrangements yet, so the Library default is never hijacked.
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
    // The service item's Planning Center order, and its steps. Both are empty if it has none, or if
    // the order names none of the song's groups.
    QStringList m_orderLabels;
    QList<visualis::OrderStep> m_orderSteps;
    QString m_error;
};
