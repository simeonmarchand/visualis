#include "live/airguard.h"

#include "live/livemark.h"
#include "song/songlimits.h"
#include "template/overrides.h"
#include "template/template.h"

#include <QQmlEngine>

#include <algorithm>

using namespace visualis;

namespace {

// Whether the live slide is one that the song doesn't store, such as a Planning Center "Intro".
bool isBlankStep(const LiveState &live)
{
    return !isStoredSongSlide(live.item(), live.slides().at(live.slideIndex()));
}

bool isUp(const LiveState &live)
{
    // A song's slide shows a text layer or a lower third, which is empty if the slide has no lyrics. Until that
    // layer is cleared, the next lyrics show at once, whatever the background does (#595, #597).
    if (live.slides().at(live.slideIndex()).lowerThird ? !live.lowerThirdCleared() : !live.textCleared())
        return true;
    // A blank step shows nothing else of its own, but a slide of the song can show its own picture.
    if (isBlankStep(live))
        return false;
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

// Puts the arrangements an editor lists into a song that arrangementPlayed can read. ArrangementEditor also lists
// menu choices such as "Follow song default". Those have no arrangement id, so this skips them.
Song songWithArrangements(const QVariantList &arrangements)
{
    Song song;
    for (const QVariant &entry : arrangements) {
        const QVariantMap listed = entry.toMap();
        Arrangement a;
        a.id = QUuid::fromString(listed.value(QStringLiteral("id")).toString());
        if (a.id.isNull())
            continue;
        if (listed.value(QStringLiteral("isDefault")).toBool())
            song.defaultArrangement = a.id;
        for (const QString &group : listed.value(QStringLiteral("groupIds")).toStringList())
            a.sequence << QUuid::fromString(group);
        song.arrangements << a;
    }
    return song;
}

// Whether the live slide leaves the screen when the live item plays this order. The slide stays if its group is
// in the order (followLiveSlide). An empty order also takes the slide off, but later. The live copy keeps the old
// slides until the order has a step again, and then the slide leaves the screen.
bool dropsLiveGroup(const QStringList &groupIds, const LiveState &live)
{
    return live.currentSlide() && !groupIds.contains(live.currentSlide()->groupId.toString(QUuid::WithoutBraces));
}

// The slides that the live item plays once it takes in `song`. Templates don't change which slides play.
QList<LiveSlide> slidesPlayed(const LiveItem &live, const Song &song)
{
    const TemplateSet templates = templateSet({});
    return (live.source ? liveItem(*live.source, song, templates, {}) : liveSong(song, live.arrangement, templates, {})).slides;
}

bool plays(const QList<LiveSlide> &slides, const SongSlide &slide)
{
    return std::any_of(slides.cbegin(), slides.cend(), [&](const LiveSlide &s) {
        return s.slide.groupId == slide.groupId && s.slide.indexInGroup == slide.indexInGroup;
    });
}

// The parts that tell two slides of a group apart: the lyrics, the text of the slide's own boxes by region id
// (#504), and the slide's own template and background. The rest of the slide's style isn't included.
struct SlideIdentity
{
    QString lyrics;
    QMap<QString, QString> boxes;
    QUuid ownTemplate;
    BackgroundRef ownBackground;

    bool operator==(const SlideIdentity &) const = default;
};

QList<SlideIdentity> groupSlides(const Song &song, const QUuid &id)
{
    QList<SlideIdentity> slides;
    if (const Group *group = song.group(id)) {
        for (qsizetype i = 0; i < group->slides.size(); ++i) {
            const QJsonObject own = slideOverrideAsShown(group->slideOverride(i));
            slides << SlideIdentity{group->slides[i], overrides::regionTexts(own), overrideTemplateId(own), overrideBackground(own)};
        }
    }
    return slides;
}

// Whether a change to a group's slides puts another slide at `place`, where followLiveSlide tracks the live
// slide. If this returns false, only the words or the look there can have changed.
bool anotherSlideTakesPlace(const QList<SlideIdentity> &before, const QList<SlideIdentity> &after, int place)
{
    const SlideIdentity was = before.value(place), now = after.value(place);
    if (was == now)
        return false;
    // The old slide moved to another place, or the new one came from another place. The count leaves out a slide
    // that is the same and in the same place.
    return before.size() != after.size() || after.count(was) >= before.count(was) || before.count(now) >= after.count(now);
}

} // namespace

QString mediaItemOnAir(const LiveState &live)
{
    const std::optional<ServiceItem> &source = live.item().source;
    if (!source || source->kind != ServiceItem::Kind::Media || LiveMark::uncoveredStateOf(live) == LiveMark::Cleared)
        return {};
    return source->id.toString(QUuid::WithoutBraces);
}

QUuid arrangementPlayed(const Song &song, const QUuid &id)
{
    for (const QUuid &wanted : {id, song.defaultArrangement}) {
        if (const Arrangement *a = wanted.isNull() ? nullptr : song.arrangement(wanted))
            return a->id;
    }
    return song.arrangements.isEmpty() ? QUuid() : song.arrangements.first().id;
}

QStringList stepGroupIds(const QList<QUuid> &order)
{
    QStringList ids;
    for (const QUuid &group : order)
        ids << group.toString(QUuid::WithoutBraces);
    return ids;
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
    on.blankStep = isBlankStep(*live);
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
    // The arrangement the live item plays once its copy of the song updates. It may be a new default (#590).
    if (edited == arrangementPlayed(songWithArrangements(arrangements), item.arrangement))
        return true;
    // An arrangement the live copy doesn't have yet falls back to the one it plays, so this returns true.
    return arrangementPlayed(item.song, edited) == arrangementPlayed(item.song, item.arrangement);
}

bool OnAir::changingItemOrder(const QString &itemId, const QStringList &groupIds) const
{
    return live && live->item().source && live->item().id() == QUuid::fromString(itemId)
           && dropsLiveGroup(groupIds, *live);
}

bool OnAir::changingDefault(const QString &id, const QString &arrangementId, const QVariantList &arrangements) const
{
    if (!live || id != songId || playsOwnOrder(live->item()))
        return false;
    const QUuid itemArrangement = live->item().arrangement, picked = QUuid::fromString(arrangementId);
    Song song = songWithArrangements(arrangements);
    if (!song.arrangement(picked))
        return false;
    const QUuid before = arrangementPlayed(song, itemArrangement);
    song.defaultArrangement = picked;
    const Arrangement *after = song.arrangement(arrangementPlayed(song, itemArrangement));
    return after && after->id != before && dropsLiveGroup(stepGroupIds(after->sequence), *live);
}

bool OnAir::changingItemArrangement(const QString &itemId, const QString &entryId, const QVariantList &arrangements) const
{
    if (!live || !live->item().source || live->item().id() != QUuid::fromString(itemId))
        return false;
    const auto entry = std::find_if(arrangements.cbegin(), arrangements.cend(), [&](const QVariant &listed) {
        return listed.toMap().value(QStringLiteral("id")).toString() == entryId;
    });
    // The Planning Center order is listed only while the item has it, so picking it does nothing.
    if (entry == arrangements.cend() || entry->toMap().value(QStringLiteral("isCustom")).toBool())
        return false;
    const QStringList groupIds = entry->toMap().value(QStringLiteral("groupIds")).toStringList();
    // "Follow song default" and Master have no arrangement id, so this finds the default, or null for Master.
    const QUuid picked = arrangementPlayed(songWithArrangements(arrangements), QUuid::fromString(entryId));
    // The live arrangement has lost all its steps, so the live copy keeps its old slides, before and after the pick.
    if (groupIds.isEmpty() && picked == arrangementPlayed(live->item().song, live->item().arrangement))
        return false;
    return dropsLiveGroup(groupIds, *live);
}

bool OnAir::changingSong(const Song &before, const Song &after) const
{
    if (!live || !live->currentSlide() || before.id != QUuid::fromString(songId))
        return false;
    const LiveItem &item = live->item();
    const SongSlide &onScreen = *live->currentSlide();
    const QList<LiveSlide> was = slidesPlayed(item, before), now = slidesPlayed(item, after);
    // A service item takes in the step at once, so the difference from the live copy counts. The live copy can be
    // older than `before`. This also applies to a song that played nothing, because its live copy kept the old
    // slides.
    // Any other library song catches up later, so only this step's changes count.
    const bool fromLiveCopy = item.source || was.isEmpty();
    if (!fromLiveCopy && !plays(was, onScreen))
        return false;   // it was leaving before this step
    if (now.isEmpty())
        return !was.isEmpty();
    if (!plays(now, onScreen))
        return true;
    const int place = onScreen.indexInGroup;
    const QList<SlideIdentity> onAir = groupSlides(item.song, onScreen.groupId), next = groupSlides(after, onScreen.groupId);
    return next.value(place) != onAir.value(place)
           && anotherSlideTakesPlace(fromLiveCopy ? onAir : groupSlides(before, onScreen.groupId), next, place);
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
    const QString media = m_live ? mediaItemOnAir(*m_live) : QString();
    if (now == m_onAir && media == m_mediaItem)
        return;
    m_onAir = now;
    m_mediaItem = media;
    emit changed();
}
