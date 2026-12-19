#pragma once

#include "presentation/presentation.h"

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <optional>

namespace visualis {

// Presentations as JSON (plan 5.9). A library export writes them to presentations/ (#352), and
// its import (#540) reads them back. The slide images aren't in the JSON. Each slide names its
// PNG in the media folder by hash.
//
// {"format": "visualis-presentation", "version": 1, "id": "…", "title": "Advent 3",
//  "sourcePath": "/…/Sermon.pptx",
//  "sourceSize": 48213, "sourceModified": "2026-12-18T22:15:03.250Z",   // absent when not known (#347)
//  "slides": [{"hash": "<sha-256>", "file": "ab/<sha-256>.png", "width": 1280, "height": 720,
//              "notes": "…"}],
//  "created": "…", "updated": "…"}
QByteArray presentationToJson(const Presentation &presentation);

struct PresentationJsonResult {
    std::optional<Presentation> presentation;
    QString error;   // set when the JSON can't be read as a presentation
};
// Refuses a slide whose file isn't exactly its hash's path in the media folder, so a file can't
// point outside it.
PresentationJsonResult presentationFromJson(const QByteArray &json);

} // namespace visualis
