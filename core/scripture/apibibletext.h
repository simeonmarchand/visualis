#pragma once

#include "scripture/versesource.h"

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <memory>
#include <utility>

namespace visualis {

// The chapters fetched from API.Bible (#208, Phase 4 spec section 8). The app reads them from memory, so a damaged or
// missing file can't remove a reading. The file only keeps them until the app starts again.

struct ChapterId {
    QString bibleId;   // API.Bible's id: "de4e12af7f28f599-02"
    QString book;      // "JHN"
    int chapter = 0;

    bool operator==(const ChapterId &) const = default;
    friend size_t qHash(const ChapterId &id, size_t seed = 0) { return qHashMulti(seed, id.bibleId, id.book, id.chapter); }
};

struct FetchedChapter {
    QDateTime fetchedAt;   // UTC
    bool absent = false;   // API.Bible has no such chapter in this Bible
    QList<Verse> verses;   // empty when it's absent, and when its text was deleted for its age

    bool operator==(const FetchedChapter &) const = default;
};
using FetchedChapters = QHash<ChapterId, FetchedChapter>;

// API.Bible recommends fetching stored text again every 14 days and requires it every 30.
enum class TextAge { Fresh, Due, Expired };
constexpr int kTextDueDays = 14;
constexpr int kTextExpiredDays = 30;
TextAge textAge(const QDateTime &fetchedAt, const QDateTime &now);

// Deletes the text that is too old to show. The record of when a chapter was fetched stays for a while, so that a
// reading can say its text is too old. Returns whether any text was deleted.
bool deleteOldText(FetchedChapters &chapters, const QDateTime &now);

// A registered API.Bible translation.
struct ApiText {
    QString abbrev;
    QString bibleId;

    bool operator==(const ApiText &) const = default;
};

// The text in `texts` of the translation `abbrev`, ignoring case, or null.
const ApiText *findApiText(const QList<ApiText> &texts, const QString &abbrev);

// The chapters that `ranges` name, each once, in order. Chapters past the end of the book are left out.
QList<std::pair<QString, int>> chaptersIn(const QList<VerseRange> &ranges);

// Reads `ranges` of `text` from `chapters` by the rules of VerseSource. Returns an error that gives the reason when a
// chapter is missing or too old to show.
PassageResult fetchedVerses(const FetchedChapters &chapters, const ApiText &text, const QList<VerseRange> &ranges,
                            const QDateTime &now);

// "api-bibles.sqlite" in the library's folder. This file is separate from the library, so that licensed text never
// goes into a backup or an export. Only this user may read it.
QString apiBiblesPath(const QString &libraryFolder);

struct ApiBiblesFile {
    enum class State {
        Ok,           // also when there's no file yet
        Damaged,
        TooNew,       // a newer Visualis wrote it
        Unreadable,   // locked by another program, or not permitted; it may work later
    };
    State state = State::Ok;
    FetchedChapters chapters;
};
ApiBiblesFile readApiBibles(const QString &path);

// Replaces the file's whole contents with `chapters`, without any text that is too old to show. If the write fails,
// the file doesn't change. A damaged file is replaced, since everything in it can be fetched again. No file is created
// when there are no chapters. Returns an error, or an empty string. Both functions can wait for another program's
// lock, so call them off the GUI thread.
QString writeApiBibles(const QString &path, const FetchedChapters &chapters, const QDateTime &now);

} // namespace visualis
