#pragma once

#include "scripture/versesource.h"

#include <QByteArray>
#include <QList>
#include <QString>

namespace visualis {

// Reads the answers of API.Bible (https://docs.api.bible, #208). This file makes no requests.
// app/scripture/apibibleclient.h does that.

// A Bible that the church's key can use.
struct ApiBible {
    QString id;             // "de4e12af7f28f599-02"
    QString abbreviation;   // the API's own, which its terms ask to be shown: "NKJV"
    QString name;
    QString copyright;      // the full notice; empty when the answer has none

    bool operator==(const ApiBible &) const = default;
};

struct ApiBibleList {
    QList<ApiBible> bibles;
    int skipped = 0;   // entries with no id, abbreviation or name
    QString error;     // why the answer couldn't be read; empty when it was

    bool ok() const { return error.isEmpty(); }
};

struct ApiBibleChapter {
    QList<Verse> verses;   // in verse order, as BundledSource gives them
    int verseCount = 0;   // the number that the answer gives, which may not match `verses`
    QString error;   // why the answer can't be used; `verses` is then empty

    bool ok() const { return error.isEmpty(); }
};

// Reads the answer to GET /bibles.
ApiBibleList parseApiBibleList(const QByteArray &json);

// Reads the answer to GET /bibles/{id}/chapters/{book.chapter} with content-type=json.
//
// The words and punctuation stay exactly as sent, as the terms require. Visualis adds only the tags, and the spaces
// and line ends between words. It leaves out headings, notes and numbers. Text in a style that Visualis doesn't know
// keeps its words without the style. An answer for another chapter, or one without verses, is an error.
ApiBibleChapter parseApiBibleChapter(const QByteArray &json, const QString &book, int chapter);

// What `json`, an answer to either request, is made of, for the log: its keys, tags, styles and attributes, and the
// first verse number that can't be read. It never has words of the text.
QString describeApiBibleAnswer(const QByteArray &json);

} // namespace visualis
