#include "scripture/books.h"

#include <QHash>
#include <QRegularExpression>

namespace visualis {

const QList<ScriptureBook> &scriptureBooks()
{
    static const QList<ScriptureBook> all{
        {"GEN", "Genesis", 50, {"gen", "gn", "ge"}},
        {"EXO", "Exodus", 40, {"exo", "ex", "exod"}},
        {"LEV", "Leviticus", 27, {"lev", "lv", "le"}},
        {"NUM", "Numbers", 36, {"num", "nm", "nu"}},
        {"DEU", "Deuteronomy", 34, {"deu", "dt", "deut"}},
        {"JOS", "Joshua", 24, {"jos", "josh", "jsh"}},
        {"JDG", "Judges", 21, {"jdg", "judg", "jg"}},
        {"RUT", "Ruth", 4, {"rut", "ru", "rth"}},
        {"1SA", "1 Samuel", 31, {"1 sa", "1 sam", "1 sm"}},
        {"2SA", "2 Samuel", 24, {"2 sa", "2 sam", "2 sm"}},
        {"1KI", "1 Kings", 22, {"1 ki", "1 kgs", "1 kin"}},
        {"2KI", "2 Kings", 25, {"2 ki", "2 kgs", "2 kin"}},
        {"1CH", "1 Chronicles", 29, {"1 ch", "1 chr", "1 chron"}},
        {"2CH", "2 Chronicles", 36, {"2 ch", "2 chr", "2 chron"}},
        {"EZR", "Ezra", 10, {"ezr"}},
        {"NEH", "Nehemiah", 13, {"neh", "ne"}},
        {"EST", "Esther", 10, {"est", "esth", "es"}},
        {"JOB", "Job", 42, {"job", "jb"}},
        {"PSA", "Psalms", 150, {"psa", "psalm", "ps", "pss", "psm"}},
        {"PRO", "Proverbs", 31, {"pro", "prov", "prv", "pr"}},
        {"ECC", "Ecclesiastes", 12, {"ecc", "eccl", "eccles", "qoh"}},
        {"SNG", "Song of Solomon", 8, {"sng", "song", "song of songs", "sos", "so", "canticles", "song of sol"}},
        {"ISA", "Isaiah", 66, {"isa", "is"}},
        {"JER", "Jeremiah", 52, {"jer", "jr"}},
        {"LAM", "Lamentations", 5, {"lam", "la"}},
        {"EZK", "Ezekiel", 48, {"ezk", "ezek", "eze"}},
        {"DAN", "Daniel", 12, {"dan", "dn", "da"}},
        {"HOS", "Hosea", 14, {"hos", "ho"}},
        {"JOL", "Joel", 3, {"jol", "jl"}},
        {"AMO", "Amos", 9, {"amo", "am"}},
        {"OBA", "Obadiah", 1, {"oba", "obad", "ob"}},
        {"JON", "Jonah", 4, {"jon", "jnh"}},
        {"MIC", "Micah", 7, {"mic", "mi"}},
        {"NAM", "Nahum", 3, {"nam", "nah", "na"}},
        {"HAB", "Habakkuk", 3, {"hab", "hb"}},
        {"ZEP", "Zephaniah", 3, {"zep", "zeph", "zp"}},
        {"HAG", "Haggai", 2, {"hag", "hg"}},
        {"ZEC", "Zechariah", 14, {"zec", "zech", "zc"}},
        {"MAL", "Malachi", 4, {"mal", "ml"}},
        {"MAT", "Matthew", 28, {"mat", "matt", "mt"}},
        {"MRK", "Mark", 16, {"mrk", "mk", "mr"}},
        {"LUK", "Luke", 24, {"luk", "lk", "lu"}},
        {"JHN", "John", 21, {"jhn", "jn", "joh"}},
        {"ACT", "Acts", 28, {"act", "ac", "acts of the apostles"}},
        {"ROM", "Romans", 16, {"rom", "ro", "rm"}},
        {"1CO", "1 Corinthians", 16, {"1 co", "1 cor"}},
        {"2CO", "2 Corinthians", 13, {"2 co", "2 cor"}},
        {"GAL", "Galatians", 6, {"gal", "ga"}},
        {"EPH", "Ephesians", 6, {"eph", "ephes"}},
        {"PHP", "Philippians", 4, {"php", "phil"}},
        {"COL", "Colossians", 4, {"col"}},
        {"1TH", "1 Thessalonians", 5, {"1 th", "1 thess", "1 thes"}},
        {"2TH", "2 Thessalonians", 3, {"2 th", "2 thess", "2 thes"}},
        {"1TI", "1 Timothy", 6, {"1 ti", "1 tim", "1 tm"}},
        {"2TI", "2 Timothy", 4, {"2 ti", "2 tim", "2 tm"}},
        {"TIT", "Titus", 3, {"tit", "ti"}},
        {"PHM", "Philemon", 1, {"phm", "philem", "pm"}},
        {"HEB", "Hebrews", 13, {"heb"}},
        {"JAS", "James", 5, {"jas", "jm"}},
        {"1PE", "1 Peter", 5, {"1 pe", "1 pet", "1 pt"}},
        {"2PE", "2 Peter", 3, {"2 pe", "2 pet", "2 pt"}},
        {"1JN", "1 John", 5, {"1 jn", "1 jo", "1 jhn"}},
        {"2JN", "2 John", 1, {"2 jn", "2 jo", "2 jhn"}},
        {"3JN", "3 John", 1, {"3 jn", "3 jo", "3 jhn"}},
        {"JUD", "Jude", 1, {"jud", "jd"}},
        {"REV", "Revelation", 22, {"rev", "re", "rv", "revelations", "apocalypse"}},
    };
    return all;
}

QString foldBookName(const QString &name)
{
    static const QRegularExpression space(QStringLiteral("[.\\s]+"));
    static const QRegularExpression ordinal(QStringLiteral("^(iii|ii|i|first|second|third|1st|2nd|3rd)\\s+"));
    static const QRegularExpression numbered(QStringLiteral("^([123])\\s*"));
    static const QHash<QString, QString> ordinals{{"i", "1"}, {"ii", "2"}, {"iii", "3"}, {"first", "1"},
                                                  {"second", "2"}, {"third", "3"}, {"1st", "1"}, {"2nd", "2"}, {"3rd", "3"}};
    QString s = name.toLower().replace(space, QStringLiteral(" ")).trimmed();
    if (const auto m = ordinal.match(s); m.hasMatch())
        s = ordinals.value(m.captured(1)) + QLatin1Char(' ') + s.mid(m.capturedEnd());
    return s.replace(numbered, QStringLiteral("\\1 "));
}

const ScriptureBook *scriptureBookByName(const QString &name)
{
    static const QHash<QString, const ScriptureBook *> map = [] {
        QHash<QString, const ScriptureBook *> m;
        for (const ScriptureBook &b : scriptureBooks()) {
            m.insert(foldBookName(QString::fromLatin1(b.name)), &b);
            for (const QString &alias : b.aliases)
                m.insert(foldBookName(alias), &b);
        }
        return m;
    }();
    return map.value(foldBookName(name));
}

BookMatch findScriptureBook(const QString &name)
{
    if (const ScriptureBook *book = scriptureBookByName(name))
        return {book, {}};
    static const QList<std::pair<QString, const ScriptureBook *>> fullNames = [] {
        QList<std::pair<QString, const ScriptureBook *>> names;
        for (const ScriptureBook &b : scriptureBooks())
            names.append({foldBookName(QString::fromLatin1(b.name)), &b});
        return names;
    }();
    const QString key = foldBookName(name);
    BookMatch match;
    if (QString(key).remove(QLatin1Char(' ')).size() >= 2)   // one letter is too little to go on
        for (const auto &[full, book] : fullNames)
            if (full.startsWith(key))
                match.candidates << book;
    if (match.candidates.size() == 1)
        match.book = match.candidates.takeFirst();
    return match;
}

const ScriptureBook *scriptureBookByCode(const QString &code)
{
    for (const ScriptureBook &b : scriptureBooks())
        if (code == QLatin1String(b.code))
            return &b;
    return nullptr;
}

} // namespace visualis
