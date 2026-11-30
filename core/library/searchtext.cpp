#include "searchtext.h"

namespace visualis {

namespace {

// Dropped, so "I'm" and "Im" are one word however the apostrophe was typed.
bool isApostrophe(QChar c)
{
    return c == u'\'' || c == u'\u2019' || c == u'\u2018' || c == u'\u02BC';   // ' ’ ‘ ʼ
}

} // namespace

QString searchKey(const QString &text)
{
    // Compatibility decomposition splits accents off their letters (é is e + U+0301) so they
    // can be dropped, and turns ligatures and full-width forms into plain letters.
    const QString folded = text.normalized(QString::NormalizationForm_KD).toCaseFolded();
    QString key;
    key.reserve(folded.size());
    bool gap = false;
    for (const QChar c : folded) {
        if (c.category() == QChar::Mark_NonSpacing || isApostrophe(c))
            continue;
        if (!c.isLetterOrNumber()) {
            gap = true;
            continue;
        }
        if (gap && !key.isEmpty())
            key += u' ';
        gap = false;
        if (c == u'ß')   // case folding maps it to "ss", but QString::toCaseFolded doesn't
            key += QStringLiteral("ss");
        else
            key += c;
    }
    return key;
}

bool hasEveryWord(const QString &key, const QString &queryKey)
{
    if (queryKey.isEmpty())
        return false;
    for (const QStringView word : QStringView(queryKey).tokenize(u' ')) {
        if (!key.contains(word))
            return false;
    }
    return true;
}

} // namespace visualis
