#pragma once

#include "scripture/bundledsource.h"
#include "scripture/expansion.h"
#include "service/service.h"
#include "template/template.h"

#include <QHash>
#include <QSize>
#include <QString>

#include <memory>

namespace visualis {

class Library;

// Makes a scripture item's song for liveItem (Phase 4 spec, section 5): its passage from the
// bundled Bibles or the text pasted for it (#207), in the reading's translation (else the
// church's default), then the fallback, split at the breaks the operator moved and to fit
// the passage region of the item's template as the audience output lays it out. Runs on the GUI
// thread: a bundled lookup takes about 1 ms (spike P5 finding 2), but splitting lays the text
// out with QTextLayout again and again, so each expansion is kept until something it depends
// on changes, and a passage is capped at kMaxScriptureVerses.
class ScriptureExpander
{
public:
    explicit ScriptureExpander(QString biblesPath);
    ~ScriptureExpander();

    // `library` gives the church's translations; without one, KJV then BSB. The item's passage
    // gives the layout and the translations to show (readingTranslations). Side by side
    // measures each slide against both columns.
    ScriptureExpansion expand(const ServiceItem &item, Library *library, const TemplateSet &templates);
    // The audience output's width / height (#509): readings are split to fit that shape. 16:9
    // until set; a value that isn't a positive number is ignored.
    void setAspect(qreal aspect);
    // Drops the expansions kept, for another library.
    void forget() { m_made.clear(); }
    QString biblesPath() const { return m_biblesPath; }

private:
    QString m_biblesPath;
    std::unique_ptr<BundledSource> m_source;   // opened on first use, kept for the next
    // The audience's shape at 1080 lines: text sizes are fractions of the height, so only the shape matters.
    QSize m_outputSize{1920, 1080};
    // By everything an expansion depends on: the item's id, reference, overrides and passage
    // (its layout and translations among them), the template's id and revision, and the output size.
    QHash<QByteArray, ScriptureExpansion> m_made;
};

} // namespace visualis
