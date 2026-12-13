#pragma once

#include "presentation/presentation.h"

#include <QString>
#include <QUuid>

namespace visualis {

// Whether a presentation item's deck changed since it was imported (#347), so the operator can
// import it again before the service. A change is a different size or modified time; an editor
// saving the deck changes the time. Comparing the stamp needs no read of the deck itself.

// The file at `path` as it is now; null when there's no file there.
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

// Looks at the file, so it can take long on a network volume that stopped answering: call it
// off the GUI thread. DeckWatch does.
DeckState deckState(const DeckSource &source);

} // namespace visualis
