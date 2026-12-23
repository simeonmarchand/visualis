#pragma once

#include "live/liveitem.h"

#include <QJsonObject>
#include <QVariantMap>

#include <functional>

namespace visualis {

// A change to song slides' own settings, made by Edit or by Show's slide menu (#567). It's kept as data
// so that the song session and a change across several songs use one definition. It has one of these keys:
//   {template: <id, or "" for none>}, {enabled: <bool>}, {background: <asset id, "#RRGGBB" or "">},
//   {transition: {kind and ms, or either}} or {resetTransition: true}
struct SlideChange {
    // Makes the change to a slide's overrides. Returns "", or why it can't. It's null if the change is
    // refused.
    std::function<QString(QJsonObject &)> edit;
    QString why;      // why it's refused, for the log
    QString reason;   // the same for the operator
};
SlideChange slideChange(const QVariantMap &change, const TemplateSet &templates);

// The settings a slide shows with.
struct SlideSource {
    QUuid songTemplate;
    QJsonObject overrides;   // from slideOverrideAsShown
};
// The settings of one or more slides. Each value is the first slide's. Its `mixed` flag is set if the
// slides differ.
struct SlideSettings {
    QUuid templateId;   // null: the slide has no template of its own
    bool templateMixed = false;
    BackgroundRef background;
    bool backgroundMixed = false;
    bool enabled = true;
    bool enabledMixed = false;
    std::optional<Transition> transition;   // none without slides
    bool transitionMixed = false;
    bool transitionOverridden = false;   // by any of the slides
};
SlideSettings slideSettings(const QList<SlideSource> &slides, const TemplateSet &templates);
// The same names for QML, with ids as text and the transition as {kind, ms}.
QVariantMap toVariantMap(const SlideSettings &settings);

} // namespace visualis
