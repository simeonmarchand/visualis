#include "live/preservicecheckqml.h"

#include "input/inputmappings.h"
#include "library/servicelist.h"
#include "live/audienceview.h"
#include "live/cuttext.h"
#include "live/plancomparison.h"
#include "midi/midiinputs.h"
#include "output/outputcontroller.h"
#include "pco/planimporter.h"
#include "scripture/apibibles.h"

#include <QQmlEngine>

using visualis::CheckLine;

namespace {

QString areaName(CheckLine::Area area)
{
    switch (area) {
    case CheckLine::Area::Songs: return QStringLiteral("Songs");
    case CheckLine::Area::Media: return QStringLiteral("Media");
    case CheckLine::Area::Displays: return QStringLiteral("Displays");
    case CheckLine::Area::Midi: return QStringLiteral("MIDI");
    case CheckLine::Area::Scripture: return QStringLiteral("Scripture");
    case CheckLine::Area::Text: return QStringLiteral("Slide text");
    case CheckLine::Area::Decks: return QStringLiteral("Decks");
    case CheckLine::Area::PlanningCenter: return QStringLiteral("Planning Center");
    }
    return {};
}

QString statusName(CheckLine::Status status)
{
    switch (status) {
    case CheckLine::Status::Ok: return QStringLiteral("ok");
    case CheckLine::Status::Warning: return QStringLiteral("warning");
    case CheckLine::Status::Problem: return QStringLiteral("problem");
    case CheckLine::Status::Skipped: return QStringLiteral("skipped");
    case CheckLine::Status::Checking: return QStringLiteral("checking");
    }
    return {};
}

QString actionName(CheckLine::Action action)
{
    switch (action) {
    case CheckLine::Action::None: return {};
    case CheckLine::Action::UpdateFromPlan: return QStringLiteral("updateFromPlan");
    }
    return {};
}

} // namespace

PreserviceCheck::PreserviceCheck(ServiceList *services, OutputController *outputs, MidiInputs *midi,
                                 InputMappings *mappings, PlanImporter *importer, CutText *cutText,
                                 ApiBibles *scripture, QObject *parent)
    : QObject(parent), m_services(services), m_outputs(outputs), m_midi(midi), m_mappings(mappings),
      m_cutText(cutText), m_scripture(scripture),
      m_plan(new PlanComparison(services, importer, this))
{
    connect(services, &ServiceList::serviceChanged, this, &PreserviceCheck::update);
    connect(services, &ServiceList::preflightChanged, this, &PreserviceCheck::update);
    connect(outputs, &OutputController::placementChanged, this, &PreserviceCheck::update);
    connect(outputs, &OutputController::settlingChanged, this, &PreserviceCheck::update);
    connect(outputs, &OutputController::turnedOffChanged, this, &PreserviceCheck::update);
    connect(midi, &MidiInputs::inputsChanged, this, &PreserviceCheck::update);
    connect(mappings, &InputMappings::profilesChanged, this, &PreserviceCheck::update);
    connect(mappings, &InputMappings::mappingsChanged, this, &PreserviceCheck::update);
    connect(mappings, &InputMappings::midiEnabledChanged, this, &PreserviceCheck::update);
    connect(m_plan, &PlanComparison::changed, this, &PreserviceCheck::update);
    connect(cutText, &CutText::answersChanged, this, &PreserviceCheck::update);
    connect(scripture, &ApiBibles::changed, this, &PreserviceCheck::update);
    update();
}

PreserviceCheck *PreserviceCheck::create(QQmlEngine *qml, QJSEngine *)
{
    return new PreserviceCheck(qml->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList"),
                               qml->singletonInstance<OutputController *>("Visualis.Ui", "OutputController"),
                               qml->singletonInstance<MidiInputs *>("Visualis.Ui", "MidiInputs"),
                               qml->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings"),
                               qml->singletonInstance<PlanImporter *>("Visualis.Ui", "PlanImporter"),
                               qml->singletonInstance<CutText *>("Visualis.Ui", "CutText"),
                               qml->singletonInstance<ApiBibles *>("Visualis.Ui", "ApiBibles"));
}

void PreserviceCheck::run()
{
    if (m_services && !m_services->openId().isEmpty())
        m_services->runPreflight(m_services->openId());
    m_plan->run();
}

void PreserviceCheck::runOnOpen()
{
    if (m_services && !m_services->openId().isEmpty())
        m_services->runPreflight(m_services->openId());
    m_plan->runUnlessFresh();
}

visualis::MidiCheck PreserviceCheck::midiCheck() const
{
    visualis::MidiCheck check{.supported = m_midi->supported(),
                              .unavailableReason = m_midi->unavailableReason(),
                              .enabled = m_mappings->midiEnabled(),
                              .mappingsProblem = m_mappings->readProblem(),
                              .profileName = m_mappings->activeProfile().name,
                              .profileHasMidi = m_mappings->activeProfile().hasMidi()};
    for (const MidiInputs::Input &input : m_midi->inputs())
        check.inputs.append({input.name, input.chosen, input.present});
    return check;
}

void PreserviceCheck::addTextChecks(visualis::ServiceCheck &check) const
{
    for (const visualis::LiveItem &item : m_services->liveItems()) {
        visualis::TextCheck text{.title = item.source->title};
        // `slides` leaves out the disabled slides. Show's tiles number only the enabled ones.
        for (qsizetype i = 0; i < item.slides.size(); ++i) {
            const visualis::Content content = item.slides[i].previewContent();
            text.hasText = text.hasText || (content.showsOnMain() && hasText(content));
            const CutText::Answer answer = m_cutText->answerFor(content);
            if (answer == CutText::Answer::Cut)
                text.cutSlides << int(i) + 1;
            check.textChecking = check.textChecking || answer == CutText::Answer::Unknown;
        }
        check.texts << text;
    }
}

void PreserviceCheck::update()
{
    // The engine may destroy its singletons in any order at exit.
    if (!m_services || !m_outputs || !m_midi || !m_mappings || !m_cutText)
        return;
    std::optional<visualis::ServiceCheck> service = m_services->serviceCheck();
    if (service) {
        service->plan.comparison = m_plan->comparison();
        if (const visualis::Service *open = m_services->openService(); open && m_scripture) {
            const ApiBibles::Outlook outlook = m_scripture->outlook(open->items);
            service->fetch = {outlook.kind == ApiBibles::Outlook::OnTheWay || outlook.kind == ApiBibles::Outlook::NotAsked, outlook.why};
        }
        addTextChecks(*service);
    }
    const QList<CheckLine> lines = visualis::preserviceChecks(m_outputs->outputChecks(), m_outputs->settling(),
                                                              midiCheck(), service);
    if (lines == m_lines)
        return;
    m_lines = lines;
    m_forQml.clear();
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const bool firstOfArea = i == 0 || lines[i - 1].area != lines[i].area;
        m_forQml.append(QVariantMap{{"heading", firstOfArea ? areaName(lines[i].area) : QString()},
                                    {"status", statusName(lines[i].status)},
                                    {"text", lines[i].text},
                                    {"action", actionName(lines[i].action)}});
    }
    emit changed();
}
