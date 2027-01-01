#include "live/liveitem.h"

#include "live/slidelabel.h"
#include "scripture/itempassage.h"
#include "service/itemorder.h"
#include "service/servicestore.h"
#include "song/songlimits.h"
#include "template/overrides.h"
#include "text/htmltext.h"

#include <QMap>

#include <algorithm>

namespace visualis {

namespace {

// Builds this service's order for a song from its Planning Center labels (ItemOrder). Adds a group to
// `song` for each blank step, so the operator can still go to it. Repeats of a blank step share one group.
QList<QUuid> customSteps(Song &song, const QUuid &itemId, const QStringList &labels)
{
    const ItemOrder order(song.groups, itemId, labels);
    QList<Group> blanks;
    for (const OrderStep &step : order.steps()) {
        if (step.isBlank() && std::ranges::find(blanks, step.groupId, &Group::id) == blanks.cend())
            blanks << Group{step.groupId, step.blankLabel, {}, {QString()}};
    }
    song.groups << blanks;
    return order.groupIds();
}

// The text goes in the "main" region, which isRequiredRegion stops a template from losing. A
// template without "main" can't hold the text.
bool holdsText(const Template &t)
{
    return t.region(kMainRegionId);
}

// Takes template `wanted` (null: the built-in) for `live`, noting a fallback in `warnings`.
const Template &takeTemplate(LiveItem &live, const TemplateSet &templates, const QUuid &wanted, QStringList &warnings)
{
    // A library song has no service item, so it uses a lyrics template.
    const TemplateKind kind = live.source ? templateKindFor(live.source->kind) : TemplateKind::Lyrics;
    const TemplateChoice choice = chooseTemplate(templates, wanted, kind);
    if (!choice.problem.isEmpty()) {
        live.templateFellBack = true;
        warnings << choice.problem;
    }
    live.tmpl = choice.tmpl;
    return live.tmpl;
}

// Takes the slide's own template `wanted` (#531) for `live` and returns the id its LiveSlide
// keeps. The id is null for the item's template. A slide whose template can't be used falls back
// to the item's template, and `warnings` notes why.
QUuid takeSlideTemplate(LiveItem &live, const TemplateSet &templates, const QUuid &wanted, QStringList &warnings)
{
    QString problem;
    const Template &t = chooseSlideTemplate(live.tmpl, templates, wanted, &problem);
    if (!problem.isEmpty()) {
        live.templateFellBack = true;
        warnings << problem;
    }
    if (t.id == live.tmpl.id)
        return {};
    live.slideTmpls.insert(t.id, t);
    return t.id;
}

// `t` with the reference region of a reading's reference template (#417), when it has one.
Template withReference(const Template &t, const std::optional<Template> &referenceTmpl)
{
    const TextRegion *reference = referenceTmpl ? referenceTmpl->region(kReferenceRegionId) : nullptr;
    if (!reference)
        return t;
    Template drawn = t;
    drawn.regions.removeIf([](const TextRegion &r) { return r.id == kReferenceRegionId; });
    drawn.regions << *reference;   // last, so it draws on top
    return drawn;
}

// The background a slide of group `group` carries (#99, #180). Precedence: the item's override,
// else the slide's override, else the group's default, else the song's, else the template's
// (#535) when `usesTemplateBackground`, else none, and then the slide leaves the live one alone.
std::optional<SlideBackground> slideBackground(const Template &t, const QJsonObject &itemOverrides,
                                               const QJsonObject &slideOverride, const Group *group, const Song &song,
                                               bool usesTemplateBackground)
{
    using Source = SlideBackground::Source;
    const std::pair<BackgroundRef, Source> layers[] = {
        {overrideBackground(itemOverrides), Source::Item},
        {overrideBackground(slideOverride), Source::Slide},
        {group ? group->defaultBackground : BackgroundRef(), Source::Group},
        {song.defaultBackground, Source::Song},
        {usesTemplateBackground ? t.background : BackgroundRef(), Source::Template},
    };
    for (const auto &[background, source] : layers) {
        if (!background.isNull())
            return SlideBackground{background, t.transitions.background, source};
    }
    return std::nullopt;
}

// A passage region and the attribution that goes with it: scripture's "main", and side by
// side's second column (#209).
const std::pair<QString, QString> kPassageAttributions[] = {
    {QStringLiteral("main"), QStringLiteral("attribution")},
    {QStringLiteral("main_2"), QStringLiteral("attribution_2")},
};

// The text of `region` on slide `s`. This is the group's region text as StyledText, if the
// group has any. Otherwise it is the slide's own plain text for "main". For a fixed-text
// region it is the slide's own text for the region (#504), else the region's own text (#397).
// A template with no region for a passage's attribution gets the attribution at the end of the
// passage (#205), so the attribution always shows.
ContentRegion contentRegion(const Template &t, const SongSlide &s, const TextRegion &region,
                            const QJsonObject &slideOverride)
{
    const QString &regionId = region.id;
    ContentRegion out;
    if (const auto it = s.regionText.constFind(regionId); it != s.regionText.cend())
        out = {*it, {}, true};
    else if (regionId == QLatin1String("main"))
        out.text = s.text;
    else if (overrides::takesSlideText(region))
        out.text = overrides::regionText(slideOverride, regionId).value_or(region.text);
    for (const auto &[passageId, attributionId] : kPassageAttributions) {
        const QString attribution = s.regionText.value(attributionId);
        if (regionId == passageId && !attribution.isEmpty() && !t.region(attributionId)) {
            const QString passage = out.styled ? out.text : out.text.toHtmlEscaped();
            out = {passage.isEmpty() ? attribution : passage + QStringLiteral("<br>") + attribution, {}, true};
        }
    }
    return out;
}

// One warning for each region that a slide of the item's song still has its own text for, but
// that the slide's template no longer has (#504). The text stays stored, so it shows again if
// the region comes back. Every slide of the song counts, not only the ones that show.
QStringList lostRegionTextWarnings(const LiveItem &live, const TemplateSet &templates)
{
    QMap<std::pair<QString, QString>, int> slidesByRegion;   // by template name and region id, sorted
    for (const Group &g : live.song.groups) {
        for (qsizetype i = 0; i < g.slides.size(); ++i) {
            const QJsonObject slideOverride = slideOverrideAsShown(g.slideOverride(i));
            const Template &t = chooseSlideTemplate(live.tmpl, templates, overrideTemplateId(slideOverride));
            for (const QString &id : overrides::regionTexts(slideOverride).keys()) {
                if (!t.region(id))
                    ++slidesByRegion[{t.name, id}];
            }
        }
    }
    QStringList out;
    for (auto it = slidesByRegion.cbegin(); it != slidesByRegion.cend(); ++it)
        out << QStringLiteral("Its template \"%1\" has no region \"%2\", so %3 text for it doesn't show.")
                   .arg(it.key().first, it.key().second,
                        it.value() == 1 ? QStringLiteral("1 slide's") : QStringLiteral("%1 slides'").arg(it.value()));
    return out;
}

// The song's credit line goes in the template's credit region (#362). The template sets
// whether it goes on the first slide that shows, the last, or both. Each of those slides uses the
// setting from the template it renders with (#531). Skipped slides don't count, so an editor
// preview that shows skipped slides puts the credit on the same slides as live does.
void placeCredit(LiveItem &live)
{
    // Only songs have a credit line. A reading or deck item gets none, whatever its song carries.
    if (live.source && live.source->kind != ServiceItem::Kind::Song)
        return;
    const QString credit = creditLine(live.song.title, live.song.credits, live.ccliLicense);
    if (credit.isEmpty())
        return;
    auto isShown = [](const LiveSlide &s) { return s.enabled; };
    const auto first = std::find_if(live.slides.begin(), live.slides.end(), isShown);
    if (first == live.slides.end())
        return;
    const auto last = std::find_if(live.slides.rbegin(), live.slides.rend(), isShown);
    if (const Template &t = live.templateOf(*first); first->content && showsCredit(t) && t.creditSlides != CreditSlides::Last)
        first->content->regions[kCreditRegionId].text = credit;
    if (const Template &t = live.templateOf(*last); last->content && showsCredit(t) && t.creditSlides != CreditSlides::First)
        last->content->regions[kCreditRegionId].text = credit;
}

// Picks a reading's reference template (#417) for `live`. It uses the template the passage names
// when that template is in `templates` and has a reference region. Otherwise the verse template's
// reference region stays, and `warnings` gets the reason.
void takeReferenceTemplate(LiveItem &live, const TemplateSet &templates, QStringList &warnings)
{
    if (!live.source || live.source->kind != ServiceItem::Kind::Scripture)
        return;
    const QUuid wanted = itempassage::referenceTemplate(live.source->passage);
    if (wanted.isNull())
        return;
    const auto found = templates.constFind(wanted);
    if (found != templates.cend() && found->region(kReferenceRegionId)) {
        live.referenceTmpl = *found;
        return;
    }
    live.templateFellBack = true;
    warnings << (found == templates.cend()
                     ? QStringLiteral("Its reference template isn't in the library, so the reference shows with its "
                                      "template's.")
                     : QStringLiteral("Its reference template \"%1\" has no reference region, so the reference shows "
                                      "with its template's.").arg(found->name));
}

// The slides with their layers, in template `wanted` or in a slide's own template (#531). A null
// `wanted` means the built-in template. Each slide gets the content with the item's overrides
// applied, then the slide's own overrides, to both the style and the transition. Each slide also
// gets the background and the credit. A reading's reference template supplies its reference
// region.
void render(LiveItem &live, const TemplateSet &templates, const QUuid &wanted, const QJsonObject &itemOverrides,
            const QString &ccliLicense, bool includeDisabled = false)
{
    live.ccliLicense = ccliLicense;
    QStringList warnings;
    takeTemplate(live, templates, wanted, warnings);
    takeReferenceTemplate(live, templates, warnings);
    QHash<QUuid, Template> drawn{{QUuid(), live.drawnTemplate()}};   // by LiveSlide::tmplId
    // A deck's slides leave the background layer alone (#345): a template's background would play
    // behind an opaque slide and show around a 4:3 one.
    const bool usesTemplateBackground = !live.source || live.source->kind != ServiceItem::Kind::Presentation;
    // A disabled slide doesn't go live, so its problems and its own template don't belong to the item (#533).
    QStringList disabledWarnings;
    for (const SongSlide &s : songSlides(live.song, live.arrangement, &live.error)) {
        const Group *group = live.song.group(s.groupId);
        QJsonObject slideOverride = group ? group->slideOverride(s.indexInGroup) : QJsonObject();
        // This is a journal or file from before the limits (#95), so the slide uses the template's.
        if (slideOverrideTooLarge(slideOverride)) {
            warnings << QStringLiteral("A slide of \"%1\" has too much style, so it shows with the template's.").arg(s.groupLabel);
            slideOverride = {};
        }
        const bool enabled = overrides::slideEnabled(slideOverride);
        const bool setAside = !includeDisabled && !enabled;   // for LiveItem::disabledSlides
        QStringList &slideWarnings = setAside ? disabledWarnings : warnings;
        QUuid tmplId;
        Template asideTemplate;
        if (setAside) {
            QString problem;
            asideTemplate = withReference(
                chooseSlideTemplate(live.tmpl, templates, overrideTemplateId(slideOverride), &problem),
                live.referenceTmpl);
        } else {
            tmplId = takeSlideTemplate(live, templates, overrideTemplateId(slideOverride), warnings);
            if (!drawn.contains(tmplId))
                drawn.insert(tmplId, withReference(live.templateOf(tmplId), live.referenceTmpl));
        }
        const Template &t = setAside ? asideTemplate : drawn[tmplId];
        for (const auto &[passageId, attributionId] : kPassageAttributions) {
            if (t.region(passageId) && !t.region(attributionId) && s.regionText.contains(attributionId))
                slideWarnings << QStringLiteral("Its template \"%1\" has no %2 region, so the attribution shows at "
                                                "the end of the text.").arg(t.name, attributionId);
        }
        // A side-by-side reading in a template with one column would lose its second
        // translation: it can't silently disappear.
        if (!t.region(QStringLiteral("main_2")) && s.regionText.contains(QStringLiteral("main_2")))
            slideWarnings << QStringLiteral("Its template \"%1\" has no main_2 region, so the second translation "
                                            "doesn't show.").arg(t.name);
        Content content;
        content.image = s.image;
        content.shape = t.shape;
        const QList<QJsonObject> layers{itemOverrides, slideOverride};
        content.transition = effectiveTransition(t.transitions.content, layers, &slideWarnings);
        for (int i = 0; i < t.regions.size(); ++i) {
            const TextRegion &region = t.regions[i];
            ContentRegion r = contentRegion(t, s, region, slideOverride);
            r.style = effectiveStyle(t, region.id, layers, &slideWarnings).value_or(region.style);
            r.order = i;
            content.regions.insert(region.id, r);
        }
        const bool isLowerThird = t.kind == TemplateKind::LowerThird;
        if (isLowerThird) {
            const std::optional<LowerThirdRoute> itemRoute = overrides::lowerThirdRoute(itemOverrides, &slideWarnings);
            const std::optional<LowerThirdRoute> slideRoute = overrides::lowerThirdRoute(slideOverride, &slideWarnings);
            content.route = slideRoute.value_or(itemRoute.value_or(t.lowerThirdRoute));
        }
        LiveSlide slide{s,
                        isLowerThird ? std::nullopt : std::optional<Content>(content),
                        isLowerThird ? std::optional<Content>(content) : std::nullopt,
                        slideBackground(t, itemOverrides, slideOverride, group, live.song,
                                        usesTemplateBackground && !isLowerThird),
                        overrides::slideNotes(slideOverride), enabled, tmplId};
        if (setAside)
            live.disabledSlides << std::pair{live.slides.size(), std::move(slide)};
        else
            live.slides << std::move(slide);
    }
    placeCredit(live);
    warnings << lostRegionTextWarnings(live, templates);
    warnings.removeDuplicates();   // an item's bad override reads the same on every slide
    live.warnings << warnings;
}

} // namespace

TemplateKind templateKindFor(ServiceItem::Kind kind)
{
    switch (kind) {
    case ServiceItem::Kind::Scripture:
        return TemplateKind::Scripture;   // a reading whose template is gone keeps its reference and attribution
    case ServiceItem::Kind::Text:
        return TemplateKind::Title;
    default:
        return TemplateKind::Lyrics;
    }
}

TemplateChoice chooseTemplate(const TemplateSet &templates, const QUuid &wanted, TemplateKind kind)
{
    const Template builtIn = builtInTemplateFor(kind);
    const QUuid id = wanted.isNull() ? builtIn.id : wanted;
    const auto found = templates.constFind(id);
    if (found != templates.cend() && holdsText(*found))
        return {*found, {}};
    return {builtIn, found == templates.cend()
                         ? QStringLiteral("Its template isn't in the library, so it shows with the built-in \"%1\" template.").arg(builtIn.name)
                         : QStringLiteral("Its template \"%1\" has no main text region, so it shows with the built-in \"%2\" template.")
                               .arg(found->name, builtIn.name)};
}

const Template &chooseSlideTemplate(const Template &itemTmpl, const TemplateSet &templates, const QUuid &wanted,
                                    QString *problem)
{
    if (wanted.isNull() || wanted == itemTmpl.id)
        return itemTmpl;
    const auto found = templates.constFind(wanted);
    if (found != templates.cend() && holdsText(*found))
        return *found;
    if (problem) {
        *problem = found == templates.cend()
            ? QStringLiteral("A slide's template isn't in the library, so it shows with the item's template.")
            : QStringLiteral("A slide's template \"%1\" has no main text region, so it shows with the item's "
                             "template.").arg(found->name);
    }
    return itemTmpl;
}

const Template &LiveItem::templateOf(const QUuid &tmplId) const
{
    const auto own = slideTmpls.constFind(tmplId);
    return own != slideTmpls.cend() ? *own : tmpl;
}

QList<Template> LiveItem::templatesUsed() const
{
    QList<Template> out{tmpl};
    if (referenceTmpl)
        out << *referenceTmpl;
    out << slideTmpls.values();
    return out;
}

Template LiveItem::drawnTemplate() const
{
    return withReference(tmpl, referenceTmpl);
}

QString ContentRegion::plainText() const
{
    return styled ? plainTextOfHtml(text) : text;
}

QVariantMap Content::regionMap() const
{
    QVariantMap out;
    for (auto it = regions.cbegin(); it != regions.cend(); ++it)
        out.insert(it.key(), QVariant::fromValue(it.value()));
    return out;
}

bool isStoredSongSlide(const LiveItem &live, const LiveSlide &s)
{
    const Group *group = live.song.group(s.slide.groupId);
    if (!group || s.slide.indexInGroup >= group->slides.size())
        return false;   // the blank slide shown for a group with no slides
    // Only a custom sequence adds blank groups, and only for lyricless labels, so most slides skip
    // the hash.
    return !live.source || live.source->customSequence.isEmpty() || !isLyricless(group->label)
           || group->id != blankStepId(live.source->id, group->label);
}

QStringList ownBoxTexts(const LiveItem &live, const LiveSlide &s)
{
    const Group *group = live.song.group(s.slide.groupId);
    const QJsonObject override = group ? group->slideOverride(s.slide.indexInGroup) : QJsonObject();
    if (override.isEmpty() || slideOverrideTooLarge(override))   // liveItem ignores one over the limit
        return {};
    struct Box {
        QRectF frame;
        QString text;
    };
    QList<Box> boxes;
    const QHash<QString, ContentRegion> drawn = s.previewContent().regions;
    for (const TextRegion &region : live.templateOf(s).regions) {
        if (region.id == kMainRegionId || !overrides::takesSlideText(region))
            continue;
        if (const std::optional<QString> text = overrides::regionText(override, region.id))
            boxes << Box{drawn.value(region.id).style.frame, *text};   // where this slide draws it
    }
    std::ranges::stable_sort(boxes, [](const Box &a, const Box &b) {
        return std::pair(a.frame.top(), a.frame.left()) < std::pair(b.frame.top(), b.frame.left());
    });
    QStringList texts;
    for (const Box &box : boxes)
        texts << box.text;
    return texts;
}

QVariantMap songSlideFields(const LiveItem &live, const LiveSlide &s, const QUuid &songId)
{
    if (songId.isNull() || !isStoredSongSlide(live, s))
        return {{"songId", QString()}, {"slideKey", QString()}, {"groupId", QString()}, {"label", QVariantMap()}};
    const auto &[groupId, index] = std::pair(s.slide.groupId, s.slide.indexInGroup);
    const QJsonObject shown = slideOverrideAsShown(live.song.group(groupId)->slideOverride(index));
    return {{"songId", songId.toString(QUuid::WithoutBraces)},
            {"slideKey", slideKey(groupId, index)},
            {"groupId", groupId.toString(QUuid::WithoutBraces)},
            {"label", toVariantMap(overrides::slideLabel(shown))}};
}

namespace {

// Returns whether `s` starts a group when it comes right after `before`. See startsGroup.
bool startsGroupAfter(const SongSlide &before, const SongSlide &s)
{
    return s.groupId != before.groupId || s.indexInGroup <= before.indexInGroup;
}

} // namespace

bool startsGroup(const QList<LiveSlide> &slides, qsizetype i)
{
    return i == 0 || startsGroupAfter(slides[i - 1].slide, slides[i].slide);
}

std::optional<SlideBackground> backgroundOrDefault(const LiveSlide &s, const BackgroundRef &serviceDefault,
                                                   const Transition &defaultTransition)
{
    if (s.background)
        return s.background;
    if (serviceDefault.isNull())
        return std::nullopt;
    return SlideBackground{serviceDefault, defaultTransition, SlideBackground::Source::Service};
}

QVariantList slideMaps(const QList<LiveSlide> &slides, bool songGroups)
{
    QVariantList list;
    int liveIndex = 0;
    const SongSlide *lastLive = nullptr;   // the last enabled slide so far
    for (const LiveSlide &l : slides) {
        const SongSlide &s = l.slide;
        // Counts only enabled slides, because the group's hot key takes the group's first enabled slide live (#533).
        const bool groupStart = songGroups && l.enabled && (!lastLive || startsGroupAfter(*lastLive, s));
        list.append(QVariantMap{{"text", s.text}, {"groupLabel", s.groupLabel}, {"groupColor", s.groupColor},
                                {"groupStart", groupStart},
                                {"content", QVariant::fromValue(l.previewContent())},
                                {"liveIndex", l.enabled ? liveIndex++ : -1}});
        if (l.enabled)
            lastLive = &s;
    }
    return list;
}

LiveItem liveSong(const Song &song, const QUuid &arrangement, const TemplateSet &templates,
                  const QString &ccliLicense, bool includeDisabled)
{
    LiveItem live;
    live.error = songLimitError(song);
    if (!live.error.isEmpty()) {
        live.song.title = song.title;   // for the refusal
        return live;
    }
    live.song = song;
    live.arrangement = arrangement;
    render(live, templates, song.defaultTemplate, {}, ccliLicense, includeDisabled);
    return live;
}

LiveItem liveItem(const ServiceItem &item, const std::optional<Song> &song, const TemplateSet &templates,
                  const QString &ccliLicense)
{
    LiveItem live;
    live.source = item;
    switch (item.kind) {
    case ServiceItem::Kind::Scripture:
    case ServiceItem::Kind::Presentation:
        // The song that ServiceList's expansion made from the passage, the song presentationSong
        // made from the deck (#345), or recovery's copy of either one.
        if (!song) {
            live.notInLibrary = item.kind == ServiceItem::Kind::Presentation;
            return live;
        }
        live.error = songLimitError(*song);
        if (!live.error.isEmpty()) {
            live.song.title = song->title;   // for the refusal
            return live;
        }
        live.song = *song;
        break;
    case ServiceItem::Kind::Song:
        if (!song) {
            live.notInLibrary = true;
            return live;
        }
        // Before matching the custom sequence, which is labels x groups (#83).
        live.error = songLimitError(*song);
        if (live.error.isEmpty() && item.customSequence.size() > songlimits::kSteps)
            live.error = limitError(QStringLiteral("steps in the sequence"), item.customSequence.size(), songlimits::kSteps);
        if (!live.error.isEmpty()) {
            live.song.title = song->title;   // for the refusal
            return live;
        }
        live.song = *song;
        // Recovery passes the song this made last time. Its order for the day is rebuilt from
        // the custom sequence; without one (a journal from before #93) the one it has stays.
        if (!item.customSequence.isEmpty())
            live.song.arrangements.removeIf([&](const Arrangement &a) { return a.id == item.id; });
        live.arrangement = item.arrangement;
        if (const QList<QUuid> custom = customSteps(live.song, item.id, item.customSequence); !custom.isEmpty()) {
            // The item's id names it: unique, and the same each time the service loads.
            live.song.arrangements << Arrangement{item.id, QStringLiteral("This service"), custom, {}};
            live.arrangement = item.id;
        }
        break;
    case ServiceItem::Kind::Media: {
        // One slide that carries the asset and no text, so the lyrics on screen stay.
        if (item.ref.isNull())   // a Planning Center media item with no file linked yet
            return live;
        live.song.title = item.title;
        QStringList warnings;
        const Template &t = takeTemplate(live, templates, overrideTemplateId(item.overrides), warnings);
        const SongSlide slide{.groupId = item.id, .groupLabel = item.title};
        const SlideBackground background{BackgroundRef::media(item.ref), t.transitions.background};
        live.slides << LiveSlide{slide, std::nullopt, std::nullopt, background};
        live.warnings << warnings;
        return live;
    }
    case ServiceItem::Kind::Text:
        live.song.title = item.title;
        live.song.groups = {Group{item.id, {}, {}, item.body.isEmpty() ? QStringList{} : QStringList{item.body}}};
        break;
    default:
        live.notInLibrary = lostFromLibrary(item);
        return live;
    }
    // The item's choice, else (for a song or scripture) the song's default.
    QUuid wanted = overrideTemplateId(item.overrides);
    if (wanted.isNull() && item.kind != ServiceItem::Kind::Text)
        wanted = live.song.defaultTemplate;
    render(live, templates, wanted, item.overrides, ccliLicense);
    return live;
}

QList<LiveSlide> shownSlides(const LiveItem &live)
{
    QList<LiveSlide> shown;
    shown.reserve(live.slides.size() + live.disabledSlides.size());
    qsizetype next = 0;   // in live.slides
    for (const auto &[before, slide] : live.disabledSlides) {
        while (next < before && next < live.slides.size())
            shown << live.slides[next++];
        shown << slide;
    }
    while (next < live.slides.size())
        shown << live.slides[next++];
    return shown;
}

} // namespace visualis
