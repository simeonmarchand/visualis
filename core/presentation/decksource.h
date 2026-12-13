#pragma once

#include "presentation/presentation.h"

#include <QList>
#include <QString>
#include <QUuid>

#include <optional>

namespace visualis {

class Library;
struct ServiceItem;

// Whether a presentation item's deck changed since it was imported (#347), so the operator can
// import it again before the service. A change is a different size or modified time; an editor
// saving the deck changes the time. Comparing the stamp needs no read of the deck itself.

// The file at `path` as it is now; empty when there's no file there.
std::optional<DeckStamp> stampOf(const QString &path);

enum class DeckState {
    Unknown,     // no deck file is known, or the presentation was imported before #347
    Unchanged,
    Changed,
    Missing,     // the deck file isn't there any more
};

// A presentation item's deck, read from the library.
struct DeckSource {
    QUuid item;          // the service item
    QString title;       // the item's title
    QString path;        // the deck it was converted from
    DeckStamp imported;  // the deck as it was when converted
    bool operator==(const DeckSource &) const = default;
};

// Looks at the file, so it can take long on a network volume that stopped answering: call it
// off the GUI thread.
DeckState deckState(const DeckSource &source);

// The presentation items in `items` whose presentation names a deck file, in order. Reads the
// library only.
QList<DeckSource> deckSources(Library &library, const QList<ServiceItem> &items);

// Those of `sources` whose deck changed since it was imported, for the pre-service check (#354).
// Looks at each file, as deckState does.
QList<DeckSource> changedDecks(const QList<DeckSource> &sources);

} // namespace visualis
