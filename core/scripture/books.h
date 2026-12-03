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
    QStringList aliases;   // lowercase, as people type them; the name and code are matched too
};

// The canon in order, Genesis to Revelation.
const QList<ScriptureBook> &scriptureBooks();

// The book with this code ("JHN"), or null.
const ScriptureBook *scriptureBookByCode(const QString &code);

// "I Cor." -> "1 cor", "1Co" -> "1 co", "First  John" -> "1 john".
QString foldBookName(const QString &name);

// The book whose name, code or alias folds to `folded` exactly, or null. No prefix matching.
const ScriptureBook *scriptureBookByFoldedName(const QString &folded);

} // namespace visualis
