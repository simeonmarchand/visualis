#include "scripture/rangebounds.h"

#include "scripture/books.h"

#include <limits>

namespace visualis {

namespace {

QString plural(int n, const char *word)
{
    return QStringLiteral("%1 %2%3").arg(n).arg(QLatin1String(word), n == 1 ? QString() : QStringLiteral("s"));
}

} // namespace

RangeBounds resolveRange(const VerseRange &r, const QString &translation, const BookSizes &sizes)
{
    const auto failed = [](const QString &error) { return RangeBounds{0, 0, error}; };
    const auto chapterName = [&r](int chapter) { return formatReference({VerseRange{r.book, chapter, {}, chapter, {}}}); };
    const auto notThere = [&](int chapter, int last, int verse) {
        return failed(QStringLiteral("%1 has %2 in %3, not %4.")
                          .arg(chapterName(chapter), plural(last, "verse"), translation).arg(verse));
    };

    const ScriptureBook *book = scriptureBookByCode(r.book);
    const QString name = book ? QString::fromUtf8(book->name) : r.book;
    const int lastChapter = sizes.lastChapter(r.book);
    if (lastChapter == 0)
        return failed(QStringLiteral("%1 doesn't have %2.").arg(translation, name));
    for (int c : {r.startChapter, r.endChapter})
        if (c < 1 || c > lastChapter)
            return failed(QStringLiteral("%1 has %2 in %3, not %4.").arg(name, plural(lastChapter, "chapter"), translation).arg(c));
    const int startLast = sizes.lastVerse(r.book, r.startChapter);
    const int endLast = r.endChapter == r.startChapter ? startLast : sizes.lastVerse(r.book, r.endChapter);
    for (const auto &[chapter, last] : {std::pair{r.startChapter, startLast}, std::pair{r.endChapter, endLast}})
        if (last == 0)
            return failed(QStringLiteral("%1 doesn't have %2.").arg(translation, chapterName(chapter)));
    if (r.startVerse && (*r.startVerse < 1 || *r.startVerse > startLast))
        return notThere(r.startChapter, startLast, *r.startVerse);
    if (r.endVerse && *r.endVerse < 1)
        return notThere(r.endChapter, endLast, *r.endVerse);
    return {r.startVerse.value_or(1) == 1 ? 0 : *r.startVerse, r.endVerse.value_or(std::numeric_limits<int>::max()), {}};
}

} // namespace visualis
