#pragma once

#include "scripture/bundledsource.h"
#include "scripture/versesource.h"

#include <QString>
#include <QStringList>

#include <memory>

namespace visualis {

// Where this library's Bible text is: the bundled translations, and the ones the church installed
// (#418). With none installed, only `bundledPath` is set.
struct BibleTexts {
    QString bundledPath;
    QString installedPath;
    QStringList installed;   // the registered installed translations, whether their text is there or not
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
    // The installed translation called `translation` in any case, or empty.
    QString installedName(const QString &translation) const;
    // The installed database if it has `abbrev`'s text, or null.
    BundledSource *installedWith(const QString &abbrev);

    const BibleTexts m_texts;
    BundledSource m_bundled;
    std::unique_ptr<BundledSource> m_installed;   // opened on first use
    QStringList m_present;   // the translations in it
};

} // namespace visualis
