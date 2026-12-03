#pragma once

#include "scripture/bundledsource.h"
#include "scripture/expansion.h"
#include "service/service.h"
#include "template/template.h"

#include <QString>

#include <memory>

namespace visualis {

class Library;

// Makes a scripture item's song for liveItem (Phase 4 spec, section 5): its passage from the
// bundled Bibles in the church's default translation, else its fallback, split to fit the
// passage region of the item's template as the audience output lays it out. Runs on the GUI
// thread: a bundled lookup takes about 1 ms (spike P5 finding 2).
class ScriptureExpander
{
public:
    explicit ScriptureExpander(QString biblesPath);
    ~ScriptureExpander();

    // `library` gives the church's translations; without one, KJV then BSB.
    ScriptureExpansion expand(const ServiceItem &item, Library *library, const TemplateSet &templates);

private:
    QString m_biblesPath;
    std::unique_ptr<BundledSource> m_source;   // opened on first use, kept for the next
};

} // namespace visualis
