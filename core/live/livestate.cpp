#include "livestate.h"

#include "song/slidelist.h"
#include "template/overrides.h"
#include "template/templatejson.h"

#include <QLoggingCategory>
#include <QScopedValueRollback>

#include <algorithm>
#include <utility>

namespace visualis {

namespace {

Q_LOGGING_CATEGORY(lcLive, "visualis.live")

QString liveItemKindName(const LiveItem &item)
{
    if (!item.source)
        return QStringLiteral("library");
    switch (item.source->kind) {
    case ServiceItem::Kind::Song: return QStringLiteral("song");
    case ServiceItem::Kind::Header: return QStringLiteral("header");
    case ServiceItem::Kind::Media: return QStringLiteral("media");
    case ServiceItem::Kind::Text: return QStringLiteral("text");
    case ServiceItem::Kind::Scripture: return QStringLiteral("scripture");
    case ServiceItem::Kind::Presentation: return QStringLiteral("presentation");
    case ServiceItem::Kind::Placeholder: return QStringLiteral("placeholder");
    }
    return QStringLiteral("item");
}

// Whether both are the same slide of a song or item. A repeated group's slides count as the same slide.
bool sameSlide(const SongSlide &a, const SongSlide &b)
{
    return a.groupId == b.groupId && a.indexInGroup == b.indexInGroup;
}

// The live slide was deleted or disabled: the slide that took its place in the same repeat of its
// group, counted by step, or that repeat's last slide. `fallback` if the group is gone; the caller
// clamps it.
int sameRepeatOfGroup(const SongSlide &live, int repeat, const QList<LiveSlide> &after, int fallback)
{
    int seen = -1;
    int step = -1;
    int last = fallback;
    for (int i = 0; i < after.size(); ++i) {
        const SongSlide &s = after[i].slide;
        if (s.groupId != live.groupId)
            continue;
        if (s.step != step) {
            if (seen == repeat)
                break;   // past the repeat without a later slide: keep its last
            step = s.step;
            ++seen;
        }
        last = i;
        if (seen == repeat && s.indexInGroup >= live.indexInGroup)
            return i;
    }
    return last;
}

// Where the live slide at `index` is after its song, arrangement or template changes (#189).
// The function tracks the slide by its (groupId, indexInGroup), so the audience screen doesn't jump.
// `sameSong` is false when the item was relinked to another song.
int followLiveSlide(const QList<LiveSlide> &before, int index, const QList<LiveSlide> &after, bool sameSong)
{
    if (index < 0 || index >= before.size() || before[index].slide.groupId.isNull())
        return index;
    const SongSlide &live = before[index].slide;
    const auto repeats = [&live](const QList<LiveSlide> &slides) {
        QList<int> at;
        for (int i = 0; i < slides.size(); ++i) {
            if (slides[i].slide.groupId == live.groupId && slides[i].slide.indexInGroup == live.indexInGroup)
                at << i;
        }
        return at;
    };
    const QList<int> was = repeats(before);
    const QList<int> now = repeats(after);
    if (now.isEmpty()) {
        // If the group is gone too, as when a one-slide group's slide is disabled, the slide after
        // it moved back by the group's slides before it. A relink to another song keeps the index.
        const auto groupBefore = std::count_if(before.cbegin(), before.cbegin() + index, [&live](const LiveSlide &s) {
            return s.slide.groupId == live.groupId;
        });
        return sameRepeatOfGroup(live, was.indexOf(index), after, sameSong ? index - int(groupBefore) : index);
    }
    // If the number of repeats is unchanged, as after a slide edit, a template edit or a reorder,
    // keep the same repeat by order, not the one nearest the old position (#539).
    if (now.size() == was.size())
        return now[was.indexOf(index)];
    // If a repeat was added or removed, take the nearest repeat. On a tie, take the later one,
    // which is right when a step was prepended before it.
    return *std::ranges::min_element(now, {}, [index](int i) { return std::pair(std::abs(i - index), i < index); });
}

} // namespace

LiveState::LiveState(QObject *parent)
    : QObject(parent)
    , m_stageMessage(new StageMessageState(this))
    , m_stageTimer(new StageTimerState(this))
    , m_props(new PropState(this))
{
    // A macro that changes only these still ends with one changed(), because Recovery needs it.
    const auto hold = [this] {
        if (m_batches > 0)
            m_changeHeld = true;
    };
    connect(m_stageMessage, &StageMessageState::changed, this, hold);
    connect(m_stageTimer, &StageTimerState::changed, this, hold);
    connect(m_props, &PropState::changed, this, hold);
}

bool LiveState::acceptable(const LiveItem &item)
{
    if (item.error.isEmpty())
        return true;
    emit refused(QStringLiteral("\"%1\" can't be shown: %2.").arg(item.song.title, item.error));
    return false;
}

bool LiveState::show(const LiveItem &item, int index)
{
    if (!acceptable(item))
        return false;
    const bool valid = index >= 0 && index < item.slides.size();
    enterItem(item, valid ? index : -1);
    return valid;
}

bool LiveState::isLiveSlide(const LiveItem &item, int index) const
{
    if (!item.source || item.id() != m_live.id() || !hasSlide() || index < 0)
        return false;
    // An edit or a reload can have moved the slide in its item, and a repeated group's slides share a key.
    return sameSlide(m_live.slides[m_index].slide, item.slides[index].slide)
        && followLiveSlide(m_live.slides, m_index, item.slides, item.song.id == m_live.song.id) == index;
}

void LiveState::enterItem(const LiveItem &item, int index)
{
    const bool another = !isLiveSlide(item, index);
    m_live = item;
    // A library song or a looked-up passage (#416) came from no service.
    m_liveService = itemIndex() >= 0 ? m_serviceId : QUuid();
    if (!m_liveService.isNull())
        m_itemClock.enter(*m_live.source, m_now());
    m_heldBack.clear();
    m_failedDefault = {};   // one try per item: the file may be back
    m_index = index;
    enterSlide();
    // Log only kind, title, and slide index — never lyrics, scripture verses, or body text (#355).
    const QString title = m_live.song.title.isEmpty() ? QStringLiteral("(untitled)") : m_live.song.title;
    const QString where = m_index >= 0
        ? QStringLiteral("slide %1/%2").arg(m_index + 1).arg(m_live.slides.size())
        : QStringLiteral("no slide");
    qCInfo(lcLive).noquote()
        << QStringLiteral("live [%1]: \"%2\" (%3)").arg(liveItemKindName(m_live), title, where);
    if (hasSlide())
        sendSlide(another);
    else
        sendChanged();
}

bool LiveState::restore(const LiveItem &item, int index, bool textCleared, const BackgroundLayer &background,
                        const QUuid &service, const std::optional<Content> &heldContent, const QUuid &liveService,
                        Cover cover, bool fromNoService, const std::optional<Content> &heldLowerThird,
                        bool lowerThirdCleared)
{
    if (!acceptable(item))
        return false;
    if (service != m_serviceId) {
        m_items.clear();
        m_serviceDefault = {};
        m_failedDefault = {};
    }
    m_serviceId = service;
    m_live = item;
    m_liveService = item.source && !fromNoService ? (liveService.isNull() ? service : liveService) : QUuid();
    m_heldBack.clear();
    // A Logo cover with no logo set would have nothing to press to take it down.
    m_cover = cover == Cover::Logo && m_logo.isNull() ? Cover::Black : cover;
    refreshLogo();   // a missing file leaves the Logo cover showing black
    m_index = index >= 0 && index < m_live.slides.size() ? index : -1;
    m_textCleared = textCleared;
    // A media or lower-third slide carries no text, so held content from the journal stays up;
    // a slide with its own content replaces it, and no slide clears it (takeContent).
    m_content = heldContent.value_or(Content{});
    takeContent();
    m_lowerThirdCleared = lowerThirdCleared;
    m_lowerThird = heldLowerThird.value_or(Content{});
    takeLowerThird();
    applyBackground(background);
    sendChanged();
    return true;
}

void LiveState::updateRunSettings(const ServiceItem &item)
{
    if (!m_live.source || m_live.id() != item.id)
        return;
    takeRunSettings(item);
    sendChanged();
}

void LiveState::takeRunSettings(const ServiceItem &item)
{
    // The live copy takes them too, so rendering that copy again doesn't restore the old ones.
    overrides::takeRunSettings(m_live.source->overrides, item.overrides);
    m_live.source->importSnapshot = item.importSnapshot;   // has Planning Center's length
    m_itemClock.updatePlanned(*m_live.source);
}

bool LiveState::restoreItemTiming(const LiveItemTiming &timing)
{
    if (!timing.canRestore(m_now()))
        return false;
    m_itemClock.restore(timing);
    sendChanged();
    return true;
}

void LiveState::takeService(const QUuid &id, const QList<LiveItem> &items, const BackgroundRef &defaultBackground)
{
    m_serviceId = id;
    m_items = items;
    if (defaultBackground != m_serviceDefault)
        m_failedDefault = {};   // a new choice is worth a try
    m_serviceDefault = defaultBackground;   // fills an empty layer on the next move, not now
}

void LiveState::setService(const QUuid &id, const QList<LiveItem> &items, const BackgroundRef &defaultBackground)
{
    takeService(id, items, defaultBackground);
    if (const int n = itemIndex(); n >= 0) {
        m_liveService = id;   // opened again
        replaceLive(m_items[n]);   // its song or template may have changed
    }
    // The item whose time is running may not be the live one, for example while a library song is up.
    for (const LiveItem &item : std::as_const(m_items)) {
        if (item.source)
            m_itemClock.updatePlanned(*item.source);
    }
    sendChanged();
}

void LiveState::reloadService(const QUuid &id, const QList<LiveItem> &items, const BackgroundRef &defaultBackground)
{
    takeService(id, items, defaultBackground);
    sendChanged();   // where Next goes may have moved
}

bool LiveState::update(const LiveItem &item)
{
    // A service item by its id, a library song by its song's.
    const bool live = m_live.source ? item.id() == m_live.id()
                                    : !item.source && !item.song.id.isNull() && item.song.id == m_live.song.id;
    if (!live)
        return false;
    replaceLive(item);
    sendChanged();
    return true;
}

// Why `next`, the live item as it is now, can't replace the copy on screen.
static QString whyHeldBack(const LiveItem &live, const LiveItem &next)
{
    if (!next.error.isEmpty())
        return next.error;
    if (live.source && live.source->kind == ServiceItem::Kind::Media)
        return QStringLiteral("it has no file");   // the operator cleared it (#622)
    if (next.song.groups.isEmpty())
        return QStringLiteral("its song is gone");
    return QStringLiteral("this arrangement has no slides");
}

void LiveState::replaceLive(const LiveItem &item)
{
    if (!item.error.isEmpty() || (item.slides.isEmpty() && !m_live.slides.isEmpty())) {
        m_heldBack = QStringLiteral("\"%1\" can't be shown as it is now (%2), so the audience still sees it as it was.")
                         .arg(m_live.song.title, whyHeldBack(m_live, item));
        if (m_live.source && item.source)   // these change nothing on screen
            takeRunSettings(*item.source);
        return;
    }
    const LiveSlide *prevLiveSlide = currentLiveSlide();
    const bool prevHadContent = prevLiveSlide && prevLiveSlide->content.has_value();
    const bool prevHadLowerThird = prevLiveSlide && prevLiveSlide->lowerThird.has_value();
    m_index = followLiveSlide(m_live.slides, m_index, item.slides, item.song.id == m_live.song.id);
    m_live = item;
    m_heldBack.clear();
    if (m_index >= m_live.slides.size())
        m_index = int(m_live.slides.size()) - 1;
    // If switching the live item's template moved this slide between content and lower third,
    // vacate the old layer and carry its visibility over so the slide stays on screen.
    const LiveSlide *nowLiveSlide = currentLiveSlide();
    if (prevHadContent && nowLiveSlide && !nowLiveSlide->content && nowLiveSlide->lowerThird) {
        m_content = Content{};
        m_lowerThirdCleared = m_textCleared;
    }
    if (prevHadLowerThird && nowLiveSlide && !nowLiveSlide->lowerThird && nowLiveSlide->content) {
        m_lowerThird = Content{};
        m_textCleared = m_lowerThirdCleared;
    }
    takeContent();   // the background changes only on moves
    takeLowerThird();
}

LiveState::Origin LiveState::origin() const
{
    if (m_live.source)
        return fromNoService() ? Origin::Passage : Origin::Service;
    return hasSlide() ? Origin::Library : Origin::Nowhere;
}

int LiveState::itemIndex() const
{
    if (!m_live.source)
        return -1;
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].id() == m_live.id())
            return i;
    }
    return -1;
}

bool LiveState::goToItem(int n, int slide)
{
    if (n < 0 || n >= m_items.size())
        return false;
    const int count = int(m_items[n].slides.size());
    if (slide == -1)
        slide = count - 1;
    if (slide < 0 || slide >= count)
        return false;
    showItem(n, slide);
    return true;
}

bool LiveState::goToServiceItem(const QUuid &id, const QList<LiveItem> &items,
                                const BackgroundRef &defaultBackground, int n, int slide)
{
    if (n < 0 || n >= items.size())
        return false;
    const int count = int(items[n].slides.size());
    if (slide == -1)
        slide = count - 1;
    if (slide < 0 || slide >= count)
        return false;
    takeService(id, items, defaultBackground);
    showItem(n, slide);
    return true;
}

void LiveState::showItem(int n, int slide)
{
    enterItem(m_items[n], slide);
}

bool LiveState::next()
{
    const std::optional<Step> step = nextStep();
    if (step)
        take(*step);
    return step.has_value();
}

bool LiveState::takeAutoStep(SlideAdvance::Then then)
{
    const std::optional<Step> step = resolveAutoStep(then);
    if (!step)
        return false;
    const QScopedValueRollback stepping(m_inAutoStep, true);
    take(*step);
    return true;
}

void LiveState::take(const Step &step)
{
    if (step.inLiveItem)
        moveTo(step.slide);
    else
        showItem(step.item, step.slide);
}

bool LiveState::previous()
{
    if (m_index > 0)
        return moveTo(m_index - 1);
    for (int i = itemIndex() - 1; i >= 0; --i) {
        if (!m_items[i].slides.isEmpty()) {
            showItem(i, int(m_items[i].slides.size()) - 1);
            return true;
        }
    }
    return false;
}

bool LiveState::goToSlide(int n)
{
    return n >= 0 && n < m_live.slides.size() && moveTo(n);
}

bool LiveState::moveTo(int n)
{
    const bool another = n != m_index;
    m_index = n;
    enterSlide();
    sendSlide(another);
    return true;
}

void LiveState::takeContent()
{
    const LiveSlide *s = currentLiveSlide();
    m_content = s ? contentAfter(*s) : Content{};
    if (s && s->content)
        m_content.song = layerSong();
}

std::optional<LayerSong> LiveState::layerSong() const
{
    const Song &song = m_live.song;
    if (song.id.isNull() || (m_live.source && m_live.source->kind != ServiceItem::Kind::Song))
        return std::nullopt;
    return LayerSong{song.id, m_liveService, song.title, song.credits.authors, song.credits.ccliNumber};
}

void LiveState::takeLowerThird()
{
    const LiveSlide *s = currentLiveSlide();
    if (s && s->lowerThird) {
        m_lowerThird = *s->lowerThird;
        m_lowerThird.song = layerSong();
    }
}

Content LiveState::contentAfter(const LiveSlide &s) const
{
    return s.content ? *s.content : m_content;
}

bool LiveState::keepsTextCleared(const LiveSlide &s) const
{
    return m_textCleared && !s.content;
}

std::optional<SlideBackground> LiveState::backgroundFor(const LiveSlide &s, const LiveItem &item,
                                                        const BackgroundRef &failedDefault) const
{
    // Lower-third slides are overlays, so they don't pull in the service's default background.
    if (s.lowerThird)
        return s.background;
    // The service's default goes up only on an empty background layer. If it fails to go up in an
    // item, this code doesn't try it again in that item.
    if (!m_background.background.isNull() || m_serviceDefault == failedDefault)
        return s.background;
    return backgroundOrDefault(s, m_serviceDefault, item.templateOf(s).transitions.background);
}

std::optional<Content> LiveState::heldContent() const
{
    const LiveSlide *s = currentLiveSlide();
    if (!s || s->content || m_content.regions.isEmpty())
        return std::nullopt;
    return m_content;
}

std::optional<Content> LiveState::heldLowerThird() const
{
    const LiveSlide *s = currentLiveSlide();
    if ((s && s->lowerThird) || m_lowerThird.regions.isEmpty())
        return std::nullopt;
    return m_lowerThird;
}

void LiveState::enterSlide()
{
    m_cover = Cover::None;   // a slide taken live is what the operator wants seen
    const LiveSlide *s = currentLiveSlide();
    takeContent();
    m_textCleared = s && keepsTextCleared(*s);   // the text shown changed, unless a media or lower-third slide left it
    takeLowerThird();
    if (s && s->lowerThird)
        m_lowerThirdCleared = false;
    if (!s)
        return;
    const std::optional<SlideBackground> b =
        m_inAutoStep ? s->background : backgroundFor(*s, m_live, m_failedDefault);
    if (b)
        takeBackground(b->background, b->transition);
}

bool LiveState::goToGroupWithHotKey(const QString &letter)
{
    const QString key = normalizedHotKey(letter);
    if (key.isEmpty())
        return false;
    QList<int> starts;
    for (int i = 0; i < m_live.slides.size(); ++i) {
        if (startsGroup(m_live.slides, i) && m_groups.hotKey(m_live.slides[i].slide.groupLabel) == key)
            starts.append(i);
    }
    if (starts.isEmpty())
        return false;
    for (int i : starts) {
        if (i > m_index)
            return moveTo(i);
    }
    return moveTo(starts.first());
}

bool LiveState::goToSongSlide(const SongSlideRef &slide)
{
    // The first slide of `item` that is `slide`, searching from the index after `after` and
    // wrapping round, so the slide at `after` is checked last; -1 for none.
    const auto find = [&](const LiveItem &item, int after) {
        const int count = int(item.slides.size());
        if (item.song.id != slide.song || slide.song.isNull())
            return -1;
        for (int k = 1; k <= count; ++k) {
            const int i = (after + k) % count;
            const SongSlide &s = item.slides[i].slide;
            if (s.groupId == slide.group && s.indexInGroup == slide.index)
                return i;
        }
        return -1;
    };
    if (const int s = find(m_live, m_index); s >= 0)
        return goToSlide(s);
    const int liveItem = itemIndex();
    for (int k = 1; k <= m_items.size(); ++k) {
        const int n = int((liveItem + k) % m_items.size());
        if (n == liveItem)
            continue;
        if (const int s = find(m_items[n], -1); s >= 0)
            return goToItem(n, s);
    }
    return false;
}

void LiveState::showBackground()
{
    if (!m_background.cleared)
        return;
    m_background.cleared = false;
    m_background.forceFade = false;
    m_background.shownAgain = true;
    sendChanged();
}

bool LiveState::fadeBackground()
{
    if (m_background.background.isNull())
        return false;
    m_background.cleared = !m_background.cleared;
    m_background.forceFade = true;
    m_background.shownAgain = !m_background.cleared;
    sendChanged();
    return true;
}

bool LiveState::toggleBackgroundPaused()
{
    if (m_background.background.isNull())
        return false;
    m_background.paused = !m_background.paused;
    sendChanged();
    return true;
}

bool LiveState::toggleBackgroundMuted()
{
    const QUuid asset = m_background.background.mediaAsset();
    if (asset.isNull() || asset != m_showing)   // a color has no sound
        return false;
    m_background.muted = !m_background.muted.value_or(m_showingLoops);
    sendChanged();
    return true;
}

MediaCheck LiveState::checkMedia(const QUuid &asset) const
{
    if (m_check)
        return m_check(asset);
    MediaCheck ok;
    ok.status = MediaStatus::Ok;
    return ok;
}

bool LiveState::applyBackground(const BackgroundLayer &layer)
{
    // A spun-down external drive can make this stat take seconds, holding up the operator
    // window and the outputs. Media lives in the library folder, normally on the internal disk.
    if (const QUuid asset = layer.background.mediaAsset(); !asset.isNull()) {   // a color has no file
        if (const MediaCheck c = checkMedia(asset); !c.ok()) {
            m_backgroundAlert = c.message;
            return false;
        }
    }
    m_background = layer;
    m_backgroundAlert.clear();
    return true;
}

bool LiveState::takeBackground(const BackgroundRef &background, const Transition &transition, const QUuid &playlist)
{
    // Only a media asset can be from a playlist.
    const QUuid from = background.mediaAsset().isNull() ? QUuid() : playlist;
    if (background == m_background.background) {
        // Already live: no restart and no new transition, but a cleared one comes back.
        m_background.cleared = false;
        m_background.forceFade = false;
        m_background.playlist = from;
        m_backgroundAlert.clear();
        return true;
    }
    BackgroundLayer layer{background, false, transition};
    layer.playlist = from;
    return applyBackground(layer);
}

bool LiveState::setBackground(const BackgroundRef &background, const Transition &transition, const QUuid &playlist)
{
    // Emits only on a change someone can see: the layer, or the alert.
    const BackgroundLayer before = m_background;
    const QString alertBefore = m_backgroundAlert;
    const bool shown = takeBackground(background, transition, playlist);
    if (m_background != before || m_backgroundAlert != alertBefore)
        sendChanged();
    return shown;
}

void LiveState::backgroundFailed(const QUuid &asset, const BackgroundLayer &showing, const QString &why)
{
    if (asset.isNull() || asset != m_background.background.mediaAsset())
        return;
    if (BackgroundRef::media(asset) == m_serviceDefault)
        m_failedDefault = m_serviceDefault;   // or every move would load it again
    m_background = showing;
    m_backgroundAlert = why;
    sendChanged();
}

void LiveState::backgroundEnded(const QUuid &asset)
{
    if (asset.isNull() || asset != m_background.background.mediaAsset() || m_background.paused)
        return;
    m_background.paused = true;
    sendChanged();
}

void LiveState::backgroundShowing(const QUuid &asset, bool loops)
{
    m_showing = asset;
    m_showingLoops = loops;
}

void LiveState::restoreBackground(const BackgroundLayer &layer)
{
    applyBackground(layer);
    sendChanged();
}

bool LiveState::pickBackground(const QString &id, const QString &playlist)
{
    const std::optional<BackgroundRef> background = parseBackground(id);
    if (!background || !setBackground(*background, pickTransition(), QUuid::fromString(playlist)))
        return false;
    emit backgroundPicked();
    return true;
}

const Transition &LiveState::pickTransition() const
{
    const LiveSlide *s = currentLiveSlide();
    return (s ? m_live.templateOf(*s) : m_live.tmpl).transitions.background;
}

bool LiveState::advanceBackground(const QUuid &asset)
{
    BackgroundLayer next{BackgroundRef::media(asset), m_background.cleared, pickTransition()};
    next.playlist = m_background.playlist;
    const bool shown = applyBackground(next);
    sendChanged();
    return shown;
}

Transition &LiveState::rememberedTransition(Layer layer)
{
    return layer == Layer::Content ? m_operator.content : m_operator.background;
}

const Transition &LiveState::rememberedTransition(Layer layer) const
{
    return layer == Layer::Content ? m_operator.content : m_operator.background;
}

void LiveState::rememberOperatorTransition(Layer layer, const Transition &transition, bool on)
{
    if (rememberedTransition(layer) == transition && m_operatorOn[int(layer)] == on)
        return;
    rememberedTransition(layer) = transition;
    m_operatorOn[int(layer)] = on;
    emit operatorTransitionsChanged();
}

void LiveState::setOperatorTransition(Layer layer, const std::optional<Transition> &transition)
{
    rememberOperatorTransition(layer, transition.value_or(rememberedTransition(layer)), transition.has_value());
}

std::optional<Transition> LiveState::operatorTransition(Layer layer) const
{
    if (!m_operatorOn[int(layer)])
        return std::nullopt;
    return rememberedTransition(layer);
}

bool LiveState::setOperatorTransition(const QString &layer, const QVariantMap &change)
{
    const Transition *remembered = m_operator.layer(layer);
    if (!remembered)
        return false;
    const Layer l = remembered == &m_operator.content ? Layer::Content : Layer::Background;
    QJsonObject json = QJsonObject::fromVariantMap(change);
    const bool letGo = json.value("kind") == QJsonValue(QString());   // "" isn't a kind
    if (letGo)
        json.remove("kind");
    QStringList warnings;
    const Transition next = applyTransition(*remembered, json, layer, &warnings);
    if (!warnings.isEmpty())
        return false;
    rememberOperatorTransition(l, next, !letGo && (json.contains("kind") || m_operatorOn[int(l)]));
    return true;
}

QVariantMap LiveState::operatorTransitionsMap() const
{
    QVariantMap map;
    for (const Layer l : {Layer::Content, Layer::Background}) {
        const Transition &t = rememberedTransition(l);
        const bool on = m_operatorOn[int(l)];
        map.insert(l == Layer::Content ? QStringLiteral("content") : QStringLiteral("background"),
                   QVariantMap{{"kind", on ? t.kindName() : QString()}, {"ms", t.ms}, {"text", on ? transitionText(t) : QString()}});
    }
    return map;
}

Content LiveState::content() const
{
    Content c = m_content;
    if (const std::optional<Transition> t = operatorTransition(Layer::Content))
        c.transition = *t;
    return c;
}

BackgroundLayer LiveState::background() const
{
    BackgroundLayer b = m_background;
    if (const std::optional<Transition> t = operatorTransition(Layer::Background))
        b.transition = *t;
    return b;
}

int LiveState::maxTransitionMs()
{
    return templatelimits::kMaxTransitionMs;
}

void LiveState::clearText()
{
    if (m_textCleared)
        return;
    m_textCleared = true;
    sendChanged();
}

void LiveState::clearBackground()
{
    if (m_background.cleared)
        return;
    m_background.cleared = true;
    m_background.forceFade = false;
    m_background.shownAgain = false;
    sendChanged();
}

void LiveState::clearLowerThird()
{
    if (m_lowerThirdCleared)
        return;
    m_lowerThirdCleared = true;
    sendChanged();
}

void LiveState::clearAll()
{
    m_props->clear();
    if (!m_textCleared || !m_background.cleared || !m_lowerThirdCleared || m_cover != Cover::None) {
        m_cover = Cover::None;
        m_textCleared = true;
        m_lowerThirdCleared = true;
        if (!m_background.cleared)
            m_background.forceFade = false;
        m_background.cleared = true;
        m_background.shownAgain = false;
        sendChanged();
    }
    emit allCleared();
}

bool LiveState::goToBlack()
{
    return setCover(m_cover == Cover::Black ? Cover::None : Cover::Black);
}

bool LiveState::goToLogo()
{
    return setCover(m_cover == Cover::Logo ? Cover::None : Cover::Logo);
}

bool LiveState::setCover(Cover cover)
{
    if (cover == m_cover || (cover == Cover::Logo && m_logo.isNull()))
        return false;
    if (cover == Cover::Logo)
        refreshLogo();   // the file may have gone since the last check
    m_cover = cover;
    sendChanged();
    return true;
}

bool LiveState::refreshLogo()
{
    QUrl source;
    QString alert;
    if (!m_logo.isNull()) {
        const MediaCheck c = checkMedia(m_logo);
        if (!c.ok())
            alert = c.message;
        else if (!c.path.isEmpty())
            source = QUrl::fromLocalFile(c.path);
    }
    if (source == m_logoSource && alert == m_logoAlert)
        return false;
    m_logoSource = source;
    m_logoAlert = alert;
    return true;
}

void LiveState::setLogo(const QUuid &asset)
{
    if (asset == m_logo)
        return;
    m_logo = asset;
    refreshLogo();
    if (m_cover == Cover::Logo && m_logo.isNull())
        m_cover = Cover::Black;
    sendChanged();
}

void LiveState::recheckLogo()
{
    if (refreshLogo())
        sendChanged();
}

const LiveSlide *LiveState::currentLiveSlide() const
{
    return m_index >= 0 && m_index < m_live.slides.size() ? &m_live.slides[m_index] : nullptr;
}

const SongSlide *LiveState::currentSlide() const
{
    const LiveSlide *s = currentLiveSlide();
    return s ? &s->slide : nullptr;
}

QString LiveState::slideKey() const
{
    // A text, reading or media item's slide carries its item id as its group id, with no song.
    const SongSlide *s = currentSlide();
    return s && !m_live.song.id.isNull() && !s->groupId.isNull() ? visualis::slideKey(s->groupId, s->indexInGroup)
                                                                  : QString();
}

bool LiveState::isOnAir(const QString &songId, const QString &slideKey) const
{
    return !songId.isEmpty() && !slideKey.isEmpty() && songId == this->songId() && slideKey == this->slideKey();
}

std::optional<std::pair<int, int>> LiveState::placeInLiveGroup(const QString &songId, const QString &slideKey) const
{
    const SongSlide *live = currentSlide();
    const qsizetype slash = slideKey.indexOf(QLatin1Char('/'));
    if (!live || this->slideKey().isEmpty() || slash < 0 || songId != this->songId()
        || QStringView(slideKey).left(slash) != live->groupId.toString(QUuid::WithoutBraces))
        return std::nullopt;
    bool ok = false;
    const int index = QStringView(slideKey).mid(slash + 1).toInt(&ok);
    return ok ? std::optional(std::pair{index, live->indexInGroup}) : std::nullopt;
}

bool LiveState::removingChangesAir(const QString &songId, const QString &slideKey) const
{
    const auto place = placeInLiveGroup(songId, slideKey);
    return place && place->first <= place->second;
}

bool LiveState::insertingAfterChangesAir(const QString &songId, const QString &slideKey) const
{
    const auto place = placeInLiveGroup(songId, slideKey);
    return place && place->first < place->second;
}

QString LiveState::currentText() const
{
    return m_content.regions.value(QStringLiteral("main")).plainText();
}

QString LiveState::currentNotes() const
{
    const LiveSlide *s = currentLiveSlide();
    return s ? s->notes : QString();
}

QString LiveState::groupLabel() const
{
    const SongSlide *s = currentSlide();
    return s ? s->groupLabel : QString();
}

QString LiveState::groupColor() const
{
    const SongSlide *s = currentSlide();
    return s ? s->groupColor : QString();
}

} // namespace visualis
