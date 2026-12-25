#pragma once

#include "live/savedlist.h"

#include <QJsonObject>
#include <QList>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QUuid>

#include <optional>

namespace visualis {

enum class PropKind { Text, Picture };

// The nine places a prop can go, by row from the top left.
enum class PropPlace { TopLeft, Top, TopRight, Left, Center, Right, BottomLeft, Bottom, BottomRight };
inline constexpr int kPropPlaces = 9;

inline constexpr int kMaxPropNameLength = 100;
inline constexpr int kMaxPropTextLength = 500;
inline constexpr double kDefaultPropTextSize = 0.06;
inline constexpr double kDefaultPropPictureSize = 0.15;

// One prop in the library's saved list (GLOSSARY.md "Prop", #376): a picture or a few words that the
// operator puts on the audience's screen, over every slide.
struct Prop {
    QUuid id;
    QString name;
    PropKind kind = PropKind::Text;
    QString text;   // a text prop's words; plain, with line breaks
    QString color = QStringLiteral("#FFFFFF");
    bool bold = false;
    bool fill = false;   // a box behind the words
    QUuid media;         // a picture prop's image in the media library
    PropPlace place = PropPlace::BottomRight;
    double size = kDefaultPropTextSize;   // the letters' share of the output's height, or the picture's of its width
    // What this version doesn't use from the stored entry, so saving the list keeps it: fields it
    // doesn't know, and a color, place or size it can't use.
    QJsonObject extra;

    // Takes everything but the id from `to`. A stored value that this version can't use stays stored
    // until its field is set to something else.
    void edit(const Prop &to);

    bool operator==(const Prop &) const = default;
};

using PropList = QList<Prop>;

// The library setting that holds the list.
inline const QString kPropsSetting = QStringLiteral("props");

struct PropSizes {
    double smallest;
    double largest;
    double usual;
};
PropSizes propSizes(PropKind kind);

// Why the prop can't be saved, for the operator, or "". It needs a name, and words or a picture.
QString propProblem(const Prop &prop);

// One prop as a JSON object plus its `extra`. The crash journal uses this format too.
QJsonObject propToJson(const Prop &prop);
// Returns nothing for a prop that propProblem refuses or of an unknown kind. A color, place or size
// that can't be used reads as the default. `problem` says what was wrong.
std::optional<Prop> propFromJson(const QJsonValue &json, QString *problem);

// The saved list of props, for savedlist.h and savedliststore.h.
const SavedListKind<Prop> &savedProps();

// Where props go on an output whose width / height is `outputAspect`. Sizes and frames are fractions
// of the output's width and height. The margin is 3 % of its shorter side, the same on every edge.

// The most room a prop can have.
QSizeF propSpace(double outputAspect);
// The frame of a box of this size. A box that is larger than propSpace shrinks to it.
QRectF propFrame(PropPlace place, QSizeF box, double outputAspect);
// The frame of a picture `size` wide and of this width / height. A picture too large for the output
// is as large as fits, in its own shape. Empty while the picture's shape isn't known.
QRectF propPictureFrame(PropPlace place, double size, double pictureAspect, double outputAspect);

} // namespace visualis
