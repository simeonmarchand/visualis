#pragma once

#include "media/backgroundref.h"

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QUuid>

#include <optional>

class QLocale;
class QTime;

// Stored templates (plan 5.4) and the per-item and per-slide overrides on top of them
// (plan 5.2). Everything is resolution-independent: positions and sizes are fractions of
// the output (sizes and offsets of its height). The styles are Q_GADGETs so the outputs
// can bind to them (#93; registered for QML in app/live/livestateqml.h).
namespace visualis {

enum class TemplateKind { Lyrics, Scripture, Title, LowerThird, Stage };
enum class HAlign { Left, Center, Right, Justify };
enum class VAlign { Top, Center, Bottom };
enum class Capitalization { None, AllCaps, TitleCase };

struct Shadow {
    Q_GADGET
    Q_PROPERTY(bool enabled MEMBER enabled)
    Q_PROPERTY(QString color MEMBER color)
    Q_PROPERTY(double opacity MEMBER opacity)
    Q_PROPERTY(double blur MEMBER blur)
    Q_PROPERTY(double offset MEMBER offset)

public:
    bool enabled = false;
    QString color = QStringLiteral("#000000");
    double opacity = 1.0;
    double blur = 0.0;       // 0–1, MultiEffect's scale
    double offset = 0.0;     // of the output's height, down and right

    bool operator==(const Shadow &) const = default;
};

struct Outline {
    Q_GADGET
    Q_PROPERTY(QString color MEMBER color)
    Q_PROPERTY(double width MEMBER width)

public:
    QString color = QStringLiteral("#000000");
    double width = 0.0;      // of the output's height; 0 draws none

    bool operator==(const Outline &) const = default;
};

struct BoxFill {
    Q_GADGET
    Q_PROPERTY(bool enabled MEMBER enabled)
    Q_PROPERTY(QString color MEMBER color)
    Q_PROPERTY(double opacity MEMBER opacity)
    Q_PROPERTY(double radius MEMBER radius)
    Q_PROPERTY(double padding MEMBER padding)

public:
    bool enabled = false;
    QString color = QStringLiteral("#000000");
    double opacity = 0.6;    // 0–1
    double radius = 0.0;     // 0–0.25 of the output's height
    double padding = 0.0;    // 0–0.2 of the output's height

    bool operator==(const BoxFill &) const = default;
};

// A line around a region's box (#400), drawn inside its frame with the fill's corner radius.
struct BoxStroke {
    Q_GADGET
    Q_PROPERTY(bool enabled MEMBER enabled)
    Q_PROPERTY(QString color MEMBER color)
    Q_PROPERTY(double width MEMBER width)

public:
    bool enabled = false;
    QString color = QStringLiteral("#ffffff");
    double width = 0.002;    // 0–0.05 of the output's height

    bool operator==(const BoxStroke &) const = default;
};

// How one text region looks. Colors are "#rrggbb" or "#aarrggbb".
struct RegionStyle {
    Q_GADGET
    Q_PROPERTY(QRectF frame MEMBER frame)
    Q_PROPERTY(QString fontFamily MEMBER fontFamily)
    Q_PROPERTY(double maxSize MEMBER maxSize)
    Q_PROPERTY(double minSize MEMBER minSize)
    Q_PROPERTY(int weight MEMBER weight)
    Q_PROPERTY(bool italic MEMBER italic)
    Q_PROPERTY(bool underline MEMBER underline)
    Q_PROPERTY(bool strikeout MEMBER strikeout)
    // As QFont::Capitalization (0 MixedCase, 1 AllUppercase, 4 Capitalize), which QML's Text takes.
    Q_PROPERTY(int capitalization READ fontCapitalization)
    Q_PROPERTY(double letterSpacing MEMBER letterSpacing)
    Q_PROPERTY(double opacity MEMBER opacity)
    Q_PROPERTY(QString color MEMBER color)
    // As Qt::Alignment, which QML's Text takes.
    Q_PROPERTY(int horizontalAlignment READ horizontalAlignment)
    Q_PROPERTY(int verticalAlignment READ verticalAlignment)
    Q_PROPERTY(double lineHeight MEMBER lineHeight)
    Q_PROPERTY(visualis::Shadow shadow MEMBER shadow)
    Q_PROPERTY(visualis::Outline outline MEMBER outline)
    Q_PROPERTY(visualis::BoxFill fill MEMBER fill)
    Q_PROPERTY(visualis::BoxStroke boxStroke MEMBER boxStroke)
    Q_PROPERTY(visualis::Shadow boxShadow MEMBER boxShadow)
    Q_PROPERTY(double rotation MEMBER rotation)
    Q_PROPERTY(bool flipH MEMBER flipH)
    Q_PROPERTY(bool flipV MEMBER flipV)
    // The fill's padding when the box draws a fill or a stroke wider than 0, so text doesn't overlap
    // a stroke. Otherwise 0.
    Q_PROPERTY(double boxPadding READ boxPadding)

public:
    QRectF frame{0, 0, 1, 1};      // fractions of the output's width and height
    QString fontFamily = QStringLiteral("Helvetica Neue");   // "" is the platform's font
    double maxSize = 0.085;         // of the output's height: the size short text gets
    double minSize = 0.035;         // shrink-to-fit stops here, then the last line elides
    int weight = 400;               // 1–1000, as QFont::Weight (600 is DemiBold)
    bool italic = false;
    bool underline = false;
    bool strikeout = false;
    Capitalization capitalization = Capitalization::None;
    double letterSpacing = 0.0;     // em / fraction of font size (-0.2 to 0.5)
    double opacity = 1.0;           // 0–1
    QString color = QStringLiteral("#ffffff");
    HAlign hAlign = HAlign::Center;
    VAlign vAlign = VAlign::Center;
    double lineHeight = 1.0;        // a multiple of the font's line height
    Shadow shadow;
    Outline outline;
    BoxFill fill;
    // The box's stroke and shadow (#400), separate from the text's outline and shadow. The fill and
    // stroke cast the box shadow.
    BoxStroke boxStroke;
    // Off, but soft and offset so that turning it on shows a shadow, not one right behind the box.
    Shadow boxShadow{false, QStringLiteral("#000000"), 0.6, 0.4, 0.005};
    // The whole box, text included, is mirrored and then turned about its center (#401). `frame` stays
    // the upright box, which the text wraps and shrinks in.
    double rotation = 0.0;          // degrees clockwise, -180 to 180
    bool flipH = false;
    bool flipV = false;

    bool operator==(const RegionStyle &) const = default;

    int horizontalAlignment() const;
    int verticalAlignment() const;
    int fontCapitalization() const;
    double boxPadding() const;
    // Clears the rotation and the flips.
    void setUpright();
};

// What a stage template's region shows (#140, plan 5.5). Other kinds of template show their
// slide's text and ignore it, except FixedText, which shows in a box added to them (#397).
// ItemTitle is the stage's header line: the item's title and its position
// ("Amazing Grace   3 / 8"). The Next* sources show the slide Next goes to, across the
// service, and NextArrangementGroup shows the group after the current one (#391). The two
// slide image sources draw a slide as the audience sees it, and AudienceOutput mirrors the
// audience output (#392). FixedText shows the region's own `text`, such as a "NEXT" label
// (#395). Visualis reads a source it doesn't know as Unknown, reports it, and draws
// nothing, so later sources don't break older files. Timer shows the stage timer that's up (#372).
// VideoTimeLeft shows the time left in the audience's video, when that video plays once (#563).
// ItemTime shows how long the live service item has run and its planned length (#562).
// Files store sources by name, never by number, so the enum can be reordered. The editor's
// menu lists sources in enum order.
enum class RegionSource {
    CurrentSlide,
    CurrentSlideImage,
    NextSlide,
    NextSlideImage,
    AudienceOutput,
    ItemTitle,
    GroupName,
    NextSlideGroup,
    NextArrangementGroup,
    Clock,
    Timer,
    VideoTimeLeft,
    ItemTime,
    Notes,
    NextSlideNotes,
    Message,
    FixedText,
    Unknown
};

QString regionSourceName(RegionSource source);   // "current_slide"; "" for Unknown
QString regionSourceLabel(RegionSource source);  // "Current slide", as the editor names a box
RegionSource regionSourceFromName(const QString &name);

// How a stage region draws its source's text. Slide text and notes wrap, a title or clock stays
// on one line, and a group name draws on a pill in the group's color. Unknown draws on one line.
// A slide image or the audience mirror draws a picture in StageView, or a line of text when it
// has no picture.
enum class SourceLook { Wrapped, Line, Pill };
SourceLook regionSourceLook(RegionSource source);
// Whether the source shows the live slide. If it does, the stage keeps the slide's text, dimmed,
// while the audience's text is cleared (#392).
bool regionSourceDimsWhenCleared(RegionSource source);

// How a stage clock box shows the time (#394). The default is the stage's clock from before
// #394: 24-hour, the hour without a leading zero, with seconds, as in "9:05:09".
struct ClockFormat {
    Q_GADGET
    Q_PROPERTY(bool twelveHour MEMBER twelveHour)
    Q_PROPERTY(bool amPm MEMBER amPm)
    Q_PROPERTY(bool seconds MEMBER seconds)

public:
    bool twelveHour = false;
    bool amPm = true;               // only a 12-hour clock shows it
    bool seconds = true;

    bool operator==(const ClockFormat &) const = default;

    // `now` as formatClock draws it in the system's locale. StageRegions.qml calls this.
    Q_INVOKABLE QString format(const QDateTime &now) const;
};

// `time` in `format`, in ASCII digits with ':' between the parts. A 12-hour clock shows midnight
// and noon as 12. The AM/PM text is `locale`'s. It goes before the time when the locale's short
// time format puts it there, as Korean's does, and after the time otherwise. A locale whose short
// format is 24-hour (Chinese, or a Mac set to 24-hour time) has no marker there, so it goes after.
// An invalid time gives "".
QString formatClock(QTime time, const ClockFormat &format, const QLocale &locale);

struct TextRegion {
    QString id;                     // stable within the template; overrides name it ("main")
    QString name;                   // for the editor
    RegionStyle style;
    QJsonObject extra;              // the region as read, so unknown keys survive a save
    RegionSource source = RegionSource::CurrentSlide;
    ClockFormat clock;              // used when `source` is Clock, and for {clock} in a Message box
    QString text;                   // what a FixedText box shows (#395)
    bool hidden = false;            // kept in the template but not drawn on the stage (#522)

    bool operator==(const TextRegion &) const = default;
};

// How one layer changes (#96). Kinds Visualis doesn't know read as Cut, with a warning, so
// later kinds, such as wipe, can be added without breaking older files. Fade crossfades. Dip fades
// the old out and then the new in, so a background dips through black. Push moves the new in
// from the right as the old leaves to the left (#414).
enum class TransitionKind { Cut, Fade, Dip, Push };

QString transitionKindName(TransitionKind kind);   // "cut", "fade", "dip", "push"
std::optional<TransitionKind> transitionKindFromName(const QString &name);

// What a layer draws `progress` (0 to 1) through a change (#414): the opacity of the incoming and
// the outgoing picture, and how far each is moved across the output, in output widths, where 1 is
// just off the right edge. The background player and the audience text both draw it, so each
// kind looks the same on both layers. A cut, and every kind at progress 1, draws only the
// incoming picture, in place.
struct TransitionMix {
    Q_GADGET
    Q_PROPERTY(double inOpacity MEMBER inOpacity)
    Q_PROPERTY(double outOpacity MEMBER outOpacity)
    Q_PROPERTY(double inOffset MEMBER inOffset)
    Q_PROPERTY(double outOffset MEMBER outOffset)

public:
    double inOpacity = 1;
    double outOpacity = 0;
    double inOffset = 0;
    double outOffset = 0;

    bool operator==(const TransitionMix &) const = default;
};

// `covers` means the incoming picture hides the outgoing one, as a background fills the output.
// A fade then leaves the outgoing one opaque beneath until the end instead of fading both. Fade
// crossfades. Dip fades the outgoing one out over the first half and the incoming one in over the
// second. Push moves both left by one width, both opaque.
TransitionMix transitionMix(TransitionKind kind, double progress, bool covers);

struct Transition {
    Q_GADGET
    Q_PROPERTY(QString kind READ kindName)   // transitionKindName
    Q_PROPERTY(int ms MEMBER ms)

public:
    TransitionKind kind = TransitionKind::Cut;
    int ms = 300;            // unused by a cut, kept so switching to a fade remembers it

    bool operator==(const Transition &) const = default;

    QString kindName() const { return transitionKindName(kind); }
    Q_INVOKABLE visualis::TransitionMix mix(double progress, bool covers) const { return transitionMix(kind, progress, covers); }
};

// The label the operator sees for a transition: "Cut", or the kind and length, such as "Fade · 450 ms".
QString transitionText(const Transition &transition);

struct Transitions {
    Transition content;                                  // the text, slide to slide
    Transition background{TransitionKind::Cut, 600};     // the video or image behind it

    // The layer named "content" or "background", as in the template JSON; null for any other name.
    Transition *layer(const QString &name);
    const Transition *layer(const QString &name) const;

    bool operator==(const Transitions &) const = default;
};

// Which of a song's slides show a lyrics template's credit region (#362, plan 5.4).
enum class CreditSlides { None, First, Last, FirstAndLast };

QString creditSlidesName(CreditSlides slides);   // "first_and_last"
std::optional<CreditSlides> creditSlidesFromName(const QString &name);

// Which outputs draw a lower-third template's slides (#387, plan 5.5). Overridable per item.
enum class LowerThirdRoute { Main, Livestream, Both };

QString lowerThirdRouteName(LowerThirdRoute route);   // "main", "livestream", "both"
std::optional<LowerThirdRoute> lowerThirdRouteFromName(const QString &name);
inline bool routesToMain(LowerThirdRoute route)
{
    return route == LowerThirdRoute::Main || route == LowerThirdRoute::Both;
}
inline bool routesToLivestream(LowerThirdRoute route)
{
    return route == LowerThirdRoute::Livestream || route == LowerThirdRoute::Both;
}

// The id of the region that holds a song's credit line, which creditLine in song.h builds.
inline const QString kCreditRegionId = QStringLiteral("credit");
// The id of the region a slide's own text goes in.
inline const QString kMainRegionId = QStringLiteral("main");
// The id of the region a reading's reference goes in.
inline const QString kReferenceRegionId = QStringLiteral("reference");

struct Template {
    QUuid id;                       // null until first saved
    QString name;
    TemplateKind kind = TemplateKind::Lyrics;
    QList<TextRegion> regions;
    double safeAreaX = 0.06;        // the share of each edge kept clear, for the editor's guide
    double safeAreaY = 0.08;
    Transitions transitions;
    // The credit shows only when the template has a region with id kCreditRegionId. Turning
    // it off keeps the region, so its style isn't lost.
    CreditSlides creditSlides = CreditSlides::None;
    // Which outputs show a lower-third template's slides (#387, plan 5.5). Only lower-third
    // templates use it; a service item can override it for itself.
    LowerThirdRoute lowerThirdRoute = LowerThirdRoute::Both;
    // What a stage template draws behind its boxes (#395), as "#rrggbb". Other kinds draw the
    // live background instead.
    QString backgroundColor = QStringLiteral("#000000");
    // The background its slides show when the item, slide, group and song set none (#535). Null
    // for none. A stage template has none, and reading one drops it.
    BackgroundRef background;
    int revision = 0;               // bumped by every save, so a renderer can tell it changed
    QDateTime created;              // set by TemplateStore, UTC
    QDateTime updated;
    QJsonObject extra;              // the template as read, so unknown keys survive a save

    bool operator==(const Template &) const = default;

    const TextRegion *region(const QString &id) const;
    TextRegion *region(const QString &id);
};

QString templateKindName(TemplateKind kind);                       // "lower_third"
std::optional<TemplateKind> templateKindFromName(const QString &name);

// Built-in templates live in code, not in the library, so they're always there (even when
// the template table can't be read) and can't be edited or deleted, only duplicated (#94).
//
// The id of the built-in Lyrics template, the same in every library.
QUuid builtInLyricsTemplateId();
// The Lyrics template: one region, "main", filling the safe area, with the look Phase 1
// shipped (Helvetica Neue DemiBold, white, a soft black shadow, cut between slides).
Template builtInLyricsTemplate();
// The id of the built-in Default stage template (#140), the same in every library.
QUuid builtInStageTemplateId();
// The Default stage template: the stage layout from before stage templates (#140). Song,
// group and position on top with a clock, the current slide large, the next slide below.
Template builtInStageTemplate();
// The id of the built-in Scripture template (#205), the same in every library.
QUuid builtInScriptureTemplateId();
// The Scripture template: the passage in "main" in the Lyrics template's look, left-aligned
// and a little smaller, with "reference" and "attribution" in a row along the bottom.
Template builtInScriptureTemplate();
// The id of the built-in side-by-side Scripture template (#209), the same in every library.
QUuid builtInSideBySideScriptureTemplateId();
// The Scripture template in two columns: "main" and "main_2" side by side, with "attribution"
// under the first, "attribution_2" under the second and "reference" between them.
Template builtInSideBySideScriptureTemplate();
// The id of the built-in Title template (#363). Every library uses the same id.
QUuid builtInTitleTemplateId();
// The built-in Title template, for text items. It copies the Lyrics template's look, which
// text items had before title templates existed.
Template builtInTitleTemplate();
// The id of the built-in Lower Third template (#385). Every library uses the same id.
QUuid builtInLowerThirdTemplateId();
// The built-in Lower Third template: a left-aligned bar across the bottom of the output, drawn
// on the lower-third layer independently of lyrics and backgrounds.
Template builtInLowerThirdTemplate();
// Whether `tmpl` shows a song's credit line (#362). Only a lyrics template does, and only
// with its credit turned on and a region to put it in.
bool showsCredit(const Template &tmpl);
// The credit region a lyrics template gets when its credit is turned on (#362). It is a
// strip along the bottom of `tmpl`'s safe area. It uses the main region's font, color and text
// shadow, but smaller and at regular weight, with no fill, stroke or box shadow.
TextRegion creditRegion(const Template &tmpl);
// A stage box for `source` as the editor adds one, before the editor makes the id unique. Its id is
// the source's name and its name is the source's label. It sits in the middle of the output, styled
// like Default's box for the source. A box on a pill starts like Default's group box, and a
// fixed-text box starts like Default's title, with "Text" so it shows (#395).
TextRegion newStageRegion(RegionSource source);
// A box showing `source` as the editor adds one to `tmpl`, before the editor makes the id unique.
// A stage template gets newStageRegion's box. Any other kind gets a text box (#397) with id
// "text" and name "Text". It shows the fixed text "Text" on every slide, mid-screen, in a
// smaller version of the main region's look. Call it only with a source canShowSource allows.
TextRegion newRegion(const Template &tmpl, RegionSource source);
// Whether a box in a template of `kind` can show `source`. A stage box can show any source this
// version knows. Other kinds show the slide in "main", so an added box shows only FixedText.
bool canShowSource(TemplateKind kind, RegionSource source);
// Whether `tmpl` can't lose region `id`. Every kind except stage needs "main", the region where
// songs, readings and text items draw their text. Without "main", chooseTemplate falls back to
// the built-in template.
bool isRequiredRegion(const Template &tmpl, const QString &id);
QList<Template> builtInTemplates();
std::optional<Template> builtInTemplate(const QUuid &id);
bool isBuiltInTemplate(const QUuid &id);

// True if the templates match apart from the revision, created and updated fields, which
// TemplateStore sets on save. An editor uses this to tell an edit from a save (#404).
bool sameContent(const Template &a, const Template &b);
// Copies the fields TemplateStore sets on save from `from` to `to`.
void keepStoreFields(Template &to, const Template &from);
// The built-in a template of `kind` gives way to when it's gone: Default for a stage
// template, Scripture for a scripture one, Title for a title one, and Lyrics for any other.
Template builtInTemplateFor(TemplateKind kind);

// Where a box may be on one axis (#401): the smallest and largest x or y of its frame, for a frame
// `size` wide or high and no larger than the output. An upright box is all on the output. A turned box
// may stick out past the edge, but its center is on the output.
struct FrameRange {
    double min;
    double max;
};
FrameRange framePositions(double size, double rotation);
// The same rule for the size: the largest width or height of a frame whose x or y is `position`.
double largestFrameSize(double position, double rotation);
// Whether a box turned by `rotation` degrees can have `frame`: framePositions on both axes.
bool frameAllowed(const QRectF &frame, double rotation);
// `frame` moved the least distance that makes frameAllowed true. An allowed frame comes back unchanged.
QRectF frameKeptOnOutput(const QRectF &frame, double rotation);

// How a box is turned (#401), for the frame functions below. A rotation keeps its shape in pixels, not
// in fractions of the output, so they need the output's shape. An upright box ignores `aspect`. A
// turned box without one isn't moved, since a guess would put it in the wrong place.
struct BoxTurn {
    double rotation = 0.0;   // degrees clockwise
    double aspect = 0.0;     // the output's width / height; 0 is not known
};

// The smallest a frame can be dragged to, as a fraction of the output's width or height.
constexpr double kMinFrameSize = 0.05;
// Soft magnetic center-snap dead-zone as a fraction of output width/height (~13 px at 1920x1080).
constexpr double kCenterSnapThreshold = 0.007;
// `start` after dragging `edges` by `delta` (fractions of the output) in the template editor:
// all four edges move it, fewer resize it. It stays on the output and no smaller than
// kMinFrameSize, so a drag past the edge stops there.
QRectF draggedFrame(const QRectF &start, Qt::Edges edges, QPointF delta);

// Result of draggedFrame with optional magnetic horizontal/vertical center snapping (#178).
struct SnappedFrame {
    QRectF frame;
    bool snapX = false;   // box horizontal center snapped to 0.50
    bool snapY = false;   // box vertical center snapped to 0.50
};
// Like draggedFrame, plus Photoshop-style center snapping when thresholds > 0.
// Pass `snapThresholdX <= 0` (e.g. while holding Option/Alt) to bypass snapping;
// omit `snapThresholdY` (or pass < 0) to reuse `snapThresholdX` for both axes.
SnappedFrame snappedDraggedFrame(const QRectF &start, Qt::Edges edges, QPointF delta,
                                 double snapThresholdX = kCenterSnapThreshold,
                                 double snapThresholdY = -1.0);
// A drag as an editor's canvas sends it (#200), the same for every editor: with `snap`, the
// center snaps within each axis's threshold (one that isn't finite or is below zero takes
// the default; Y's, X's); without it, never. With `keepAspect` (#400), a resize keeps
// `start`'s aspect ratio and doesn't snap. Dragging a corner scales the frame by the side that moved
// more, with the opposite corner fixed. Dragging a side scales the frame with the opposite side
// fixed, and the other axis grows equally on both sides of the center. The frame is rounded to 4
// decimal places and kept on the output. Returns nullopt if any input isn't finite.
//
// `delta` is always along the output. A turned box (#401) resizes along its own sides, and the opposite
// corner or side stays where it is on the output. The resize doesn't snap, and it stops when the box's
// center reaches the output's edge. A turned box's x and y have 5 decimal places.
std::optional<SnappedFrame> canvasDraggedFrame(const QRectF &start, Qt::Edges edges, QPointF delta,
                                               bool snap, double snapThresholdX, double snapThresholdY,
                                               bool keepAspect = false, const BoxTurn &turn = {});
// `frame` with its width or height set to `size`, as the Box tab's size fields set it (#400).
// Qt::Horizontal sets the width. The frame keeps its x and y. With `keepAspect`, the other side
// scales by the same factor. The result stays on the output, is no smaller than kMinFrameSize, and
// is rounded to 4 decimal places. A turned box (#401) keeps its center instead of its x and y.
// Returns nullopt if any input isn't finite.
std::optional<QRectF> resizedFrame(const QRectF &frame, Qt::Orientation orientation, double size, bool keepAspect,
                                   double rotation = 0.0);

// The Box align buttons (#390). Each one puts a box against one side of the safe area, or centers
// it on the output.
enum class FrameAlign { Left, CenterH, Right, Top, CenterV, Bottom };

// Parses "left", "centerH", "right", "top", "centerV" or "bottom". Returns nullopt for any other name.
std::optional<FrameAlign> frameAlignFromName(const QString &name);
// True when `align` moves a frame's x, left or right. False when it moves the frame's y, up or down.
bool isHorizontal(FrameAlign align);
// Returns `frame` moved by the Box align button `align`. For a side, the frame goes against that
// side of the safe area, which is `safeX` in from the left and right edges and `safeY` in from the
// top and bottom. A frame that doesn't fit inside the safe area goes against the output's edge
// instead. CenterH and CenterV center the frame on the output. Only one axis moves. The result is
// rounded to 4 decimal places and kept on the output. For a turned box (#401), what goes against the
// side is the rectangle around the box as it is drawn.
QRectF alignedFrame(const QRectF &frame, FrameAlign align, double safeX, double safeY, const BoxTurn &turn = {});

// The largest gap between minSize and maxSize at which a text size counts as fixed, with no
// shrink to fit. TextStylePanel.qml's isFixedScaling uses the same tolerance.
constexpr double kFixedSizeTolerance = 0.0005;
bool hasFixedSize(const RegionStyle &style);
// The new minSize when `style`'s text size changes to `maxSize`. Returns `maxSize` when `fixed` is
// true or when `style`'s minSize would be larger than `maxSize`. Returns nullopt when minSize stays
// the same.
std::optional<double> minSizeForTextSize(const RegionStyle &style, double maxSize, bool fixed);
// The minSize for a fixed text size of `maxSize` when it switches back to shrink to fit. It is the
// usual minimum, or a little under `maxSize` when that value is smaller.
double shrinkToFitMinSize(double maxSize);

// The templates an item can use, by id: a value snapshot, so rendering does no I/O (#93).
using TemplateSet = QHash<QUuid, Template>;
// `stored` and the built-ins; a stored template can't replace a built-in.
TemplateSet templateSet(const QList<Template> &stored);

// A template to draw with, and why it isn't the one asked for ("" when it is).
struct TemplateChoice {
    Template tmpl;
    QString problem;
};
// The template a stage output whose saved choice is `saved` draws (#140): "" is the built-in
// Default. A choice that isn't an id, isn't in `templates`, or isn't a stage template draws
// Default too, with `problem` saying why, as does one with no region this version can draw.
// Never nothing, so a bad setting can't blank the stage.
TemplateChoice chooseStageTemplate(const TemplateSet &templates, const QString &saved);

// Overrides (ServiceItem::overrides, Group::slideOverrides): the format, and the only code
// that edits them, are in overrides.h.

// The template an override picks, or null.
QUuid overrideTemplateId(const QJsonObject &overrides);
// The background a service item's or slide's override shows (#99). It is a media asset, a solid
// color (#399), or null.
BackgroundRef overrideBackground(const QJsonObject &overrides);

// The region's style with the overrides applied: an overridden property sticks, everything
// else follows the template. A value that isn't valid for its property is ignored (the
// template's value shows) and reported in `warnings`. Rules between properties (minSize at
// most maxSize, the frame on the output) are checked once, after every layer. nullopt if the
// template has no such region.
std::optional<RegionStyle> effectiveStyle(const Template &tmpl, const QString &regionId,
                                          const QList<QJsonObject> &layers, QStringList *warnings = nullptr);
std::optional<RegionStyle> effectiveStyle(const Template &tmpl, const QString &regionId,
                                          const QJsonObject &overrides, QStringList *warnings = nullptr);

// The text's transition (#96): `content` (the template's) with each layer's "transition"
// applied in order, later winning. Invalid values are ignored and reported, as above.
Transition effectiveTransition(const Transition &content, const QList<QJsonObject> &layers,
                               QStringList *warnings = nullptr);

} // namespace visualis
