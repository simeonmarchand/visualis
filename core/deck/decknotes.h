#pragma once

#include <QString>
#include <QStringList>

#include <atomic>

namespace visualis {

struct DeckNotesRead {
    QStringList notes;   // one per slide that shows, in order; empty for a slide with no notes
    QString error;       // empty when the deck could be read
};

// Returns the speaker notes of each slide a .pptx shows (#346), for the stage display. Slides
// come in the order of the deck's slide list. Hidden slides are skipped, because LibreOffice
// leaves them out of the PDF, so the notes line up with the rendered slides. A slide's notes are
// the text on its notes page, a line per paragraph, leaving out the slide's picture, its number,
// and the header, footer and date. Each slide's notes are cut at overrides::kMaxNotesLength.
// Setting `cancel` stops the read. A deck whose parts add up to more than `maxBytesRead` is
// reported as too large (#488).
DeckNotesRead readDeckNotes(const QString &pptx, const std::atomic_bool *cancel = nullptr,
                            qint64 maxBytesRead = 256 * 1024 * 1024);

} // namespace visualis
