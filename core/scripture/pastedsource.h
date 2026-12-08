#pragma once

#include "scripture/bundledsource.h"
#include "scripture/passagepaste.h"
#include "scripture/versesource.h"

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>

#include <optional>

// A reading's pasted text as a VerseSource (Phase 4 spec, section 7, #207).
namespace visualis {

// The bundled translation a pasted whole chapter is counted in: KJV, else the first.
QString countingTranslation(const QList<BundledTranslation> &bundled);

// How many verses each chapter `ranges` touches has in `translation`, as `source` numbers
// them: what parsePastedPassage checks a whole chapter's end against. A chapter the source
// hasn't got isn't counted.
ChapterLengths countChapters(VerseSource &source, const QString &translation, const QList<VerseRange> &ranges);

// Serves a translation the reading has pasted text for (itempassage.h) from that text, read
// against the reading's reference, and every other translation from `bundled`. Text that
// doesn't match the reference is an error, never a guess, so expansion falls back with a
// warning. Made for one expansion: each translation's text is parsed at its first lookup.
class PastedSource final : public VerseSource
{
public:
    // `passage` and `reference` are the reading's. Whole chapters are counted in `bundled`'s
    // `countIn` translation.
    PastedSource(VerseSource &bundled, QJsonObject passage, QList<VerseRange> reference, QString countIn);

    // A pasted translation's verses that fall in `ranges`; an error when there are none.
    PassageResult verses(const QString &translation, const QList<VerseRange> &ranges) override;

private:
    VerseSource &m_bundled;
    QJsonObject m_passage;
    QList<VerseRange> m_reference;
    QString m_countIn;
    std::optional<ChapterLengths> m_lengths;   // counted at the first pasted lookup
    QHash<QString, PassageResult> m_parsed;    // by the pasted text's abbreviation, in capitals
};

} // namespace visualis
