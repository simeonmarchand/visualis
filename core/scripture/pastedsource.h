#pragma once

#include "scripture/passagepaste.h"
#include "scripture/versesource.h"
#include "service/service.h"

#include <QHash>
#include <QList>
#include <QString>

#include <optional>

namespace visualis {

// Serves a translation a reading has pasted text for (itempassage.h, Phase 4 spec section 7,
// #207) from that text, read against the reading's reference, and every other translation
// from `bundled`. Text that doesn't match the reference is an error, never a guess, so
// expansion falls back with a warning. The parser's warnings (headings and notes it dropped)
// aren't passed on: the operator saw them in PastePassageDialog's preview. Made for one
// expansion: each translation's text is parsed at its first lookup.
class PastedSource final : public VerseSource
{
public:
    // Whole chapters are counted in `bundled`'s `countIn` translation.
    PastedSource(VerseSource &bundled, const ServiceItem &reading, QString countIn);

    // Returns the verses of a pasted translation that fall in `ranges`, range by range. Returns an
    // error when no verse falls in them.
    PassageResult verses(const QString &translation, const QList<VerseRange> &ranges) override;

private:
    VerseSource &m_bundled;
    const ServiceItem &m_reading;
    QString m_countIn;
    // Read at the first pasted lookup, so a reading with nothing pasted doesn't parse its reference again.
    std::optional<QList<VerseRange>> m_reference;
    ChapterLengths m_lengths;
    QHash<QString, PassageResult> m_parsed;   // by the pasted text's abbreviation, in capitals
};

} // namespace visualis
