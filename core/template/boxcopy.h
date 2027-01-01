#pragma once

#include "template/template.h"

#include <QString>

#include <optional>

// The rules for adding a box to a template, and for copying one (#642): which boxes a template can take, and the id,
// name and place that a new box gets.
namespace visualis {

// A box as Copy takes it, with what Paste needs from its template.
struct CopiedBox {
    TextRegion region;
    TemplateKind kind = TemplateKind::Lyrics;
    CreditSlides creditSlides = CreditSlides::None;   // the credit box is no use without the setting that shows it
};
std::optional<CopiedBox> copiedBox(const Template &tmpl, const QString &id);

// Why `tmpl` has no room for another box, for the user to read, or "". The other refusals here read the same way.
QString limitRefusal(const Template &tmpl);
// Why a new box in a template of `kind` can't show `source`, which this version knows, or "".
QString sourceRefusal(TemplateKind kind, RegionSource source);
// Why `box` can't be added to `tmpl`, which can be the template it's from, or "".
QString copyRefusal(const Template &tmpl, const CopiedBox &box);

// `id` or `name`, or if a box of `tmpl` has it already, the same with the next free number: "text2" and "Text 2". A
// number already at the end counts on, so "text2" gives "text3". The result is never too long to save.
QString freeRegionId(const Template &tmpl, const QString &id);
QString freeRegionName(const Template &tmpl, const QString &name);

// Adds `box` to `tmpl` at place `at` in the list and returns its id. Call it only if copyRefusal returns "". The box
// keeps its id, name and frame if no other box has them, and otherwise gets free ones (freeFrameNear). A box that fills
// the slide can't move, so its copy covers it exactly, and only the editor's selection shows which one is new.
QString insertCopy(Template &tmpl, const CopiedBox &box, qsizetype at);

} // namespace visualis
