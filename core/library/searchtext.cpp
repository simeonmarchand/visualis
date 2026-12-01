#include "searchtext.h"

#include <QVarLengthArray>

#include <algorithm>
#include <limits>

namespace visualis {

namespace {

// Dropped, so "I'm" and "Im" are one word however the apostrophe was typed.
bool isApostrophe(QChar c)
{
    return c == u'\'' || c == u'\u2019' || c == u'\u2018' || c == u'\u02BC';   // ' ’ ‘ ʼ
}

// fuzzyScore's weights, after fzf: letters that begin or end a word or follow the last one
// count for more, and a gap costs a little more for each letter it skips.
constexpr int kLetter = 16;
constexpr int kWordStart = 8;
constexpr int kWordEnd = 8;
constexpr int kConsecutive = 8;
constexpr int kGapOpen = 3;
// The whole query in the key as typed, and more again at its start.
constexpr int kInOrder = 16;
constexpr int kAtStart = 16;
constexpr int kNone = std::numeric_limits<int>::min() / 2;   // can't be matched here
constexpr qsizetype kTypoMinLength = 4;   // shorter words would match nearly anything
constexpr qsizetype kMaxQueryLength = 64;   // longer than a title: a lyric line
// How closely each query word matched counts before how its letters are placed: it's
// fuzzyScore's high part, and no placement can carry into it.
constexpr int kClosenessStep = 4096;
static_assert(kClosenessStep > kMaxQueryLength * (kLetter + kWordStart + kWordEnd + kConsecutive) + kInOrder + kAtStart);

bool endsWord(QStringView key, qsizetype i)
{
    return i + 1 == key.size() || key[i + 1] == u' ';
}

bool startsWord(QStringView key, qsizetype i)
{
    return i == 0 || key[i - 1] == u' ';
}

// The best placement of `word`'s letters, in order, within `key`; 0 if they aren't all in
// it. Dynamic programming over (letter of word, position in key).
int subsequenceScore(QStringView key, QStringView word)
{
    const qsizetype n = key.size();
    // prev[j]: the best score with the word's letters so far placed, the last one at key[j].
    QVarLengthArray<int, 128> prev(n, kNone);
    QVarLengthArray<int, 128> cur(n, kNone);
    for (qsizetype i = 0; i < word.size(); ++i) {
        int gapped = kNone;   // the best prev[k] for k <= j-2, less its gap to j
        for (qsizetype j = 0; j < n; ++j) {
            if (i > 0 && j >= 2)
                gapped = std::max(gapped - 1, prev[j - 2] - kGapOpen);
            cur[j] = kNone;
            if (key[j] != word[i])
                continue;
            const int from = i == 0 ? 0 : std::max(j >= 1 ? prev[j - 1] + kConsecutive : kNone, gapped);
            if (from <= kNone / 2)
                continue;
            cur[j] = from + kLetter + (startsWord(key, j) ? kWordStart : 0)
                     + (i + 1 == word.size() && endsWord(key, j) ? kWordEnd : 0);
        }
        std::swap(prev, cur);
    }
    const int best = n > 0 ? *std::max_element(prev.cbegin(), prev.cend()) : kNone;
    return best <= kNone / 2 ? 0 : std::max(best, 1);
}

// Edits (a letter changed, added, dropped, or two swapped) that turn a into b.
int editDistance(QStringView a, QStringView b)
{
    const qsizetype m = a.size(), n = b.size();
    QVarLengthArray<int, 64> before(n + 1), prev(n + 1), cur(n + 1);
    for (qsizetype j = 0; j <= n; ++j)
        prev[j] = int(j);
    for (qsizetype i = 1; i <= m; ++i) {
        cur[0] = int(i);
        for (qsizetype j = 1; j <= n; ++j) {
            const int change = a[i - 1] == b[j - 1] ? 0 : 1;
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + change});
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1])
                cur[j] = std::min(cur[j], before[j - 2] + 1);
        }
        std::swap(before, prev);
        std::swap(prev, cur);
    }
    return prev[n];
}

// `word` with one typo against a word of `key`, or against its start (still being typed); 0
// if none is that close. Better when the first letter is right (it's rarely the one
// mistyped) and when it's the whole word.
int typoScore(QStringView key, QStringView word)
{
    if (word.size() < kTypoMinLength)
        return 0;
    int best = 0;
    for (const QStringView keyWord : key.tokenize(u' ')) {
        for (qsizetype length = word.size() - 1; length <= word.size() + 1; ++length) {
            if (length > keyWord.size() || editDistance(word, keyWord.first(length)) > 1)
                continue;
            best = std::max(best, kLetter * int(word.size()) + (word[0] == keyWord[0] ? kWordStart : 0)
                                      + (length == keyWord.size() ? kWordEnd : 0));
        }
    }
    return best;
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

int fuzzyScore(QStringView key, QStringView queryKey)
{
    if (queryKey.isEmpty() || queryKey.size() > kMaxQueryLength)
        return 0;
    // Per word: 2 as typed, 1 with one typo, 0 with its letters spread out.
    int closeness = 0;
    int placement = 0;
    for (const QStringView word : queryKey.tokenize(u' ')) {
        if (key.contains(word)) {
            closeness += 2;
            placement += subsequenceScore(key, word);
        } else if (const int typo = typoScore(key, word)) {
            closeness += 1;
            placement += typo;
        } else if (const int spread = subsequenceScore(key, word)) {
            placement += spread;
        } else {
            return 0;
        }
    }
    if (key.startsWith(queryKey))
        placement += kInOrder + kAtStart;
    else if (key.contains(queryKey))
        placement += kInOrder;
    return closeness * kClosenessStep + placement;
}

bool hasEveryWord(QStringView key, QStringView queryKey)
{
    if (queryKey.isEmpty())
        return false;
    for (const QStringView word : queryKey.tokenize(u' ')) {
        if (!key.contains(word))
            return false;
    }
    return true;
}

} // namespace visualis
