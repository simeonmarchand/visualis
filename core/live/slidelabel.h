#pragma once

#include "live/savedlist.h"
#include "template/overrides.h"

#include <QJsonObject>
#include <QString>
#include <QUuid>
#include <QVariantMap>

#include <optional>

namespace visualis {

// One entry in the library's list of slide labels (#405), such as "Instrumental". A label marks a slide
// for the operator only. No output shows it, and it changes nothing about Next, groups or hot keys.
// It's separate from the slide's group. A slide stores its label's id and name (overrides::slideLabel).
struct SlideLabel {
    QUuid id;
    QString name;
    QString color;       // "#RRGGBB", or "" for none
    QJsonObject extra;   // stored fields this version doesn't use, so saving the list keeps them

    bool operator==(const SlideLabel &) const = default;
};

// The name as stored, which is trimmed. Returns nothing when it's empty or longer than
// overrides::kMaxSlideLabelNameLength.
std::optional<QString> slideLabelName(const QString &name);

// ProPresenter's labels, without colors: Blank Slide, Instrumental, Repeat and Spoken Word.
QList<SlideLabel> builtInSlideLabels();

// The saved list of slide labels, for savedlist.h and savedliststore.h. Each is stored as {"id", "name"}
// plus "color" if it has one, and its `extra`.
const SavedListKind<SlideLabel> &savedSlideLabels();

// A slide's label for QML, as {id, name}. {} for none.
QVariantMap toVariantMap(const std::optional<overrides::SlideLabelRef> &label);

} // namespace visualis
