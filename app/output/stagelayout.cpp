#include "stagelayout.h"

#include "library/templatelibrary.h"
#include "outputcontroller.h"

#include <QQmlEngine>
#include <QSettings>

using namespace visualis;

namespace {

// Beside the stage output's display choice ("outputs/stage").
const QString kSettingsKey = QStringLiteral("outputs/stage-template");

} // namespace

QVariantMap stageRegionMap(const TextRegion &r)
{
    const SourceLook look = regionSourceLook(r.source);
    return QVariantMap{{"id", r.id}, {"name", r.name}, {"source", regionSourceName(r.source)},
                       {"style", QVariant::fromValue(r.style)}, {"clockFormat", QVariant::fromValue(r.clock)},
                       {"text", r.text},
                       {"wraps", look == SourceLook::Wrapped}, {"onPill", look == SourceLook::Pill},
                       {"dimsWhenCleared", regionSourceDimsWhenCleared(r.source)},
                       {"hidden", r.hidden}};
}

QVariantList stageRegionMaps(const Template &tmpl)
{
    QVariantList regions;
    for (const TextRegion &r : tmpl.regions) {
        if (!r.hidden)
            regions.append(stageRegionMap(r));
    }
    return regions;
}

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

QList<RegionSource> StageLayout::sources() const
{
    QList<RegionSource> sources;
    for (const TextRegion &r : m_drawn.regions) {
        if (!r.hidden)
            sources << r.source;
    }
    return sources;
}

bool StageLayout::shows(RegionSource source) const
{
    return sources().contains(source);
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
    if (!refresh())
        emit changed();   // the choice itself changed even when the drawing didn't
}

bool StageLayout::switchTo(const QUuid &layout)
{
    const QString id = layout.toString(QUuid::WithoutBraces);
    if (!m_templates || (id == drawnId() && m_problem.isEmpty())
        || !chooseStageTemplate(m_templates->templates(), id).problem.isEmpty())
        return false;
    choose(id);
    return true;
}

bool StageLayout::refresh()
{
    const TemplateChoice choice = chooseStageTemplate(m_templates ? m_templates->templates() : templateSet({}), m_chosen);
    if (choice.tmpl == m_drawn && choice.problem == m_problem)
        return false;
    if (!choice.problem.isEmpty() && choice.problem != m_problem)
        qCWarning(lcOutput).noquote() << choice.problem;
    m_drawn = choice.tmpl;
    m_problem = choice.problem;
    m_regions = stageRegionMaps(m_drawn);
    emit changed();
    return true;
}
