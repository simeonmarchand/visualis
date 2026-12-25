#pragma once

#include "template.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <optional>

namespace visualis {

// Templates as JSON (plan 5.9): the template table's body, and a file format for sharing.
//
// {
//   "format": "visualis-template", "version": 1,
//   "id": "…", "name": "Lyrics", "kind": "lyrics",   // lyrics|scripture|title|lower_third|stage
//   "revision": 1,
//   "safeArea": {"x": 0.06, "y": 0.08},
//   "transitions": {"content": {"kind": "cut", "ms": 300}, "background": {"kind": "cut", "ms": 600}},
//   "backgroundColor": "#000000",   // what a stage template draws behind its boxes (#395), opaque.
//                                // Absent means black. Saving writes it for stage templates.
//   "shape": "4:3",              // the shape a stage template is drawn at (#437), as "W:H". If the key
//                                // is absent, the template fills the screen it's on. If another kind of
//                                // template has the key, the reader reports it and drops it.
//   "background": "#336699",     // what the slides show when nothing else sets a background (#535):
//                                // a media asset's id or "#rrggbb". Absent or "" means none.
//                                // A stage template has none. Reading one reports and drops it.
//   "creditSlides": "none",      // which of a song's slides show the "credit" region (#362):
//                                // none, first, last or first_and_last. Absent means none.
//   "lowerThirdRoute": "both",   // which outputs show a lower-third template (#387): main,
//                                // livestream or both. Absent means both. Saving writes it for
//                                // lower-third templates.
//   "regions": [{
//     "id": "main", "name": "Lyrics",
//     "source": "current_slide",   // what a stage region shows: current_slide|current_slide_image|
//                                  // next_slide|next_slide_image|audience_output|item_title|
//                                  // group_name|next_slide_group|next_arrangement_group|clock|timer|
//                                  // video_time_left|item_time|notes|next_slide_notes|message|
//                                  // fixed_text. If absent, it is current_slide.
//     "frame": {"x": 0.06, "y": 0.08, "w": 0.88, "h": 0.84},
//     "fontFamily": "Helvetica Neue", "maxSize": 0.085, "minSize": 0.035, "weight": 600,
//     "growToFit": false,          // whether text that fits at maxSize grows to fill the box (#402)
//     "italic": false, "underline": false, "strikeout": false, "capitalization": "none",
//     "list": "none",              // the marker before each line (#600): none, bullet or number.
//                                  // If the key is absent, the value is none.
//     "scroll": {"direction": "none", "speed": 0.1},   // moves the text through the box as one line
//                                  // (#599). The direction is none, left or right. The speed is
//                                  // 0.02 to 0.5 output widths per second. If the key is absent,
//                                  // the text doesn't scroll.
//     "letterSpacing": 0.0, "opacity": 1.0,
//     "color": "#ffffff", "align": "center", "verticalAlign": "center", "lineHeight": 1.1,
//     "shadow": {"enabled": true, "color": "#000000", "opacity": 0.85, "blur": 0.5, "offset": 0.003},
//     "outline": {"color": "#000000", "width": 0},
//     "fill": {"enabled": false, "color": "#000000", "opacity": 0.6, "radius": 0, "padding": 0,
//              "lines": false},    // whether the fill is behind each line, not the box (#402)
//     "boxStroke": {"enabled": false, "color": "#ffffff", "width": 0.002},   // the box's stroke
//     "boxShadow": {"enabled": false, "color": "#000000", "opacity": 0.6, "blur": 0.4, "offset": 0.005},
//                                  // and shadow (#400), separate from the text's. A missing key means none.
//     "rotation": 0, "flipH": false, "flipV": false,   // turns and mirrors the whole box (#401), in
//                                  // degrees clockwise, -180 to 180. The frame is the upright box.
//     "clock": {"twelveHour": false, "amPm": true, "seconds": true},  // how a clock box shows the
//                                  // time (#394). Absent means the default. Saving writes it for
//                                  // clock boxes.
//     "text": "NEXT"               // what a fixed_text box shows (#395). Absent means "".
//   }],
//   "created": "…", "updated": "…"
// }
//
// Reading fails soft: keys it doesn't know are kept and written back, and a value that's
// missing or not valid for its property takes the default and is reported. Only input that
// isn't a template at all (not JSON, another format, a newer version, too large) fails.

namespace templatelimits {
constexpr int kBytes = 256 * 1024;      // a template is a few KB; this is the whole document
constexpr int kRegions = 32;
constexpr int kTextLength = 200;        // names, ids, font families
constexpr double kMaxSafeArea = 0.45;   // of the output, on each side
constexpr int kMaxTransitionMs = 10'000;
} // namespace templatelimits

QByteArray templateToJson(const Template &tmpl);

struct TemplateJsonResult {
    std::optional<Template> tmpl;
    QString error;           // set when it can't be read as a template at all
    QStringList warnings;    // values that fell back to defaults
    QStringList kept;        // values this version doesn't know, kept as they are for a save
};
TemplateJsonResult templateFromJson(const QByteArray &json);

// One region's style as JSON, the keys above.
QJsonObject regionStyleToJson(const RegionStyle &style);
// `base` with every valid property in `json` applied; invalid ones are reported in
// `warnings` (prefixed with `where`) and leave base's value. Checks no rule between
// properties, so several layers can be applied before enforceRegionConstraints runs once.
RegionStyle applyRegionProperties(const RegionStyle &base, const QJsonObject &json, const QString &where,
                                  QStringList *warnings);
// Enforces the rules between properties. If frameAllowed is false, the frame becomes `fallback`'s, moved
// onto the output if that one isn't allowed either. If minSize is more than maxSize, both become maxSize.
// Each broken rule is reported.
RegionStyle enforceRegionConstraints(RegionStyle style, const RegionStyle &fallback, const QString &where,
                                     QStringList *warnings);
// Both, for one layer over `base`, as reading a template does.
RegionStyle applyRegionStyle(const RegionStyle &base, const QJsonObject &json, const QString &where,
                             QStringList *warnings);

// Whether `color` is "#rrggbb", as a stage background must be (#395).
bool isOpaqueColor(const QString &color);

// One clock format as JSON: {"twelveHour": true, "amPm": true, "seconds": false}.
QJsonObject clockFormatToJson(const ClockFormat &format);
// `base` with the valid keys of `json` applied. It reports problems in `warnings`, each
// prefixed with `where`.
ClockFormat applyClockFormat(const ClockFormat &base, const QJsonObject &json, const QString &where,
                             QStringList *warnings);

// One transition as JSON: {"kind": "fade", "ms": 600}.
QJsonObject transitionToJson(const Transition &transition);
// `base` with the valid keys of `json` applied; a kind this version doesn't know reads as a
// cut. Problems are reported in `warnings`, prefixed with `where`.
Transition applyTransition(const Transition &base, const QJsonObject &json, const QString &where, QStringList *warnings);

} // namespace visualis
