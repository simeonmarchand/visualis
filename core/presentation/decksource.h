#pragma once

#include "presentation/presentation.h"

#include <QString>
#include <QUuid>

namespace visualis {

// Whether a presentation item's deck changed since it was imported (#347), so the operator can
// import it again before the service. A different size or modified time counts as a change. An
// editor saving the deck changes the time. Comparing the stamp doesn't read the deck's contents.

// The file at `path` as it is now, or null when there's no file there. For a folder of slide
// images (#515), the images in it as they are now.
DeckStamp stampOf(const QString &path);

enum class DeckState {
    Unknown,     // no deck file is known, or the presentation was imported before #347
    Unchanged,
    Changed,
    Missing,     // the deck file isn't there any more
};

// A presentation item's deck.
struct DeckSource {
    QUuid item;           // the service item
    QUuid presentation;   // the item's ref
    QString title;        // the item's title
    QString path;         // the deck it was converted from
    DeckStamp imported;   // the deck as it was when converted
    bool operator==(const DeckSource &) const = default;
};

// Reads the file's size and modified time, so it can block on a network volume that stopped
// answering. Call it off the GUI thread, as DeckWatch does.
DeckState deckState(const DeckSource &source);

} // namespace visualis
