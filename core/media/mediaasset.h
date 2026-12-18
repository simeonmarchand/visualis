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
    // What a video background does when it reaches its end (#495). Stored by name, so #420 can
    // add "next" without a new column.
    enum class AtEnd { Loop, Hold };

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
};

QString kindName(MediaAsset::Kind kind);
// "loop" or "hold", as the library stores it.
QString atEndName(MediaAsset::AtEnd atEnd);
// Empty for a name this build doesn't know.
std::optional<MediaAsset::AtEnd> atEndFromName(const QString &name);
// A length rounded to the nearest second, as m:ss, or as h:mm:ss from one hour up: "5:05",
// "1:02:03".
QString durationText(qint64 ms);

} // namespace visualis
