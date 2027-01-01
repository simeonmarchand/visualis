#pragma once

#include "scripture/reference.h"

#include <QList>
#include <QString>

namespace visualis {

struct Verse {
    QString book;        // code: "JHN"
    int chapter = 0;
    int verse = 0;       // 0 is a psalm title
    int verseEnd = 0;    // greater than `verse` for merged verses
    bool paragraph = false;
    QString text;
    QString markup;      // <wj> <i> <sc> <br>; everything else escaped
    bool missing = false;   // the translation leaves this verse out (Acts 8:37 in WEB)

    bool operator==(const Verse &) const = default;
};

struct Passage {
    QString translation;   // abbreviation: "KJV"
    QList<VerseRange> ranges;
    QList<Verse> verses;   // in reading order
    bool fromApiBible = false;   // the verses were fetched from API.Bible, not pasted or on this Mac (#208)
};

struct PassageResult {
    Passage passage;
    QString error;   // for the operator: "John 3 has 36 verses in KJV, not 40"; empty on success

    bool ok() const { return error.isEmpty(); }
};

// Where verse text comes from (spec section 1, ADR 0003): the bundled database, an API cache,
// pasted text, or later a licensed file. Nothing above this interface knows which.
class VerseSource
{
public:
    virtual ~VerseSource() = default;

    // Returns the verses of `ranges` in `translation`, range by range in the order written, so a
    // verse that two ranges name appears twice (#307). Returns an error when the translation lacks
    // a book, chapter or start verse that the ranges name. An end verse past its chapter's end
    // stops at the translation's last verse, with no error (#340).
    virtual PassageResult verses(const QString &translation, const QList<VerseRange> &ranges) = 0;
};

} // namespace visualis
