#pragma once

#include <QDateTime>
#include <QString>
#include <QUuid>

#include <optional>

namespace visualis {

// A still image or video in the library's media/ folder (plan 5.2, 5.9). The file is stored
// under its SHA-256, so the same file imported twice is one asset and renaming the original
// breaks nothing.
struct MediaAsset {
    enum class Kind { Image, Video };
    // The video background's end action (#495). The library stores it by name, so #574 can add
    // "next" without a new column.
    enum class AtEnd { Loop, Hold };
    // How the file meets an output of another shape (#420). fits() says what Default means.
    enum class Scaling { Default, Fill, Fit };

    QUuid id;
    QString contentHash;    // SHA-256, lower-case hex
    QString file;           // relative to media/: "ab/abcdef….mp4"
    QString originalName;   // the imported file's name, for the operator
    Kind kind = Kind::Image;
    int width = 0;
    int height = 0;
    qint64 durationMs = 0;  // videos
    double frameRate = 0;   // videos
    QString codec;          // videos: "H.264", "HEVC", or the FourCC
    QDateTime created;
    AtEnd atEnd = AtEnd::Loop;  // videos
    Scaling scaling = Scaling::Default;
};

QString kindName(MediaAsset::Kind kind);
// Returns "loop" or "hold", the name the library stores.
QString atEndName(MediaAsset::AtEnd atEnd);
// Returns empty for a name this build doesn't know.
std::optional<MediaAsset::AtEnd> atEndFromName(const QString &name);
// Returns "default", "fill" or "fit", the name the library stores.
QString scalingName(MediaAsset::Scaling scaling);
// Returns empty for a name this build doesn't know.
std::optional<MediaAsset::Scaling> scalingFromName(const QString &name);
// Whether the output shows all of the file, with bars, instead of filling itself and cropping the
// file's edges. On Default, an image follows the Still scaling setting (`stillsFit`) and a video fills.
bool fits(MediaAsset::Scaling scaling, MediaAsset::Kind kind, bool stillsFit);
// A length rounded to the nearest second, as m:ss, or as h:mm:ss from one hour up: "5:05",
// "1:02:03".
QString durationText(qint64 ms);

} // namespace visualis
