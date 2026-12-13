#pragma once

#include <QDateTime>
#include <QList>
#include <QSize>
#include <QString>
#include <QUuid>

namespace visualis {

// The deck file as it was when it was imported (#347): its size and last-modified time. A
// presentation imported before #347 has a null stamp, so whether its deck changed isn't known.
struct DeckStamp {
    qint64 size = -1;
    QDateTime modified;   // UTC
    bool isNull() const { return size < 0 || !modified.isValid(); }
    bool operator==(const DeckStamp &) const = default;
};

// One rendered slide of a deck (#345), stored as a PNG in the media folder and named by its SHA-256.
struct PresentationSlide {
    QString contentHash;
    QString file;   // relative to media/: mediaFileFor(contentHash, "png")
    QSize size;
    QString notes;   // the deck's speaker notes for this slide, for the stage display (#346)
    bool operator==(const PresentationSlide &) const = default;
};

// A deck as rendered slides (plan 5.2, 5.7). A service item of kind Presentation refers to it
// by id. The slides can't be edited. To change them, the pastor edits the deck and imports it again.
struct Presentation {
    QUuid id;                  // null until first saved
    QString title;
    QString sourcePath;        // the deck it was converted from, for re-import (#347)
    DeckStamp sourceStamp;     // that deck as it was just before it was converted
    QList<PresentationSlide> slides;
    QDateTime created;         // set by PresentationStore, UTC
    QDateTime updated;
    bool operator==(const Presentation &) const = default;
};

} // namespace visualis
