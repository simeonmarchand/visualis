#pragma once

#include "service/service.h"
#include "song/slidelist.h"
#include "song/song.h"
#include "template/template.h"

#include <QHash>
#include <QMap>
#include <QObject>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <optional>

namespace visualis {

// A service item as LiveState steps through it. Everything that shows becomes a song, so
// the outputs, the journal, and recovery handle one shape:
//  - a song item is its song, with this service's arrangement, or its custom sequence
//    (Planning Center's order for the day, matched to groups by label) added as an
//    arrangement of its own, with a blank group for each lyric-less step the song has no
//    group for (Intro, Ending);
//  - a text item is a one-slide song titled as the item (an empty body is a blank slide);
//  - a scripture item is the song ServiceList's expansion made from its passage (#205), one
//    group per slide, rendered as a song item is;
//  - a media item is one slide titled as the item, carrying its asset as the background and
//    no text (#99); one with no asset yet (from Planning Center) has no slides;
//  - a presentation item is the song that presentationSong made from its deck (#345), with
//    one slide per rendered image, the image in the slide's content, and no text;
//  - a song or presentation item given no song, because the library doesn't have it, has no slides;
//  - headers, placeholders, and kinds that can't show yet have no slides, and Next and
//    Previous skip them;
//  - a song over the size limits (songlimits.h) has no slides either, and `error` says why.
// One region of a slide's content: its text and its style with overrides applied.
struct ContentRegion {
    Q_GADGET
    Q_PROPERTY(QString text MEMBER text)
    Q_PROPERTY(visualis::RegionStyle style MEMBER style)
    Q_PROPERTY(bool styled MEMBER styled)
    Q_PROPERTY(int order MEMBER order)

public:
    // Whether the outputs scroll the text (#599). Styled text, such as a passage, never scrolls, whatever its style sets.
    bool scrolls() const { return style.scroll.enabled() && !styled && !text.trimmed().isEmpty(); }
    // The words without markup, for a view that draws plain text, such as the stage (#639).
    QString plainText() const;

    QString text;
    RegionStyle style;
    bool styled = false;   // `text` is Qt StyledText (Group::regionText); otherwise plain
    int order = 0;         // the region's place in its template's list; higher draws on top (#397)

    bool operator==(const ContentRegion &) const = default;
};

// The song whose lyrics a live layer shows, with its details as they were when it went live (#378).
struct LayerSong {
    QUuid id;
    QUuid service;   // the service it went live from; null for none
    QString title;
    QString authors;
    QString ccliNumber;

    bool operator==(const LayerSong &) const = default;
};

// A slide's text layer (GLOSSARY.md "Content layer"): every region of the item's template,
// by region id, with the slide's text in "main", and its group's region text or a fixed-text
// region's text in the others, which is the slide's own (#504) or else the template's. The
// presentation slide's image draws under the regions. The transition is the one the slide
// changes with.
struct Content {
    Q_GADGET
    // For QML: content.regions.main.style.fontFamily.
    Q_PROPERTY(QVariantMap regions READ regionMap)
    Q_PROPERTY(QUrl image READ imageUrl)
    Q_PROPERTY(visualis::Transition transition MEMBER transition)
    Q_PROPERTY(QString route READ routeName)
    Q_PROPERTY(bool showsOnMain READ showsOnMain)
    Q_PROPERTY(bool showsOnLivestream READ showsOnLivestream)
    Q_PROPERTY(bool scrolls READ scrolls)
    Q_PROPERTY(double aspect READ aspect)

public:
    QHash<QString, ContentRegion> regions;
    // The shape of the slide's template (#603). The regions are drawn in the middle of the output at this shape.
    // It is null when the regions fill the output. A lower third's regions always do.
    TemplateShape shape;
    // A presentation slide's image (#345), as an absolute path in the media folder. Empty when
    // there is none.
    QString image;
    Transition transition;
    // Which outputs draw this content when it lives on the lower-third layer (#387).
    LowerThirdRoute route = LowerThirdRoute::Both;
    // LiveState sets this on its text and lower-third layers when a song's slide fills them. A
    // slide's own content never has it.
    std::optional<LayerSong> song;

    bool operator==(const Content &) const = default;

    QVariantMap regionMap() const;
    QUrl imageUrl() const { return image.isEmpty() ? QUrl() : QUrl::fromLocalFile(image); }
    QString routeName() const { return lowerThirdRouteName(route); }
    bool showsOnMain() const { return routesToMain(route); }
    bool showsOnLivestream() const { return routesToLivestream(route); }
    // The shape's width divided by its height, or 0 when the shape is null.
    double aspect() const { return shape.aspect(); }
    Q_INVOKABLE double aspectOn(double outputAspect) const { return shape.aspectOn(outputAspect); }
    // Whether any region's text scrolls.
    bool scrolls() const { return std::ranges::any_of(regions, &ContentRegion::scrolls); }
};

// The live background (GLOSSARY.md "Background layer"). It holds a media asset or a solid color
// (#399), whether it's cleared, and the transition it went live with. Clearing and showing it use
// that transition too (#98).
struct BackgroundLayer {
    BackgroundRef background;   // null: no background
    bool cleared = false;
    Transition transition = Transitions{}.background;
    bool paused = false;      // its video holds its frame (#361); a new background plays
    bool forceFade = false;   // the last clear or show was fade_background: it fades even if the transition cuts
    // True if Show Background or fade_background, not a pick, brought the layer back after its last clear
    // (#605). Never true while it's cleared. While a background loads, only a Show brings back the old one.
    bool shownAgain = false;
    // The operator's mute for its video (#506). When unset, the video is muted if it loops.
    std::optional<bool> muted;
    // The media playlist the operator started the background from (#574). The background moves through
    // it by itself. Null for a background that isn't from a playlist.
    QUuid playlist;

    bool operator==(const BackgroundLayer &) const = default;
};

// The background a slide carries (#99). It holds a media asset or a solid color (#399), and the
// transition it changes with, which is the template's background transition.
struct SlideBackground {
    // Where the background was set, in slideBackground's order. Service is the service's default,
    // which backgroundOrDefault fills in. A media item's own asset is Item.
    enum class Source { Item, Slide, Group, Song, Template, Service };

    BackgroundRef background;
    Transition transition;
    Source source = Source::Item;

    // Set on the slide itself or on its service item, not inherited from its group, song or
    // template. Show mode's tiles draw only these backgrounds (#513).
    bool own() const { return source <= Source::Slide; }
    // Set on the slide or its group, so somebody chose it for this part of the song (#633).
    bool fromSlideOrGroup() const { return source == Source::Slide || source == Source::Group; }

    bool operator==(const SlideBackground &) const = default;
};

// A slide as it will show (GLOSSARY.md "LiveSlide"): its place in the song plus the layers
// it carries. A slide changes only the layers it carries (plan 5.2).
struct LiveSlide {
    SongSlide slide;
    std::optional<Content> content;              // none: it leaves the text alone (a media or lower-third item)
    std::optional<Content> lowerThird;           // set for a lower-third template (#385); leaves content alone
    std::optional<SlideBackground> background;   // none: it leaves the background alone
    QString notes;                               // per-slide stage display notes (#180)
    bool enabled = true;                         // false on a disabled slide (#180)
    // The slide's own template (#531), from its overrides. Null when the slide renders with the
    // item's template.
    QUuid tmplId;

    // What a preview tile or editor draws for this slide: its content layer, or its lower-third layer.
    Content previewContent() const { return content ? *content : lowerThird.value_or(Content()); }

    bool operator==(const LiveSlide &) const = default;
};

struct LiveItem {
    // The service item it came from, overrides and all; none for a song taken live from the library.
    std::optional<ServiceItem> source;
    Song song;
    QUuid arrangement;
    QList<LiveSlide> slides;
    // The song's disabled slides, which Show mode lists dimmed (#533). They don't go live. Each one
    // goes before `slides[first]`, or after the last slide. Their own templates aren't in
    // `slideTmpls`, and their `tmplId` is null. Their problems aren't in `warnings`. The journal
    // doesn't keep their own templates, so after crash recovery they show in the item's template
    // until the item renders again. This list is empty when liveSong's includeDisabled puts them in
    // `slides`.
    QList<std::pair<qsizetype, LiveSlide>> disabledSlides;
    QString error;
    Template tmpl;                 // the template it renders with, kept for the journal
    // The slides' own templates (#531), by id. A slide whose `tmplId` names one renders with it
    // instead of `tmpl`.
    QMap<QUuid, Template> slideTmpls;
    // The reading's reference template (#417), if one draws its reference. The journal stores it
    // unless it's a built-in.
    std::optional<Template> referenceTmpl;
    QString ccliLicense;           // the license its credit line shows (#362), kept for the journal
    bool templateFellBack = false; // the one it asked for wasn't available
    // It shows nothing because its song or presentation isn't in the library (#528). This is true
    // for a song or presentation item given no song, and for a placeholder that lostFromLibrary
    // says a deleted song or presentation left.
    bool notInLibrary = false;
    // What went wrong rendering it (a missing template, bad override values), each once,
    // for the operator. The item still shows.
    QStringList warnings;

    bool operator==(const LiveItem &) const = default;

    QUuid id() const { return source ? source->id : QUuid(); }   // the service item's
    QUuid templateId() const { return tmpl.id; }
    // The template a slide renders with. That's the one `slideTmpls` holds for its `tmplId` (#531),
    // else `tmpl`.
    const Template &templateOf(const QUuid &tmplId) const;
    const Template &templateOf(const LiveSlide &s) const { return templateOf(s.tmplId); }
    // Every template its slides render with: `tmpl`, `referenceTmpl` and `slideTmpls`. The journal
    // keeps them for recovery.
    QList<Template> templatesUsed() const;
    // The template the item's slides draw with. It is `tmpl`, except that a reading takes its
    // reference region from `referenceTmpl` when it has one.
    Template drawnTemplate() const;
};

// Whether `s` is one of the stored song's slides in `live`, which the song editor can change. A
// blank step that the item's custom sequence adds (a Planning Center Intro) isn't, and neither is
// the blank slide shown for a group with no slides.
bool isStoredSongSlide(const LiveItem &live, const LiveSlide &s);

// Returns the slide's own text in each box added to its template (#504), in reading order. Such a box often
// has the song's second language. This leaves out the template's own text, because it isn't part of the song.
QStringList ownBoxTexts(const LiveItem &live, const LiveSlide &s);

// The fields that an operator's tile needs to act on `s`, one of the slides in `live`. The caller adds
// them to the tile's slideMaps() entry. They are songId, slideKey, groupId and `label`, the slide label
// (#405) as {id, name}. All are empty unless `s` is one of the slides of stored song `songId`. LiveSlide
// doesn't have the label, because no output shows it.
QVariantMap songSlideFields(const LiveItem &live, const LiveSlide &s, const QUuid &songId);

// Whether slides[i] starts a group. A slide starts a group if it is the first slide, if its
// group differs from the previous slide's, or if it begins a repeat of the group before it.
// Skipped slides aren't in `slides`, so a group can start at its second slide.
bool startsGroup(const QList<LiveSlide> &slides, qsizetype i);

// Returns the background that slide `s` shows on an output with no background up. That is the
// slide's own background, else the service's default `serviceDefault` with `defaultTransition`.
// A null `serviceDefault` means the service has no default. When neither exists, the layer stays
// as it is.
std::optional<SlideBackground> backgroundOrDefault(const LiveSlide &s, const BackgroundRef &serviceDefault,
                                                   const Transition &defaultTransition);

// Slide data for QML's slide grids and previews. Each slide has its text, group label and
// color, content, `groupStart` and `liveIndex`. `liveIndex` is the slide's index among the enabled
// slides, as goto_slide counts them, or -1 when the slide is disabled (#533). `groupStart` marks
// the tile where the grid shows the group's hot key. It follows startsGroup's rule but counts only
// enabled slides, because the hot key takes the group's first enabled slide live. It's set only for
// `songGroups`. Scripture and media groups take their names from the reading or the file. The
// editors show every slide of those groups, skipped ones included, so their group starts differ
// from the live ones.
QVariantList slideMaps(const QList<LiveSlide> &slides, bool songGroups);

// The kind of template an item of `kind` draws with and its Template menu lists. Scripture
// for a reading, Title for a text item (#363), and Lyrics for any other kind.
TemplateKind templateKindFor(ServiceItem::Kind kind);

// The template an item with template `wanted` (null: the built-in for `kind`) renders with:
// that one, or the built-in for `kind` when it isn't in `templates` or has no "main" region
// to hold the text, with `problem` saying why for the operator.
TemplateChoice chooseTemplate(const TemplateSet &templates, const QUuid &wanted,
                              TemplateKind kind = TemplateKind::Lyrics);

// Returns the template that a slide renders with when its overrides pick `wanted` (#531) and its
// item renders with `itemTmpl`. The result is `wanted` when `templates` has it and it has a "main"
// region to hold the text, else `itemTmpl`. When the slide can't use its pick, `problem` gets the
// reason. The result points to `itemTmpl` or into `templates`.
const Template &chooseSlideTemplate(const Template &itemTmpl, const TemplateSet &templates, const QUuid &wanted,
                                    QString *problem = nullptr);

// `song` is the item's song from the library, for song items; without it a song item has
// no slides. `templates` must include the built-ins (templateSet()).
// A slide whose overrides pick a template (#531) renders with it instead of the item's template.
// A picked template that's missing or has no "main" region falls back to the item's template, with
// a warning. The style, transitions, background and credit all come from that slide's template.
// Each slide's background (#99, #180), resolved here so LiveState only applies it: the item's
// override, else the slide's override, else its group's default, else the song's, else the
// template's (#535; not for a presentation item), else none, with the template's background
// transition and where it was set.
// A media item's transition comes from its template choice, else the built-in. Live playback
// skips disabled slides.
// `ccliLicense` is the church's CCLI license number from Settings, for the template's credit
// line (#362).
LiveItem liveItem(const ServiceItem &item, const std::optional<Song> &song, const TemplateSet &templates,
                  const QString &ccliLicense);
// A song taken live from the library, not from a service. Pass `includeDisabled = true` for
// Edit mode previews so disabled slides remain visible to re-enable.
LiveItem liveSong(const Song &song, const QUuid &arrangement, const TemplateSet &templates,
                  const QString &ccliLicense, bool includeDisabled = false);

// Returns the slides Show mode lists for `live` (#533). Those are its slides, with its
// disabledSlides in their places.
QList<LiveSlide> shownSlides(const LiveItem &live);

} // namespace visualis
