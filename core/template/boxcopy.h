#pragma once

#include "template/template.h"

#include <QString>

#include <optional>

// The rules for adding a box to a template and for copying one (#642). They decide which boxes a template can take, and
// the id, name and place that a new box gets.
namespace visualis {

// A box that Copy has stored, with what Paste needs from its template.
struct CopiedBox {
    TextRegion region;
    TemplateKind kind = TemplateKind::Lyrics;
    CreditSlides creditSlides = CreditSlides::None;   // the credit box is no use without the setting that shows it
};
std::optional<CopiedBox> copiedBox(const Template &tmpl, const QString &id);

// Says why `tmpl` has no room for another box, or "" if it has. The user sees this text, and that of the other refusals
// here.
QString limitRefusal(const Template &tmpl);
// Says why a new box in a template of `kind` can't show `source`, or "" if it can. This version must know `source`.
QString sourceRefusal(TemplateKind kind, RegionSource source);
// Says why `box` can't be added to `tmpl`, or "" if it can. `tmpl` can be the template that the box is from.
QString copyRefusal(const Template &tmpl, const CopiedBox &box);

// Returns `id` or `name`. If a box of `tmpl` already has it, adds the next free number, as in "text2" and "Text 2". If it
// already ends in a number, that number is increased, so "text2" gives "text3". The result is never too long to save.
// The box in `held` counts as one of the template's.
QString freeRegionId(const Template &tmpl, const QString &id, const std::optional<CopiedBox> &held = {});
QString freeRegionName(const Template &tmpl, const QString &name, const std::optional<CopiedBox> &held = {});

// Adds `box` to `tmpl` at place `at` in the list and returns its id. Call it only if copyRefusal returns "". The box
// keeps its id, name and frame if no other box has them. Otherwise it gets free ones (freeFrameNear). A box that fills
// the slide can't move, so its copy covers it exactly. Only the editor's selection then shows which one is new.
// Duplicate passes the box waiting for Paste as `held`, so the copy doesn't take its id. Slides store their own text for
// a box under its id.
QString insertCopy(Template &tmpl, const CopiedBox &box, qsizetype at, const std::optional<CopiedBox> &held = {});

} // namespace visualis
