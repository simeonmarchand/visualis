#include "scripture/scriptureexpander.h"

#include "live/liveitem.h"
#include "scripture/layouttextmeasure.h"
#include "scripture/translationstore.h"

#include <QCryptographicHash>
#include <QJsonDocument>

namespace visualis {

namespace {

// The audience output's shape: outputs don't report theirs to the service list yet, so this
// assumes 16:9. Text sizes are fractions of the height, so only the shape matters.
const QSize kOutputSize(1920, 1080);
// Expansions kept: far more than a service has readings. Past it they're all made again.
constexpr qsizetype kKept = 200;

// The reading's translation (else the church's default), then the fallback, each with what
// its slides credit.
QList<ScriptureTranslation> translations(Library *library, const QJsonObject &passage)
{
    if (!library) {
        QList<ScriptureTranslation> out;
        for (const QString &abbrev : readingTranslations(passage, QString::fromLatin1(TranslationStore::kDefaultTranslation),
                                                         QString::fromLatin1(TranslationStore::kFallbackTranslation)))
            out << ScriptureTranslation{abbrev, abbrev};
        return out;
    }
    const TranslationStore store(*library);
    const QList<BibleTranslation> registered = store.list();
    QList<ScriptureTranslation> out;
    for (const QString &abbrev : readingTranslations(passage, store.defaultTranslation(), store.fallbackTranslation())) {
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
    const Template tmpl = chooseTemplate(templates, wanted, TemplateKind::Scripture).tmpl;
    const QList<ScriptureTranslation> choices = translations(library, item.passage);

    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (const QString &part : {item.id.toString(), item.title, item.body, tmpl.id.toString(),
                                QString::number(tmpl.revision)})
        hash.addData((part + QChar(0)).toUtf8());
    hash.addData(QJsonDocument(item.overrides).toJson(QJsonDocument::Compact));
    hash.addData(QJsonDocument(item.passage).toJson(QJsonDocument::Compact));
    for (const ScriptureTranslation &t : choices)
        hash.addData((QChar(0) + t.abbrev + QChar(0) + t.attribution).toUtf8());
    const QByteArray key = hash.result();
    if (const auto it = m_made.constFind(key); it != m_made.cend())
        return *it;

    const RegionStyle main = effectiveStyle(tmpl, QStringLiteral("main"), item.overrides).value_or(RegionStyle{});
    const LayoutTextMeasure measure(main, kOutputSize);
    const ScriptureExpansion made = expandScripture(item, *m_source, choices, scriptureOptions(tmpl), main, measure);
    if (m_made.size() >= kKept)
        m_made.clear();
    m_made.insert(key, made);
    return made;
}

} // namespace visualis
