#include "live/airguard.h"

#include "live/livemark.h"

#include <QQmlEngine>

#include <algorithm>

using namespace visualis;

namespace {

bool isUp(const LiveState &live)
{
    if (LiveMark::uncoveredStateOf(live) != LiveMark::Cleared)
        return true;
    // Clearing the text leaves the slide's background up.
    const std::optional<SlideBackground> &background = live.slides().at(live.slideIndex()).background;
    return background && !background->background.isNull() && !live.backgroundCleared()
           && live.storedBackground().background == background->background;
}

QString nameOf(const LiveState &live)
{
    const QStringList lines = live.currentSlide()->text.split(u'\n');
    for (const QString &line : lines) {
        if (const QString text = line.trimmed(); !text.isEmpty())
            return text;
    }
    return live.songTitle();
}

// A Planning Center order goes live as an arrangement with its item's id.
bool playsOwnOrder(const LiveItem &item)
{
    return !item.arrangement.isNull() && item.arrangement == item.id();
}

// Whether the order has one step of the group.
bool isLastStep(const QVariantList &sequence, const QString &groupId)
{
    return std::count_if(sequence.cbegin(), sequence.cend(), [&](const QVariant &step) {
               return step.toMap().value(QStringLiteral("groupId")).toString() == groupId;
           }) == 1;
}

// arrangementPlayed for a song's arrangements as the editors list them.
QUuid listedArrangementPlayed(const QVariantList &arrangements, const QUuid &id)
{
    QUuid first, byDefault;
    for (const QVariant &entry : arrangements) {
        const QVariantMap a = entry.toMap();
        const QUuid listed = QUuid::fromString(a.value(QStringLiteral("id")).toString());
        if (listed.isNull())   // a menu choice of ArrangementEditor's, such as "Follow song default"
            continue;
        if (listed == id)
            return listed;
        if (first.isNull())
            first = listed;
        if (a.value(QStringLiteral("isDefault")).toBool())
            byDefault = listed;
    }
    return byDefault.isNull() ? first : byDefault;
}

} // namespace

QUuid arrangementPlayed(const Song &song, const QUuid &id)
{
    for (const QUuid &wanted : {id, song.defaultArrangement}) {
        if (const Arrangement *a = wanted.isNull() ? nullptr : song.arrangement(wanted))
            return a->id;
    }
    return song.arrangements.isEmpty() ? QUuid() : song.arrangements.first().id;
}

OnAir OnAir::of(LiveState *live)
{
    OnAir on;
    if (!live || live->slideKey().isEmpty() || !isUp(*live))   // only a song's slide has a key
        return on;
    on.live = live;
    on.songId = live->songId();
    on.slideKey = live->slideKey();
    on.name = nameOf(*live);
    return on;
}

bool OnAir::removing(const QString &id, const QString &key) const
{
    return live && live->removingChangesAir(id, key);
}

bool OnAir::insertingAfter(const QString &id, const QString &key) const
{
    return live && live->insertingAfterChangesAir(id, key);
}

bool OnAir::disabling(const QVariantMap &slides) const
{
    return live && slides.value(songId).toStringList().contains(slideKey);
}

bool OnAir::removingGroup(const QString &id, const QString &groupId) const
{
    return live && live->currentSlide() && id == songId && live->currentSlide()->groupId == QUuid::fromString(groupId);
}

bool OnAir::removingStep(const QString &id, const QString &arrangementId, const QString &groupId,
                         const QVariantList &sequence, const QVariantList &arrangements) const
{
    if (!removingGroup(id, groupId) || !isLastStep(sequence, groupId))
        return false;
    const LiveItem &item = live->item();
    if (playsOwnOrder(item))   // an edit to the song's arrangements doesn't change it
        return false;
    const QUuid edited = QUuid::fromString(arrangementId);
    // The one the live item plays once its copy of the song catches up, which can be a new default (#590).
    if (edited == listedArrangementPlayed(arrangements, item.arrangement))
        return true;
    // An arrangement the live copy doesn't have yet falls back to the one it plays, so this returns true.
    return arrangementPlayed(item.song, edited) == arrangementPlayed(item.song, item.arrangement);
}

bool OnAir::removingItemStep(const QString &id, const QString &itemId, const QString &groupId,
                             const QVariantList &sequence) const
{
    return removingGroup(id, groupId) && isLastStep(sequence, groupId) && playsOwnOrder(live->item())
           && live->item().id() == QUuid::fromString(itemId);
}

AirGuard::AirGuard(LiveState *live, QObject *parent)
    : QObject(parent)
    , m_live(live)
{
    connect(live, &LiveState::changed, this, &AirGuard::update);
    update();
}

AirGuard *AirGuard::create(QQmlEngine *qml, QJSEngine *)
{
    return new AirGuard(qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState"));
}

void AirGuard::update()
{
    const OnAir now = OnAir::of(m_live);
    if (now == m_onAir)
        return;
    m_onAir = now;
    emit changed();
}
