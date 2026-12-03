#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace visualis {

// One book of the 66-book canon, from spikes/scripture/books.py.
struct ScriptureBook {
    const char *code;      // the USFX/Paratext code the Bible data uses: "JHN", "1CO"
    const char *name;      // display name: "John", "1 Corinthians"
    int chapters;
    QStringList aliases;   // lowercase, as people type them, the code among them; the name is matched too
};

// The canon in order, Genesis to Revelation.
const QList<ScriptureBook> &scriptureBooks();

// The book with this code ("JHN"), or null.
const ScriptureBook *scriptureBookByCode(const QString &code);

// "I Cor." -> "1 cor", "1Co" -> "1 co", "First  John" -> "1 john".
QString foldBookName(const QString &name);

// The book whose name or alias folds to the same as `name`, or null. No prefix matching.
const ScriptureBook *scriptureBookByName(const QString &name);

// A name as an operator types it: a name or alias, else a unique prefix of a full name
// ("Phili" is Philippians). `book` is null when it isn't one book: `candidates` then holds
// the books it could be ("Ju": Judges, Jude), or none when it's unknown.
struct BookMatch {
    const ScriptureBook *book = nullptr;
    QList<const ScriptureBook *> candidates;
};
BookMatch findScriptureBook(const QString &name);

} // namespace visualis
