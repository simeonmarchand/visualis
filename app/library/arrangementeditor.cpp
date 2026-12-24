#include "library/arrangementeditor.h"

#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "live/airguard.h"
#include "song/songlimits.h"

#include <QQmlEngine>

using namespace visualis;

namespace {

constexpr auto kCustomId = "__custom__";
constexpr auto kFollowDefaultId = "__default__";

QString idText(const QUuid &id)
{
    return id.isNull() ? QString() : id.toString(QUuid::WithoutBraces);
}

QString busyMessage()
{
    return QStringLiteral("Couldn't save arrangement: the library is in use by another program. Try again.");
}

// One entry of `sequence`.
QVariantMap stepEntry(int index, const Group &g)
{
    return {
        {QStringLiteral("stepIndex"), index},
        {QStringLiteral("groupId"), idText(g.id)},
        {QStringLiteral("label"), g.label.isEmpty() ? QStringLiteral("Group") : g.label},
        {QStringLiteral("color"), g.color},
        {QStringLiteral("slideCount"), int(g.slides.size())},
        {QStringLiteral("isBlank"), false},
    };
}

QVariantMap blankStepEntry(int index, const OrderStep &step)
{
    return {
        {QStringLiteral("stepIndex"), index},
        {QStringLiteral("groupId"), idText(step.groupId)},
        {QStringLiteral("label"), step.blankLabel},
        {QStringLiteral("color"), QString()},
        {QStringLiteral("slideCount"), 1},
        {QStringLiteral("isBlank"), true},
    };
}

} // namespace

ArrangementEditor::ArrangementEditor(QObject *parent)
    : QObject(parent)
{
}

void ArrangementEditor::setStores(SongLibrary *songs, ServiceList *services)
{
    if (m_songs != songs) {
        if (m_songs)
            disconnect(m_songs, nullptr, this, nullptr);
        m_songs = songs;
        m_songsConnected = false;
    }
    if (m_services != services) {
        if (m_services)
            disconnect(m_services, nullptr, this, nullptr);
        m_services = services;
        m_servicesConnected = false;
    }
    connectStores();
    if (m_active)
        reload();
}

SongLibrary *ArrangementEditor::songs()
{
    if (!m_songs) {
        if (QQmlEngine *engine = qmlEngine(this))
            m_songs = engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
    }
    connectStores();
    return m_songs;
}

ServiceList *ArrangementEditor::services()
{
    if (!m_services) {
        if (QQmlEngine *engine = qmlEngine(this))
            m_services = engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
    }
    connectStores();
    return m_services;
}

void ArrangementEditor::connectStores()
{
    if (m_songs && !m_songsConnected) {
        m_songsConnected = true;
        connect(m_songs, &SongLibrary::storedSongsChanged, this, [this] {
            if (m_active && !m_committing)
                reload();
        });
    }
    if (m_services && !m_servicesConnected) {
        m_servicesConnected = true;
        connect(m_services, &ServiceList::serviceChanged, this, [this] {
            if (m_active && inService() && !m_committing)
                reload();
        });
    }
}

void ArrangementEditor::setSongId(const QString &id)
{
    if (m_songId == id)
        return;
    m_songId = id;
    m_error.clear();
    emit targetChanged();
    if (m_active)
        reload();
}

void ArrangementEditor::setServiceId(const QString &id)
{
    if (m_serviceId == id)
        return;
    m_serviceId = id;
    m_error.clear();
    emit targetChanged();
    if (m_active)
        reload();
}

void ArrangementEditor::setItemId(const QString &id)
{
    if (m_itemId == id)
        return;
    m_itemId = id;
    m_error.clear();
    emit targetChanged();
    if (m_active)
        reload();
}

void ArrangementEditor::setItemArrangementId(const QString &id)
{
    if (m_itemArrangementId == id)
        return;
    m_itemArrangementId = id;
    emit targetChanged();
    if (m_active)
        emit changed();
}

void ArrangementEditor::setHasCustomSequence(bool custom)
{
    if (m_hasCustomSequence == custom)
        return;
    m_hasCustomSequence = custom;
    emit targetChanged();
    if (m_active)
        reload();
}

void ArrangementEditor::setActive(bool active)
{
    if (m_active == active)
        return;
    m_active = active;
    m_error.clear();
    emit targetChanged();
    if (m_active) {
        reload();
    } else {
        m_song = Song{};
        m_order = {};
        emit changed();
    }
}

void ArrangementEditor::reload()
{
    SongLibrary *lib = songs();
    const QUuid uuid = QUuid::fromString(m_songId);
    m_order = {};
    if (!lib || uuid.isNull()) {
        m_song = Song{};
        emit changed();
        return;
    }
    if (const std::optional<Song> loaded = lib->loadSong(uuid))
        m_song = *loaded;
    else
        m_song = Song{};

    // Refresh item-level arrangement fields directly from ServiceList (no QVariantMap rebuild).
    if (inService()) {
        QString nextArrId;
        QStringList customLabels;
        const bool found = services() && services()->itemArrangementInfo(m_serviceId, m_itemId, &nextArrId, &customLabels);
        const bool nextCustom = found && !customLabels.isEmpty();
        const bool targetDiff = (m_itemArrangementId != nextArrId || m_hasCustomSequence != nextCustom);
        m_itemArrangementId = nextArrId;
        m_hasCustomSequence = nextCustom;
        m_order = ItemOrder(m_song.groups, QUuid::fromString(m_itemId), customLabels);
        if (targetDiff)
            emit targetChanged();
    }
    emit changed();
}

QList<QUuid> ArrangementEditor::masterOrder() const
{
    QList<QUuid> order;
    for (const Group &g : m_song.groups)
        order << g.id;
    return order;
}

QUuid ArrangementEditor::defaultNamedId() const
{
    if (!m_song.defaultArrangement.isNull() && m_song.arrangement(m_song.defaultArrangement))
        return m_song.defaultArrangement;
    if (!m_song.arrangements.isEmpty())
        return m_song.arrangements.first().id;
    return {};
}

QUuid ArrangementEditor::effectiveNamedId() const
{
    if (inService()) {
        if (hasOwnOrder())
            return {};
        const QUuid itemArr = QUuid::fromString(m_itemArrangementId);
        if (!itemArr.isNull() && m_song.arrangement(itemArr))
            return itemArr;
    }
    return defaultNamedId();
}

QList<QUuid> ArrangementEditor::effectiveSequence() const
{
    if (m_song.id.isNull())
        return {};
    if (hasOwnOrder())
        return m_order.songGroupIds();
    if (const QUuid named = effectiveNamedId(); !named.isNull()) {
        if (const Arrangement *a = m_song.arrangement(named))
            return a->sequence;
    }
    return masterOrder();
}

QVariantList ArrangementEditor::groups() const
{
    QVariantList list;
    for (const Group &g : m_song.groups) {
        list.append(QVariantMap{
            {QStringLiteral("id"), idText(g.id)},
            {QStringLiteral("label"), g.label.isEmpty() ? QStringLiteral("Group") : g.label},
            {QStringLiteral("color"), g.color},
            {QStringLiteral("slideCount"), int(g.slides.size())},
        });
    }
    return list;
}

QVariantList ArrangementEditor::arrangements() const
{
    QVariantList list;
    if (!loaded())
        return list;
    const bool hasCustom = hasOwnOrder();
    if (hasCustom) {
        list.append(QVariantMap{
            {QStringLiteral("id"), QString::fromLatin1(kCustomId)},
            {QStringLiteral("name"), QStringLiteral("This service (Planning Center)")},
            {QStringLiteral("groupIds"), stepGroupIds(m_order.groupIds())},
            {QStringLiteral("isDefault"), false},
            {QStringLiteral("isMaster"), false},
            {QStringLiteral("isCustom"), true},
            {QStringLiteral("followsDefault"), false},
        });
    }
    if (m_song.arrangements.isEmpty()) {
        if (!hasCustom) {
            list.append(QVariantMap{
                {QStringLiteral("id"), QString()},
                {QStringLiteral("name"), QStringLiteral("Master (all groups)")},
                {QStringLiteral("groupIds"), stepGroupIds(masterOrder())},
                {QStringLiteral("isDefault"), true},
                {QStringLiteral("isMaster"), true},
                {QStringLiteral("isCustom"), false},
                {QStringLiteral("followsDefault"), false},
            });
        }
        return list;
    }
    const QUuid defId = defaultNamedId();
    for (const Arrangement &a : m_song.arrangements) {
        list.append(QVariantMap{
            {QStringLiteral("id"), idText(a.id)},
            {QStringLiteral("name"), a.name},
            {QStringLiteral("groupIds"), stepGroupIds(a.sequence)},
            {QStringLiteral("isDefault"), a.id == defId},
            {QStringLiteral("isMaster"), false},
            {QStringLiteral("isCustom"), false},
            {QStringLiteral("followsDefault"), false},
        });
    }
    // In Service mode when explicitly bound to a non-default arrangement, offer a quick option
    // to unbind the item back to following the song's default arrangement.
    if (inService() && !m_itemArrangementId.isEmpty() && QUuid::fromString(m_itemArrangementId) != defId) {
        list.append(QVariantMap{
            {QStringLiteral("id"), QString::fromLatin1(kFollowDefaultId)},
            {QStringLiteral("name"), QStringLiteral("Follow song default")},
            {QStringLiteral("groupIds"), stepGroupIds(m_song.playOrder())},
            {QStringLiteral("isDefault"), false},
            {QStringLiteral("isMaster"), false},
            {QStringLiteral("isCustom"), false},
            {QStringLiteral("followsDefault"), true},
        });
    }
    return list;
}

QString ArrangementEditor::activeArrangementId() const
{
    if (!loaded())
        return {};
    if (hasOwnOrder())
        return QString::fromLatin1(kCustomId);
    return idText(effectiveNamedId());
}

QString ArrangementEditor::activeArrangementName() const
{
    if (!loaded())
        return {};
    if (hasOwnOrder())
        return QStringLiteral("This service (Planning Center)");
    if (const Arrangement *a = m_song.arrangement(effectiveNamedId()))
        return a->name;
    return QStringLiteral("Master (all groups)");
}

bool ArrangementEditor::activeIsDefault() const
{
    if (!loaded() || hasOwnOrder())
        return false;
    const QUuid named = effectiveNamedId();
    return named.isNull() || named == defaultNamedId();
}

bool ArrangementEditor::activeIsCustom() const
{
    return loaded() && hasOwnOrder();
}

bool ArrangementEditor::activeIsNamed() const
{
    return loaded() && !effectiveNamedId().isNull();
}

QVariantList ArrangementEditor::sequence() const
{
    QVariantList list;
    if (hasOwnOrder()) {
        const QList<OrderStep> steps = m_order.steps();
        for (int i = 0; i < steps.size(); ++i)
            list.append(steps[i].isBlank() ? blankStepEntry(i, steps[i]) : stepEntry(i, *m_song.group(steps[i].groupId)));
        return list;
    }
    const QList<QUuid> order = effectiveSequence();
    for (int i = 0; i < order.size(); ++i) {
        if (const Group *g = m_song.group(order[i]))
            list.append(stepEntry(i, *g));
    }
    return list;
}

Arrangement *ArrangementEditor::ensureMutableArrangement(Song &candidate, QUuid &outId, bool &bindServiceItem)
{
    bindServiceItem = false;
    const QUuid named = effectiveNamedId();
    if (!named.isNull()) {
        for (Arrangement &a : candidate.arrangements) {
            if (a.id == named) {
                outId = a.id;
                return &a;
            }
        }
    }
    // Currently on Master (no arrangements yet): materialize "Default" from all groups.
    Arrangement a{QUuid::createUuid(), QStringLiteral("Default"), masterOrder(), {}};
    candidate.arrangements << a;
    candidate.defaultArrangement = a.id;
    outId = a.id;
    bindServiceItem = inService();
    return &candidate.arrangements.last();
}

bool ArrangementEditor::mutateActiveSequence(const std::function<bool(Arrangement &)> &edit)
{
    if (!loaded())
        return false;
    Song candidate = m_song;
    QUuid targetId;
    bool bindService = false;
    Arrangement *a = ensureMutableArrangement(candidate, targetId, bindService);
    if (!a || !edit(*a))
        return false;
    return commitSong(std::move(candidate), bindService ? targetId : QUuid());
}

bool ArrangementEditor::refuse(const QString &why)
{
    m_error = why;
    emit changed();
    return false;
}

bool ArrangementEditor::commitOrder(const ItemOrder &order)
{
    if (order.labels() == m_order.labels())
        return false;
    if (const QString problem = order.problem(); !problem.isEmpty())
        return refuse(problem);
    ServiceList *svc = services();
    m_committing = true;
    const bool saved = svc && svc->setItemOrder(m_serviceId, m_itemId, order.labels());
    m_committing = false;
    if (!saved)
        return refuse(svc && !svc->report().isEmpty() ? svc->report() : busyMessage());
    m_order = order;
    m_error.clear();
    emit changed();
    return true;
}

bool ArrangementEditor::commitSong(Song &&candidate, const QUuid &bindServiceTo, bool clearServiceToDefault)
{
    if (const QString limitErr = songLimitError(candidate); !limitErr.isEmpty()) {
        m_error = QStringLiteral("Couldn't save arrangement: %1").arg(limitErr);
        emit changed();
        return false;
    }
    SongLibrary *lib = songs();
    if (!lib) {
        m_error = QStringLiteral("The song library isn't open.");
        emit changed();
        return false;
    }
    const bool needsServiceWrite = inService() && (!bindServiceTo.isNull() || clearServiceToDefault);
    ServiceList *svc = needsServiceWrite ? services() : nullptr;
    if (needsServiceWrite && (!svc || !svc->itemArrangementInfo(m_serviceId, m_itemId, nullptr, nullptr))) {
        m_error = QStringLiteral("Couldn't save arrangement: that service item is no longer open.");
        emit changed();
        return false;
    }

    m_committing = true;
    const SongStore::Result r = lib->saveSong(candidate, Library::Transaction::Lock::NowOrBusy);
    if (!r.ok) {
        m_committing = false;
        m_error = r.busy ? busyMessage() : r.error;
        emit changed();
        return false;
    }
    m_song = std::move(candidate);
    m_error.clear();

    bool ok = true;
    if (needsServiceWrite && svc) {
        const QString targetArr = clearServiceToDefault ? QString() : idText(bindServiceTo);
        if (!svc->setItemArrangement(m_serviceId, m_itemId, targetArr)) {
            m_error = svc->report().isEmpty() ? busyMessage() : svc->report();
            ok = false;
        } else {
            m_itemArrangementId = targetArr;
            m_hasCustomSequence = false;
            m_order = {};
        }
    }
    m_committing = false;
    emit changed();
    return ok;
}

bool ArrangementEditor::selectArrangement(const QString &arrangementId)
{
    if (!loaded())
        return false;
    if (arrangementId == QLatin1String(kCustomId))
        return true;

    // Unbind service item back to following the song's default arrangement.
    if (inService() && (arrangementId.isEmpty() || arrangementId == QLatin1String(kFollowDefaultId))) {
        ServiceList *svc = services();
        if (!svc)
            return false;
        m_committing = true;
        const bool ok = svc->setItemArrangement(m_serviceId, m_itemId, QString());
        m_committing = false;
        if (!ok) {
            m_error = svc->report().isEmpty() ? busyMessage() : svc->report();
            emit changed();
            return false;
        }
        m_error.clear();
        m_itemArrangementId.clear();
        m_hasCustomSequence = false;
        m_order = {};
        emit changed();
        return true;
    }

    if (arrangementId.isEmpty())
        return m_song.arrangements.isEmpty();

    const QUuid uuid = QUuid::fromString(arrangementId);
    if (uuid.isNull() || !m_song.arrangement(uuid))
        return false;

    if (inService()) {
        ServiceList *svc = services();
        if (!svc)
            return false;
        m_committing = true;
        const bool ok = svc->setItemArrangement(m_serviceId, m_itemId, idText(uuid));
        m_committing = false;
        if (!ok) {
            m_error = svc->report().isEmpty() ? busyMessage() : svc->report();
            emit changed();
            return false;
        }
        m_error.clear();
        m_itemArrangementId = idText(uuid);
        m_hasCustomSequence = false;
        m_order = {};
        emit changed();
        return true;
    }

    return makeDefaultArrangement(arrangementId);
}

QString ArrangementEditor::createArrangement(const QString &name)
{
    if (!loaded())
        return {};
    const QString trimmed = name.trimmed().isEmpty() ? QStringLiteral("New arrangement") : name.trimmed();
    Song candidate = m_song;
    // In Service mode, if the song had no arrangements yet, preserve its Master order as
    // "Default" first so creating a service-specific arrangement never hijacks the Library default.
    if (inService() && candidate.arrangements.isEmpty()) {
        Arrangement def{QUuid::createUuid(), QStringLiteral("Default"), masterOrder(), {}};
        candidate.arrangements << def;
        candidate.defaultArrangement = def.id;
    }
    Arrangement a{QUuid::createUuid(), trimmed, effectiveSequence(), {}};
    candidate.arrangements << a;
    if (!inService())
        candidate.defaultArrangement = a.id;
    const QUuid createdId = a.id;
    if (!commitSong(std::move(candidate), inService() ? createdId : QUuid()))
        return {};
    return idText(createdId);
}

bool ArrangementEditor::renameArrangement(const QString &arrangementId, const QString &name)
{
    if (!loaded())
        return false;
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return false;
    const QUuid uuid = QUuid::fromString(arrangementId);
    if (uuid.isNull())
        return false;
    Song candidate = m_song;
    bool found = false;
    for (Arrangement &a : candidate.arrangements) {
        if (a.id == uuid) {
            if (a.name == trimmed)
                return true;
            a.name = trimmed;
            found = true;
            break;
        }
    }
    if (!found)
        return false;
    return commitSong(std::move(candidate));
}

bool ArrangementEditor::deleteArrangement(const QString &arrangementId)
{
    if (!loaded())
        return false;
    const QUuid uuid = QUuid::fromString(arrangementId);
    if (uuid.isNull() || !m_song.arrangement(uuid))
        return false;
    Song candidate = m_song;
    candidate.arrangements.removeIf([&](const Arrangement &a) { return a.id == uuid; });
    if (candidate.defaultArrangement == uuid)
        candidate.defaultArrangement = candidate.arrangements.isEmpty() ? QUuid() : candidate.arrangements.first().id;
    const bool clearItem = inService() && QUuid::fromString(m_itemArrangementId) == uuid;
    return commitSong(std::move(candidate), {}, clearItem);
}

bool ArrangementEditor::makeDefaultArrangement(const QString &arrangementId)
{
    if (!loaded())
        return false;
    const QUuid uuid = QUuid::fromString(arrangementId);
    if (uuid.isNull() || !m_song.arrangement(uuid))
        return false;
    if (m_song.defaultArrangement == uuid)
        return true;
    Song candidate = m_song;
    candidate.defaultArrangement = uuid;
    return commitSong(std::move(candidate));
}

bool ArrangementEditor::resetToMasterOrder()
{
    if (hasOwnOrder())
        return refuse(QStringLiteral("Planning Center's order can't be reset. Use New to make an arrangement first."));
    const QList<QUuid> order = masterOrder();
    return mutateActiveSequence([&](Arrangement &a) {
        if (a.sequence == order)
            return false;
        a.sequence = order;
        return true;
    });
}

bool ArrangementEditor::insertStep(const QString &groupId, int atIndex)
{
    const QUuid gid = QUuid::fromString(groupId);
    const Group *group = gid.isNull() ? nullptr : m_song.group(gid);
    if (!group)
        return false;
    if (hasOwnOrder()) {
        if (!m_order.canHold(*group)) {
            return refuse(QStringLiteral("\"%1\" can't go into Planning Center's order. Use New to make an arrangement first.")
                              .arg(group->label.isEmpty() ? QStringLiteral("Group") : group->label));
        }
        return commitOrder(m_order.inserted(group->label, atIndex));
    }
    return mutateActiveSequence([&](Arrangement &a) {
        const int pos = (atIndex < 0 || atIndex > a.sequence.size()) ? int(a.sequence.size()) : atIndex;
        a.sequence.insert(pos, gid);
        return true;
    });
}

bool ArrangementEditor::moveStep(int fromIndex, int toIndex)
{
    if (fromIndex == toIndex)
        return false;
    if (hasOwnOrder())
        return commitOrder(m_order.moved(fromIndex, toIndex));
    return mutateActiveSequence([&](Arrangement &a) {
        if (fromIndex < 0 || fromIndex >= a.sequence.size()
            || toIndex < 0 || toIndex >= a.sequence.size())
            return false;
        a.sequence.move(fromIndex, toIndex);
        return true;
    });
}

bool ArrangementEditor::removeStep(int index)
{
    if (hasOwnOrder())
        return commitOrder(m_order.removed(index));
    return mutateActiveSequence([&](Arrangement &a) {
        if (index < 0 || index >= a.sequence.size())
            return false;
        a.sequence.removeAt(index);
        return true;
    });
}

QStringList ArrangementEditor::groupIdsAfterRemove(int index) const
{
    if (hasOwnOrder()) {
        const ItemOrder after = m_order.removed(index);
        return stepGroupIds((after.problem().isEmpty() ? after : m_order).groupIds());
    }
    QList<QUuid> order = effectiveSequence();
    if (index >= 0 && index < order.size())
        order.removeAt(index);
    return stepGroupIds(order);
}

QStringList ArrangementEditor::newArrangementGroupIds() const
{
    return stepGroupIds(effectiveSequence());
}
