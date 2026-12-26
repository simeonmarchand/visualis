#pragma once

#include "scripture/biblesource.h"
#include "scripture/expansion.h"
#include "scripture/translationstore.h"
#include "service/service.h"
#include "template/template.h"

#include <QHash>
#include <QSize>
#include <QString>

#include <memory>

namespace visualis {

class Library;

// The church's default and fallback translations, as BibleLibrary has them. A setting that is read late
// must not change a live reading (#611), so ScriptureExpander doesn't read them from the library itself.
struct TranslationChoice {
    QString defaultTranslation = QString::fromLatin1(TranslationStore::kDefaultTranslation);
    QString fallbackTranslation = QString::fromLatin1(TranslationStore::kFallbackTranslation);
};

// Makes a scripture item's song for liveItem (Phase 4 spec, section 5): its passage from the
// bundled or installed Bibles (#418) or the text pasted for it (#207), in the reading's translation (else the
// church's default), then the fallback, split at the breaks the operator moved and to fit
// the passage region of the item's template as the audience output lays it out. Runs on the GUI
// thread: a bundled lookup takes about 1 ms (spike P5 finding 2), but splitting lays the text
// out with QTextLayout again and again, so each expansion is kept until something it depends
// on changes, and a passage is capped at kMaxScriptureVerses.
class ScriptureExpander
{
public:
    explicit ScriptureExpander(const BibleTexts &texts);
    ~ScriptureExpander();

    // `library` gives the credit for each translation's slides. The item's passage gives the layout and the
    // translations to show (readingTranslations). `church` gives what the passage doesn't set. Side by side
    // measures each slide against both columns. `outputSize` is the audience output's size (#509).
    // Text sizes are fractions of the output's height, so the split depends on the output's shape and not on its
    // size. A template with its own shape (#603) is measured at that shape instead.
    ScriptureExpansion expand(const ServiceItem &item, Library *library, const TemplateSet &templates,
                              QSize outputSize, const TranslationChoice &church);
    // Whether an expansion since the last call shows something else because an installed text couldn't be read at
    // that moment (BibleSource::takeUnreadable). It's kept like any other, so that a reading's slides and its
    // editor agree, until BibleLibrary has read the text again and setTexts() drops it.
    bool takeUnreadable();
    // Drops the expansions kept, for another library.
    void forget();
    const BibleTexts &texts() const { return m_texts; }
    // Drops the expansions kept, because a text changed. Verses read before still stand in while the file is
    // locked (BibleSource).
    void setTexts(const BibleTexts &texts);

private:
    BibleTexts m_texts;
    std::unique_ptr<BibleSource> m_source;   // opened on first use, kept for the next
    // By everything an expansion depends on: the item's id, reference, overrides and passage
    // (its layout and translations among them), the template's id and revision, and the output size.
    QHash<QByteArray, ScriptureExpansion> m_made;
};

} // namespace visualis
