#include "scripture/scriptureexpander.h"

#include "live/liveitem.h"
#include "scripture/layouttextmeasure.h"
#include "scripture/translationstore.h"

#include <algorithm>

namespace visualis {

namespace {

// The audience output's shape: outputs don't report theirs to the service list yet, so this
// assumes 16:9. Text sizes are fractions of the height, so only the shape matters.
const QSize kOutputSize(1920, 1080);

// The default translation, then the fallback, each with what its slides credit.
QList<ScriptureTranslation> translations(Library *library)
{
    if (!library)
        return {{QString::fromLatin1(TranslationStore::kDefaultTranslation),
                 QString::fromLatin1(TranslationStore::kDefaultTranslation)},
                {QString::fromLatin1(TranslationStore::kFallbackTranslation),
                 QString::fromLatin1(TranslationStore::kFallbackTranslation)}};
    const TranslationStore store(*library);
    const QList<BibleTranslation> registered = store.list();
    QList<ScriptureTranslation> out;
    for (const QString &abbrev : {store.defaultTranslation(), store.fallbackTranslation()}) {
        if (std::any_of(out.cbegin(), out.cend(), [&](const ScriptureTranslation &t) { return t.abbrev == abbrev; }))
            continue;
        QString attribution = abbrev;
        for (const BibleTranslation &t : registered) {
            if (t.abbrev.compare(abbrev, Qt::CaseInsensitive) == 0)
                attribution = !t.attributionFull.isEmpty() ? t.attributionFull
                              : !t.attributionShort.isEmpty() ? t.attributionShort
                                                              : t.abbrev;
        }
        out << ScriptureTranslation{abbrev, attribution};
    }
    return out;
}

} // namespace

ScriptureExpander::ScriptureExpander(QString biblesPath)
    : m_biblesPath(std::move(biblesPath))
{
}

ScriptureExpander::~ScriptureExpander() = default;

ScriptureExpansion ScriptureExpander::expand(const ServiceItem &item, Library *library, const TemplateSet &templates)
{
    if (!m_source)
        m_source = std::make_unique<BundledSource>(m_biblesPath);
    // The template liveItem will render with: the item's choice, else the built-in scripture one.
    QUuid wanted = overrideTemplateId(item.overrides);
    if (wanted.isNull())
        wanted = builtInScriptureTemplateId();
    const Template tmpl = chooseTemplate(templates, wanted).tmpl;
    const RegionStyle main = effectiveStyle(tmpl, QStringLiteral("main"), item.overrides).value_or(RegionStyle{});
    const LayoutTextMeasure measure(main, kOutputSize);
    return expandScripture(item, *m_source, translations(library), scriptureOptions(tmpl), main, measure);
}

} // namespace visualis
