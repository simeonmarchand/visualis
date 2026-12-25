#pragma once

#include "service/slideadvance.h"
#include "template.h"

#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QUuid>
#include <QVariantMap>

#include <optional>
#include <utility>

// Overrides (GLOSSARY.md "Override"; plan 5.2, 5.4): a stored partial set of template
// properties, on a service item (ServiceItem::overrides) or a slide (Group::slideOverrides).
// An overridden property sticks; everything else follows the template.
//
//   {"template": "<template id>",
//    "regions": {"main": {"color": "#ffcc00", "maxSize": 0.07, "shadow": {"opacity": 0.5},
//                         "frame": {"y": 0.6}}},
//    "transition": {"kind": "fade", "ms": 400},
//    "background": "<media asset id>" or "#RRGGBB"}
//
// Every key is optional, and keys Visualis doesn't know are kept through every edit.
//  - "regions": per region id, properties named as in the template JSON (templatejson.h),
//    nested objects key by key, so overriding shadow.opacity leaves the shadow's color
//    following the template. A property is named by its path: "color", "shadow.opacity",
//    "frame.y".
//  - "template": another template, for a service item or a slide (#531). A slide's choice takes
//    precedence over its item's and its song's, for that slide only.
//  - "transition": the text's transition (#96), on a slide or an item, keys as in the
//    template's transitions.content. Either key alone applies; the editor sets both.
//  - "background": a media asset id (#99, #180) or a solid color "#RRGGBB" (#399). On a
//    service item it overrides every slide's, group's, and song's background. On a slide it
//    overrides the group's and song's defaults.
//  - "lowerThirdRoute": "main", "livestream", or "both" on a service item (#387), overriding the
//    lower-third template's route for that item. Omitted when following the template.
//  - "plannedSeconds": the operator's planned length for a service item (#562), in place of
//    Planning Center's. It is in whole seconds, from 1 second to 24 hours. It is omitted when the
//    item follows Planning Center. It isn't style, so resetAll keeps it.
//  - "advance": {"seconds": 10, "then": "startOver"} on a service item (#377). This is its slide timer:
//    how long each slide stays, in whole seconds from 1 to 3600, and what follows the last slide,
//    "startOver" or "nextItem". "then" is omitted when the last slide stays on screen. "advance" is
//    omitted when the item doesn't move by itself. It isn't style, so resetAll keeps it.
//    Its "slides", {"<slideKey()>": 20}, has the seconds for each slide that has its own time
//    (#602). The times are stored here and not on the slides, because a deck's slides have no overrides of
//    their own, and a song's overrides apply in every service. Omitted when no slide has its own time.
//    A key can name a slide the item doesn't have now. It has no effect, and is kept in case the slide comes back.
//  - "macros": {"<slideKey()>": {"id": "<uuid>", "name": "Sermon Start"}} on a service item (#604). The slide
//    with that key runs this saved macro when it's taken live. The macro is stored here for the same reasons as a
//    slide's own time. It isn't in "advance", because a slide needs no slide timer to run a macro. "name" is the
//    macro's name when it was chosen. The menu shows it when the library has no macro with that id. "macros" is
//    omitted when no slide runs a macro. It isn't style, so resetAll keeps it. As in "advance", a key can name a
//    slide the item doesn't have now. It has no effect, and is kept in case the slide comes back.
//  - "enabled": boolean (default true) on a slide (#180); omitted when true so clean slides
//    stay {}. Disabled slides are skipped in live playback while staying visible in Edit mode.
//  - "notes": string (up to kMaxNotesLength chars) on a slide (#180); omitted when empty.
//    Fed to Stage Display templates with a RegionSource::Notes region.
//  - "label": {"id": "<uuid>", "name": "Instrumental"} on a slide (#405). This is its slide label, for
//    the operator only. The slide shows the entry with that id in the library's list
//    (live/slidelabel.h), or this name when the list has no such entry.
//  - "regions": {"<id>": {"text": "..."}} on a slide (#504): the slide's own text for a
//    fixed-text box, in place of the template's text. "" is a blank box on that slide. This is
//    content, not style, so it isn't a region property and resetAll keeps it.
// Layers apply in order, later winning: the item's overrides, then the slide's. liveItem()
// (live/liveitem.h) applies them, and this is the only code that edits them.
//
// Each function edits one override. With several slides selected, the caller loops.
namespace visualis::overrides {

constexpr int kMaxNotesLength = 2000;
constexpr int kMaxSlideLabelNameLength = 60;
constexpr int kMaxRegionTextLength = 1000;

// Every region property's path, sorted: "align", "capitalization", "color", ... "weight".
const QStringList &regionProperties();
// The properties for where a box is and how it's turned: its frame's x, y, w and h, "rotation",
// "flipH" and "flipV". They don't include how the box looks. "Reset box" resets them, and Theme mode's
// Paste Style doesn't paste them (#401).
const QStringList &placementProperties();
// The value at `path` in a region's JSON (an override's, or regionStyleToJson's), or undefined.
QJsonValue propertyValue(const QJsonObject &region, const QString &path);

// The region properties `overrides` sets for `regionId`, as sorted paths.
QStringList overriddenProperties(const QJsonObject &overrides, const QString &regionId);

// How many properties `overrides` sets: region properties in every region, the transition, and
// the template choice (#531).
int propertyCount(const QJsonObject &overrides);

// Sets one region property. Empty when set; otherwise why not, and `overrides` is unchanged:
// an unknown path, or a value that isn't valid for it (the rules templates are read with).
// Rules between properties (minSize at most maxSize, the frame on the output) depend on the
// template, so the caller checks them on the effective style.
QString setProperty(QJsonObject &overrides, const QString &regionId, const QString &path, const QJsonValue &value);
// Sets several region properties, each given as a path and its value. Returns an empty string when all
// are set. Otherwise it returns why the first refused value isn't valid, and `overrides` is unchanged.
QString setProperties(QJsonObject &overrides, const QString &regionId, const QList<std::pair<QString, QJsonValue>> &values);
// Sets how the text of the box `regionId` gets its size (withTextScaling). It overrides minSize and growToFit
// only where the result differs from `tmpl`, the template the slide uses.
QString setTextScaling(QJsonObject &overrides, const QString &regionId, const Template &tmpl, TextScaling scaling);
// Removes both overrides, so the template decides how the text scales. A slide with its own maxSize can keep a
// minSize of its own, where the template's minSize wouldn't give the template's Scaling choice at that size.
QString resetTextScaling(QJsonObject &overrides, const QString &regionId, const Template &tmpl);
// Removes one region property, and any object it leaves empty, so the template's value shows.
void resetProperty(QJsonObject &overrides, const QString &regionId, const QString &path);
// Removes every region property, the transition, and the template choice. The background, notes,
// label and region text of a slide aren't style, so they stay. Keys outside "regions" that Visualis
// doesn't know also stay.
void resetAll(QJsonObject &overrides);

// Sets a service item's or slide's template. A null id removes the choice.
void setTemplate(QJsonObject &overrides, const QUuid &templateId);
// A service item's or slide's background, a media asset or a solid color. A null background
// removes the override, so the defaults show.
void setBackground(QJsonObject &overrides, const BackgroundRef &background);
// A service item's lower-third route override (#387). Nullopt removes the override so the
// template's route applies. When `warnings` is non-null, an unknown or non-string stored value
// appends a warning and returns nullopt.
std::optional<LowerThirdRoute> lowerThirdRoute(const QJsonObject &overrides, QStringList *warnings = nullptr);
void setLowerThirdRoute(QJsonObject &overrides, const std::optional<LowerThirdRoute> &route);
// The operator's planned length for a service item (#562), or none. live/itemtiming.h has the length
// in effect, which falls back to Planning Center's.
std::optional<int> ownPlannedSeconds(const QJsonObject &overrides);
// `seconds` must be valid (validPlannedSeconds in service/service.h). Nullopt removes the override.
void setOwnPlannedSeconds(QJsonObject &overrides, std::optional<int> seconds);
// A service item's slide timer (#377), or none. If this version doesn't know the value of "then", the
// last slide stays on screen.
std::optional<SlideAdvance> slideAdvance(const QJsonObject &overrides);
// `advance` must have valid seconds (validAdvanceSeconds). Nullopt removes the timer.
// Changing the timer keeps the slides' own times. Removing the timer removes them.
void setSlideAdvance(QJsonObject &overrides, const std::optional<SlideAdvance> &advance);
// The own time (#602) of the slide `slideKey` (song/slidelist.h) of a service item.
// Returns nothing if the slide follows the item's timer, or if the item has no timer.
std::optional<int> ownSlideSeconds(const QJsonObject &overrides, const QString &slideKey);
// `seconds` must be valid (validAdvanceSeconds). Nullopt makes the slide follow the item's timer again.
// Does nothing if the item has no timer.
void setOwnSlideSeconds(QJsonObject &overrides, const QString &slideKey, std::optional<int> seconds);
// Names an entry of one of the library's saved lists, such as a slide label or a macro. It's stored as
// {"id", "name"}.
struct NamedRef {
    QUuid id;
    QString name;   // the entry's name when it was chosen, to show when the list has no such entry
    bool operator==(const NamedRef &) const = default;
};
// Returns the reference for QML, as {id, name}, or {} for none.
QVariantMap toVariantMap(const std::optional<NamedRef> &ref);

// Returns the saved macro that the slide `slideKey` of a service item runs (#604). Returns nothing if the slide
// runs no macro, or if the stored entry has no id.
std::optional<NamedRef> slideMacro(const QJsonObject &overrides, const QString &slideKey);
// `macro` must have an id. Nullopt removes the slide's macro.
void setSlideMacro(QJsonObject &overrides, const QString &slideKey, const std::optional<NamedRef> &macro);
// Copies the settings that change how an item runs but change nothing on screen: the planned length, the
// slide timer and the slides' macros. If `from` doesn't have a setting, this removes it from `to`.
void takeRunSettings(QJsonObject &to, const QJsonObject &from);

// Whether a slide is enabled for live playback (#180; default true, omitted when true).
bool slideEnabled(const QJsonObject &overrides);
void setSlideEnabled(QJsonObject &overrides, bool enabled);

// Per-slide stage notes (#180; omitted when empty). Returns an error string without
// mutating `overrides` when `notes` exceeds kMaxNotesLength.
QString slideNotes(const QJsonObject &overrides);
QString setSlideNotes(QJsonObject &overrides, const QString &notes);
// `notes` cut to kMaxNotesLength, never between the two halves of a surrogate pair, for notes
// that come from elsewhere, such as a deck's (#346).
QString notesWithinLimit(const QString &notes);

// Returns a label's name as it is stored, which is trimmed. Returns nothing when the name is empty or
// longer than kMaxSlideLabelNameLength.
std::optional<QString> slideLabelName(const QString &name);
// Returns a slide's label (#405). Returns nothing if the slide has no label, or if the label has no id or no
// name. Cuts a name longer than kMaxSlideLabelNameLength.
std::optional<NamedRef> slideLabel(const QJsonObject &overrides);
// Nullopt removes the label. Returns an error string and leaves `overrides` unchanged when the label has
// no id, or its name is empty or too long.
QString setSlideLabel(QJsonObject &overrides, const std::optional<NamedRef> &label);

// Whether a slide can set its own text for `region` (#504). Only a fixed-text box added to the
// template can take it.
bool takesSlideText(const TextRegion &region);
// A slide's own text for each region id (#504), each cut to kMaxRegionTextLength. It leaves out
// a stored value that isn't text.
QMap<QString, QString> regionTexts(const QJsonObject &overrides);
// The slide's own text for `regionId`, or none if the slide has none.
std::optional<QString> regionText(const QJsonObject &overrides, const QString &regionId);
// Returns empty on success. Otherwise it returns the reason, such as a bad region id or text
// over kMaxRegionTextLength, and leaves `overrides` unchanged.
QString setRegionText(QJsonObject &overrides, const QString &regionId, const QString &text);
// Removes it, and any object that the removal leaves empty, so the template's text shows.
void resetRegionText(QJsonObject &overrides, const QString &regionId);

// Sets the text's transition, on a slide or an item, from `transition` ({"kind", "ms"}, either
// alone). Empty when set; otherwise why not (a kind this version doesn't know, a length out of
// range), and `overrides` is unchanged. Keys Visualis doesn't know inside it stay.
QString setTransition(QJsonObject &overrides, const QJsonObject &transition);
void resetTransition(QJsonObject &overrides);
bool overridesTransition(const QJsonObject &overrides);

} // namespace visualis::overrides
