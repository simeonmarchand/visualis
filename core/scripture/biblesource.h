#pragma once

#include "scripture/bundledsource.h"
#include "scripture/versesource.h"

#include <QList>
#include <QString>

#include <memory>

namespace visualis {

// Whether a registered translation's text is here, and why not.
enum class TextState {
    Here,
    NotInBuild,   // a bundled one that this build doesn't have
    NotOnMac,     // an installed one, as after restoring a backup on another Mac
    Damaged,
    TooNew,       // a newer Visualis installed it
    Unreadable,   // another program holds the file, or it isn't permitted
};
// Why `abbrev` can't be shown, as a sentence for the operator. Empty when its text is here.
QString missingText(const QString &abbrev, TextState state);

struct InstalledText {
    QString abbrev;
    TextState state = TextState::Here;

    bool operator==(const InstalledText &) const = default;
};

// Where this library's Bible text is: the bundled translations, and the ones the church installed
// (#418). With none installed, only `bundledPath` is set.
struct BibleTexts {
    QString bundledPath;
    QString installedPath;
    QList<InstalledText> installed;   // the registered installed translations
    int revision = 0;        // changes when an installed text does, so what was made from the old one is dropped

    bool operator==(const BibleTexts &) const = default;
};

// Verses from the installed text for an installed translation, and from the bundled Bibles for any
// other. Everything that shows Bible text reads it here. Use it on the thread that made it, as
// BundledSource.
class BibleSource final : public VerseSource
{
public:
    explicit BibleSource(const BibleTexts &texts);

    const BibleTexts &texts() const { return m_texts; }
    // As BundledSource's. A pasted chapter is counted in a bundled translation, never an installed one.
    QString countingTranslation() const { return m_bundled.countingTranslation(); }
    PassageResult verses(const QString &translation, const QList<VerseRange> &ranges) override;
    VerseMatches findVerses(const QString &translation, const QString &text, int limit);

private:
    // The installed translation called `translation` in any case, or null.
    const InstalledText *findInstalled(const QString &translation) const;
    // The installed database, or null when it can't be opened now.
    BundledSource *installed();

    const BibleTexts m_texts;
    BundledSource m_bundled;
    std::unique_ptr<BundledSource> m_installed;   // opened on first use
};

} // namespace visualis
