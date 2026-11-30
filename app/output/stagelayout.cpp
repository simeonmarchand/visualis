#include "stagelayout.h"

#include "library/templatelibrary.h"
#include "live/liveitem.h"
#include "outputcontroller.h"

#include <QQmlEngine>
#include <QSettings>

using namespace visualis;

namespace {

// Beside the stage output's display choice ("outputs/stage").
const QString kSettingsKey = QStringLiteral("outputs/stage-template");

} // namespace

StageLayout::StageLayout(TemplateLibrary *templates, QObject *parent)
    : QObject(parent)
    , m_templates(templates)
    , m_chosen(QSettings().value(kSettingsKey).toString())
{
    if (templates)
        connect(templates, &TemplateLibrary::templatesChanged, this, &StageLayout::refresh);
    refresh();
}

StageLayout *StageLayout::create(QQmlEngine *qml, QJSEngine *)
{
    return new StageLayout(qml->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary"));
}

void StageLayout::choose(const QString &templateId)
{
    if (templateId == m_chosen)
        return;
    m_chosen = templateId;
    QSettings settings;
    if (templateId.isEmpty())
        settings.remove(kSettingsKey);
    else
        settings.setValue(kSettingsKey, templateId);
    refresh();
    emit changed();   // the choice itself, even when the same template is drawn
}

void StageLayout::refresh()
{
    const TemplateSet templates = m_templates ? m_templates->templates() : templateSet({});
    TemplateChoice choice = chooseStageTemplate(templates, QUuid::fromString(m_chosen));
    // A saved id that isn't one at all reads as null, which would quietly mean Default.
    if (!m_chosen.isEmpty() && QUuid::fromString(m_chosen).isNull())
        choice.problem = QStringLiteral("The stage's template \"%1\" isn't a template id, so it shows the built-in \"%2\" layout.")
                             .arg(m_chosen.left(40), choice.tmpl.name);
    if (choice.tmpl == m_drawn && choice.problem == m_problem)
        return;
    if (!choice.problem.isEmpty() && choice.problem != m_problem)
        qCWarning(lcOutput).noquote() << choice.problem;
    m_drawn = choice.tmpl;
    m_problem = choice.problem;
    m_regions.clear();
    for (const TextRegion &r : std::as_const(m_drawn.regions)) {
        m_regions.append(QVariantMap{{"id", r.id}, {"source", regionSourceName(r.source)},
                                     {"style", QVariant::fromValue(r.style)}});
    }
    emit changed();
}
