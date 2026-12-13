#pragma once

#include "deck/pptxpackage.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>

namespace visualis {

struct DeckNotesRead {
    QStringList notes;   // one per slide that shows, in order; empty for a slide with no notes
    QString error;       // empty when the deck could be read
    // The slides whose notes were cut, counting from 1 in deck order, hidden slides included, as
    // PowerPoint numbers them, since that's where the notes get shortened.
    QList<int> cut;
    // The slides whose notes page couldn't be read, numbered as `cut` is: a page that's missing,
    // damaged, refused by PptxPackage::read, or not well-formed XML. They get no notes.
    QList<int> unreadable;
};

// Returns the speaker notes of each slide a .pptx shows (#346), for the stage display. Slides
// come in the order of the deck's slide list. It skips hidden slides because LibreOffice leaves
// them out of the PDF. That keeps the notes in line with the rendered slides. A slide's notes are
// the text on its notes page, one line per paragraph, without the slide's picture, its number,
// or the header, footer and date. Notes longer than overrides::kMaxNotesLength are cut to it, and
// `cut` lists those slides. The error says when the deck's slide list can't be read.
// Check `deck.error()` afterward too. The notes are complete only when it's empty.
DeckNotesRead notesIn(PptxPackage &deck);

// notesIn on the deck at `pptx`, with the read's error. Setting `cancel` stops the read. It
// reports a deck whose parts add up to more than `maxBytesRead` as too large (#488).
DeckNotesRead readDeckNotes(const QString &pptx, const std::atomic_bool *cancel = nullptr,
                            qint64 maxBytesRead = PptxPackage::kMaxBytesRead);

} // namespace visualis
