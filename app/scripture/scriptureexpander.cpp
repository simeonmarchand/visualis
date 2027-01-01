#include "scripture/scriptureexpander.h"

#include "live/liveitem.h"
#include "scripture/itempassage.h"
#include "scripture/layouttextmeasure.h"
#include "scripture/pastedsource.h"
#include "scripture/translationstore.h"

#include <QCryptographicHash>
#include <QJsonDocument>

#include <algorithm>

namespace visualis {

namespace {

// Expansions kept: far more than a service has readings. Past it they're all made again.
constexpr qsizetype kKept = 200;

// The church's default and fallback translations, and what each translation's slides credit.
struct ChurchTranslations {
    TranslationChoice choice;
    QList<BibleTranslation> registered;

    ScriptureTranslation credited(const QString &abbrev) const
    {
        QString attribution = abbrev;
        for (const BibleTranslation &t : registered) {
            if (t.abbrev.compare(abbrev, Qt::CaseInsensitive) == 0)
                // API.Bible's terms (section 7) ask for the abbreviation here and the notice in the app (#208).
                attribution = !t.attributionFull.isEmpty() && !t.fromApiBible() ? t.attributionFull
                              : !t.attributionShort.isEmpty() ? t.attributionShort
                                                              : t.abbrev;
        }
        return {abbrev, attribution};
    }
};

ChurchTranslations churchTranslations(Library *library, const TranslationChoice &choice)
{
    return {choice, library ? TranslationStore(*library).list() : QList<BibleTranslation>{}};
}

// What each translation the reading shows credits, with its fallback after it.
QList<QList<ScriptureTranslation>> shownTranslations(const ChurchTranslations &church, const QJsonObject &passage)
{
    QList<QList<ScriptureTranslation>> out;
    for (const QStringList &tried : readingTranslations(passage, church.choice.defaultTranslation,
                                                       church.choice.fallbackTranslation)) {
        QList<ScriptureTranslation> choices;
        for (const QString &abbrev : tried)
            choices << church.credited(abbrev);
        out << choices;
    }
    return out;
}

// Text fits only where it fits both side-by-side columns.
class BothColumns : public TextMeasure
{
public:
    BothColumns(const TextMeasure &first, const TextMeasure &second) : m_first(first), m_second(second) {}
    bool fits(const QString &text, double size) const override
    {
        return m_first.fits(text, size) && m_second.fits(text, size);
    }

private:
    const TextMeasure &m_first;
    const TextMeasure &m_second;
};

} // namespace

ScriptureExpander::ScriptureExpander(const BibleTexts &texts)
    : m_texts(texts)
{
}

ScriptureExpander::~ScriptureExpander() = default;

void ScriptureExpander::setTexts(const BibleTexts &texts)
{
    m_texts = texts;
    m_made.clear();
    if (m_source)
        m_source->setTexts(texts);
}

void ScriptureExpander::forget()
{
    m_made.clear();
    m_source.reset();
}

bool ScriptureExpander::takeUnreadable()
{
    return m_source && m_source->takeUnreadable();
}

ScriptureExpansion ScriptureExpander::expand(const ServiceItem &item, Library *library, const TemplateSet &templates,
                                             QSize outputSize, const TranslationChoice &church)
{
    const PassageLayout layout = itempassage::layout(item.passage);
    if (!m_source)
        m_source = std::make_unique<BibleSource>(m_texts);
    // The template liveItem will render with: the item's choice, else the built-in for the layout.
    const QUuid chosen = overrideTemplateId(item.overrides);
    const QUuid wanted = !chosen.isNull()                     ? chosen
                         : layout == PassageLayout::SideBySide ? builtInSideBySideScriptureTemplateId()
                                                               : builtInScriptureTemplateId();
    const Template tmpl = chooseTemplate(templates, wanted, TemplateKind::Scripture).tmpl;
    // Side by side with one translation that can show falls back to the single layout, and so
    // to the built-in single template when the item chose none.
    const std::optional<Template> single = chosen.isNull() && layout == PassageLayout::SideBySide
        ? std::optional(chooseTemplate(templates, builtInScriptureTemplateId(), TemplateKind::Scripture).tmpl)
        : std::nullopt;
    const QList<QList<ScriptureTranslation>> shown = shownTranslations(churchTranslations(library, church), item.passage);

    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (const QString &part : {item.id.toString(), item.title, item.body, tmpl.id.toString(),
                                QString::number(tmpl.revision), QString::number(int(layout)),
                                single ? QString::number(single->revision) : QString(),
                                QString::number(outputSize.width()), QString::number(outputSize.height())})
        hash.addData((part + QChar(0)).toUtf8());
    hash.addData(QJsonDocument(item.overrides).toJson(QJsonDocument::Compact));
    hash.addData(QJsonDocument(item.passage).toJson(QJsonDocument::Compact));
    for (const QList<ScriptureTranslation> &choices : shown) {
        hash.addData(QByteArrayView("\1", 1));   // where one translation's choices end
        for (const ScriptureTranslation &t : choices)
            hash.addData((QChar(0) + t.abbrev + QChar(0) + t.attribution).toUtf8());
    }
    const QByteArray key = hash.result();
    if (const auto it = m_made.constFind(key); it != m_made.cend())
        return *it;

    // Pasted text (#207) is used for a translation that the Bibles don't have.
    PastedSource source(*m_source, item, m_source->countingTranslation());
    // The reading split to fit `with`'s "main", and in side by side its "main_2" too.
    const auto expandWith = [&](const Template &with) {
        const RegionStyle main = effectiveStyle(with, QStringLiteral("main"), item.overrides).value_or(RegionStyle{});
        const QSize size = measuringSize(with.shape, outputSize);
        const LayoutTextMeasure measure(main, size);
        // Side by side fits each slide to both columns; without a second column it alternates.
        std::optional<LayoutTextMeasure> secondMeasure;
        std::optional<BothColumns> both;
        if (layout == PassageLayout::SideBySide) {
            if (const auto second = effectiveStyle(with, QStringLiteral("main_2"), item.overrides)) {
                secondMeasure.emplace(*second, size);
                both.emplace(measure, *secondMeasure);
            }
        }
        return expandScripture(item, source, shown, layout, scriptureOptions(with), main,
                               both ? static_cast<const TextMeasure &>(*both) : measure);
    };
    ScriptureExpansion made = expandWith(tmpl);
    if (single && made.song && made.song->defaultTemplate != tmpl.id)
        made = expandWith(*single);
    if (const auto first = std::ranges::find_if(made.translations, [](const QString &t) { return !t.isEmpty(); });
        first != made.translations.cend())
        made.fromApiBible = findApiText(m_texts.api, *first) && itempassage::pastedText(item.passage, *first).isEmpty();
    if (m_made.size() >= kKept)
        m_made.clear();
    m_made.insert(key, made);
    return made;
}

} // namespace visualis
