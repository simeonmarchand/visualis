#pragma once

#include "live/rendereditem.h"
#include "media/mediaresolve.h"
#include "service/service.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace visualis {

// What goes on paper when the operator prints a service or a song (#432). It is made from LiveItems, so
// the words and their order match what plays. SheetPrinter lays it out.

// These are the labels that PrintSheet::total and PrintWords::notPlayed have on the page.
inline const QString kPlannedTotalLabel = QStringLiteral("Planned total");
inline const QString kNotPlayedLabel = QStringLiteral("Not in this order");

// One line of a service's order.
struct PrintRow {
    bool heading = false;   // a header item; it has only a title
    int number = 0;         // counts the items, not the headings
    QString title;
    QString detail;         // "Verse 1, Chorus · Key: G", "John 3:16 · KJV", "12 slides", "0:30" or ""
    QString length;         // the planned length, "5:00"; empty for none

    bool operator==(const PrintRow &) const = default;
};

// Words that stay together on a page. They are a group of a song, a verse of a reading, or a text item.
struct PrintBlock {
    QString label;   // the group's; empty for the others
    QString text;    // plain, with '\n' between lines

    bool operator==(const PrintBlock &) const = default;
};

// One item's words.
struct PrintWords {
    QString title;               // empty when the sheet's title already names it
    QString detail;              // "Order: Verse 1, Chorus", "John 3:16 · KJV"; may be empty
    QList<PrintBlock> blocks;    // each group once, in the order it is first played
    QList<PrintBlock> notPlayed; // a library song's groups that its default arrangement leaves out
    QStringList credits;         // creditLine()'s lines, or the reading's attribution unless `detail` already says it

    bool operator==(const PrintWords &) const = default;
};

struct PrintSheet {
    QString title;
    QString subtitle;        // a service's date
    QList<PrintRow> rows;    // a service's order; empty for a song
    QString total;           // the planned lengths added up; empty when no item has one
    QList<PrintWords> words;
    // The fields below are for the operator and aren't on the page.
    QStringList problems;    // the items whose words are missing or cut short, and why; only with the words
    QList<QUuid> songs;      // the library songs it was made from

    bool operator==(const PrintSheet &) const = default;
};

// `items` has one entry for each of the service's items, in order. `media` gives the videos' lengths.
// `withWords` adds the words of each song, reading and text item. A reading in more than one translation
// prints only the first one.
PrintSheet servicePrintSheet(const Service &service, const QList<RenderedItem> &items, const MediaSnapshot &media,
                             bool withWords);

// `song` is from liveSong(), without disabled slides. `templates` is the set that it was rendered with. The
// groups that `song` doesn't play are rendered with it too.
PrintSheet songPrintSheet(const LiveItem &song, const TemplateSet &templates);

} // namespace visualis
