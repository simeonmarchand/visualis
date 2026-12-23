#pragma once

#include "media/mediaasset.h"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

namespace visualis {

// The media library's assets as JSON (plan 5.9). A library export writes them to media.json
// (#352), and its import (#540) reads them back. The files are beside it, named by hash.
//
// {"format": "visualis-media", "version": 1,
//  "assets": [{"id": "…", "hash": "<sha-256>", "file": "ab/<sha-256>.mp4", "originalName": "Snow.mp4",
//              "kind": "image"|"video", "width": 1920, "height": 1080, "durationMs": 61000,
//              "frameRate": 29.97, "codec": "H.264", "endAction": "loop"|"hold",
//              "scaling": "default"|"fill"|"fit", "created": "…"}]}
QByteArray mediaAssetsToJson(const QList<MediaAsset> &assets);

struct MediaJsonResult {
    QList<MediaAsset> assets;
    QString error;          // set when the JSON can't be read as a media list
    QStringList warnings;   // assets that were skipped, for the import report
};
// Skips, with a warning, an asset whose file isn't exactly its hash's path in the media folder,
// so a file can't point outside it.
MediaJsonResult mediaAssetsFromJson(const QByteArray &json);

} // namespace visualis
