#pragma once

#include "scripture/apibibletext.h"
#include "scripture/bundledsource.h"
#include "scripture/versesource.h"

#include <QCache>
#include <QList>
#include <QString>

#include <memory>

namespace visualis {

// Whether a registered translation's text can be shown, and why not.
enum class TextState {
    Here,
    NotInBuild,   // a bundled one that this build doesn't have
    NotOnMac,     // an installed one, as after restoring a backup on another Mac
    Damaged,
    TooNew,       // a newer Visualis installed it
    Unreadable,   // another program holds the file, or it isn't permitted
    NotFetched,   // a passage that API.Bible hasn't sent yet
    Expired,      // a passage from API.Bible that is too old to show
};
// Why `what` can't be shown, as a sentence for the operator. Empty when it can. `what` is a translation's
// abbreviation, or a passage ("John 3 in NLT") for the two states of API.Bible's text.
QString missingText(const QString &what, TextState state);

struct InstalledText {
    QString abbrev;
    TextState state = TextState::Here;
    int changes = 0;   // counts the times it was installed or removed while the app runs

    bool operator==(const InstalledText &) const = default;
};

// Where this library's Bible text is, for the bundled translations and the ones the church installed
// (#418) or gets from API.Bible (#208). When there are none of those, only `bundledPath` is set.
struct BibleTexts {
    QString bundledPath;
    QString installedPath;
    QList<InstalledText> installed;   // the registered installed translations
    int revision = 0;        // changes when an installed text does, so what was made from the old one is dropped
    QList<ApiText> api;      // the registered API.Bible translations (#208)
    std::shared_ptr<const FetchedChapters> fetched;   // their text; another object whenever a chapter changes

    bool operator==(const BibleTexts &) const = default;
};

// Reads verses from the installed text for an installed translation, from memory for an API.Bible one, and from
// the bundled Bibles for any other. Everything that shows Bible text reads it through this class. Like BundledSource, use it
// on the thread that made it.
//
// When another program locks the file, verses() returns what it read before the lock. So a lock can delay a
// reading that was never rendered, and never puts one that was in the fallback. What was read is forgotten once
// its translation is replaced or removed, or its text is damaged or gone.
class BibleSource final : public VerseSource
{
public:
    explicit BibleSource(const BibleTexts &texts);

    const BibleTexts &texts() const { return m_texts; }
    // Reads from `texts` from now on. What was read before is kept only for a lock, as above.
    void setTexts(const BibleTexts &texts);
    // The same as BundledSource's. A pasted chapter is counted in a bundled translation, never an installed one.
    QString countingTranslation() const { return m_bundled->countingTranslation(); }
    PassageResult verses(const QString &translation, const QList<VerseRange> &ranges) override;
    VerseMatches findVerses(const QString &translation, const QString &text, int limit);
    // Whether a lookup since the last call couldn't read the installed text because the file was locked or
    // couldn't be opened. It may work soon, so what was shown instead should be looked up again.
    bool takeUnreadable();

private:
    // The installed translation in `texts` called `translation`, ignoring case, or null.
    static const InstalledText *findInstalled(const BibleTexts &texts, const QString &translation);
    const ApiText *findApi(const QString &translation) const;
    // The installed database, or null when it can't be opened now.
    BundledSource *installed();
    // Whether the lookup just made in the installed database could be read, and why not.
    TextState stateAfterLookup();

    BibleTexts m_texts;
    std::unique_ptr<BundledSource> m_bundled;
    std::unique_ptr<BundledSource> m_installed;   // opened on first use
    bool m_unreadable = false;
    QCache<QString, PassageResult> m_read;   // by translation and ranges; each costs its number of verses
};

} // namespace visualis
