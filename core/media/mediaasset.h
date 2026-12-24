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
    // The video background's end action (#495). Next moves to the next file in the media playlist the
    // video was started from (#574). The library stores the action by name.
    enum class AtEnd { Loop, Hold, Next };
    // How the file is sized to an output of another shape (#420). fits() says what Default means.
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
    // Images only. How long the still stays up before the next file in its media playlist (#574). 0
    // means it stays until something replaces it. medialimits.h has the limits.
    qint64 stillMs = 0;
};

QString kindName(MediaAsset::Kind kind);
// Returns "loop", "hold" or "next", the name the library stores.
QString atEndName(MediaAsset::AtEnd atEnd);
// Returns empty for a name this build doesn't know.
std::optional<MediaAsset::AtEnd> atEndFromName(const QString &name);
// Returns "default", "fill" or "fit", the name the library stores.
QString scalingName(MediaAsset::Scaling scaling);
// Returns empty for a name this build doesn't know.
std::optional<MediaAsset::Scaling> scalingFromName(const QString &name);
// Whether the output shows all of the file, with bars, instead of cropping the file to fill. On
// Default, an image follows the Still scaling setting (`stillsFit`) and a video fills.
bool fits(MediaAsset::Scaling scaling, MediaAsset::Kind kind, bool stillsFit);
// A length rounded to the nearest second, as m:ss, or as h:mm:ss from one hour up: "5:05",
// "1:02:03".
QString durationText(qint64 ms);
// A length in words, for example "10 seconds", "2 minutes" or "2 min 30 s".
QString lengthInWords(int seconds);

} // namespace visualis
