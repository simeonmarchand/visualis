#pragma once

#include "live/liveitem.h"

#include <QJsonObject>
#include <QVariantMap>

#include <functional>

namespace visualis {

// A change to song slides' own settings, as Edit and Show's slide menu make it (#567), kept as data so
// one definition serves the song session and a change across several songs. It has one of these keys:
//   {template: <id, or "" for none>}, {enabled: <bool>}, {background: <asset id, "#RRGGBB" or "">},
//   {transition: {kind and ms, or either}} or {resetTransition: true}
struct SlideChange {
    // Makes the change to a slide's overrides. Returns "" or why it can't. Null if the change is refused.
    std::function<QString(QJsonObject &)> edit;
    QString why;      // why it's refused, for the log
    QString reason;   // the same for the operator
};
SlideChange slideChange(const QVariantMap &change, const TemplateSet &templates);

// A slide's settings as it shows with them.
struct SlideSource {
    QUuid songTemplate;
    QJsonObject overrides;   // from slideOverrideAsShown
};
// The settings of one or more slides. Each value is the first slide's, and its `mixed` flag says that
// the slides differ.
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
// For QML: the same names, with ids as text and the transition as {kind, ms}.
QVariantMap toVariantMap(const SlideSettings &settings);

} // namespace visualis
