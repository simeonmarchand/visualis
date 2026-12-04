#pragma once

#include "scripture/bundledsource.h"
#include "scripture/expansion.h"
#include "service/service.h"
#include "template/template.h"

#include <QHash>
#include <QString>

#include <memory>

namespace visualis {

class Library;

// Makes a scripture item's song for liveItem (Phase 4 spec, section 5): its passage from the
// bundled Bibles in the church's default translation, else its fallback, split to fit the
// passage region of the item's template as the audience output lays it out. Runs on the GUI
// thread: a bundled lookup takes about 1 ms (spike P5 finding 2), but splitting lays the text
// out with QTextLayout again and again, so each expansion is kept until something it depends
// on changes, and a passage is capped at kMaxScriptureVerses.
class ScriptureExpander
{
public:
    explicit ScriptureExpander(QString biblesPath);
    ~ScriptureExpander();

    // `library` gives the church's translations; without one, KJV then BSB. `display` gives the
    // layout and the translations to show, each falling back to the church's fallback; with
    // none, the church's default. Side by side measures each slide against both columns.
    ScriptureExpansion expand(const ServiceItem &item, Library *library, const TemplateSet &templates,
                              const ScriptureDisplay &display = {});
    // Drops the expansions kept, for another library.
    void forget() { m_made.clear(); }

private:
    QString m_biblesPath;
    std::unique_ptr<BundledSource> m_source;   // opened on first use, kept for the next
    // By everything an expansion depends on: the item's id, reference and overrides, the
    // layout and translations, and the template's id and revision.
    QHash<QByteArray, ScriptureExpansion> m_made;
};

} // namespace visualis
