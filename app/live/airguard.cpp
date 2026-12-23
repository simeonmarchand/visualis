#include "live/airguard.h"

#include "live/livemark.h"

#include <QQmlEngine>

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

bool OnAir::removingStep(const QString &id, const QString &arrangementId, const QString &groupId) const
{
    if (!removingGroup(id, groupId))
        return false;
    const LiveItem &item = live->item();
    const QUuid played = item.arrangement, edited = QUuid::fromString(arrangementId);
    // A Planning Center order goes live as an arrangement with its item's id, and only that item plays it. So
    // that order, or one the live song doesn't have, never stands for the song's default.
    const bool exact = (!played.isNull() && played == item.id()) || (!edited.isNull() && !item.song.arrangement(edited));
    const bool isLive = exact ? edited == played
                              : arrangementPlayed(item.song, edited) == arrangementPlayed(item.song, played);
    return isLive && item.song.playOrder(played).count(QUuid::fromString(groupId)) == 1;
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
