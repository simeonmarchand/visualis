#pragma once

#include "scripture/passagepaste.h"
#include "scripture/versesource.h"
#include "service/service.h"

#include <QHash>
#include <QList>
#include <QString>

namespace visualis {

// Serves a translation a reading has pasted text for (itempassage.h, Phase 4 spec section 7,
// #207) from that text, and every other translation from `bundled`. The text is read against
// the reference it was pasted for (the reading's, for text from before #210), which must name
// the reading's verses. Text pasted for other verses never shows. Text that doesn't match the
// reference it was pasted for is an error, never a guess, so expansion falls back with a
// warning. The parser's warnings about dropped headings and notes aren't passed on, because the
// operator saw them in PastePassageDialog's preview. Each instance is made for one expansion and
// parses each translation's text at its first lookup.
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
    QHash<QString, PassageResult> m_parsed;   // by the pasted text's abbreviation, in capitals
};

} // namespace visualis
