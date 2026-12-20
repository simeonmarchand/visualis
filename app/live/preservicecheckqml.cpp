#include "live/preservicecheckqml.h"

#include "input/inputmappings.h"
#include "library/servicelist.h"
#include "midi/midiinputs.h"
#include "output/outputcontroller.h"

#include <QQmlEngine>

#include <algorithm>

using visualis::CheckLine;

namespace {

QString areaName(CheckLine::Area area)
{
    switch (area) {
    case CheckLine::Area::Media: return QStringLiteral("Media");
    case CheckLine::Area::Displays: return QStringLiteral("Displays");
    case CheckLine::Area::Midi: return QStringLiteral("MIDI");
    case CheckLine::Area::Scripture: return QStringLiteral("Scripture");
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

} // namespace

PreserviceCheck::PreserviceCheck(ServiceList *services, OutputController *outputs, MidiInputs *midi,
                                 InputMappings *mappings, QObject *parent)
    : QObject(parent), m_services(services), m_outputs(outputs), m_midi(midi), m_mappings(mappings)
{
    if (services) {
        connect(services, &ServiceList::serviceChanged, this, &PreserviceCheck::update);
        connect(services, &ServiceList::preflightChanged, this, &PreserviceCheck::update);
    }
    if (outputs) {
        connect(outputs, &OutputController::placementChanged, this, &PreserviceCheck::update);
        connect(outputs, &OutputController::settlingChanged, this, &PreserviceCheck::update);
        connect(outputs, &OutputController::turnedOffChanged, this, &PreserviceCheck::update);
    }
    if (midi)
        connect(midi, &MidiInputs::inputsChanged, this, &PreserviceCheck::update);
    if (mappings) {
        connect(mappings, &InputMappings::profilesChanged, this, &PreserviceCheck::update);
        connect(mappings, &InputMappings::mappingsChanged, this, &PreserviceCheck::update);
        connect(mappings, &InputMappings::midiEnabledChanged, this, &PreserviceCheck::update);
    }
    update();
}

PreserviceCheck *PreserviceCheck::create(QQmlEngine *qml, QJSEngine *)
{
    return new PreserviceCheck(qml->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList"),
                               qml->singletonInstance<OutputController *>("Visualis.Ui", "OutputController"),
                               qml->singletonInstance<MidiInputs *>("Visualis.Ui", "MidiInputs"),
                               qml->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings"));
}

void PreserviceCheck::run()
{
    if (m_services && !m_services->openId().isEmpty())
        m_services->runPreflight(m_services->openId());
}

QVariantList PreserviceCheck::linesForQml() const
{
    QVariantList list;
    for (const CheckLine &line : m_lines)
        list.append(QVariantMap{{"area", areaName(line.area)}, {"status", statusName(line.status)}, {"text", line.text}});
    return list;
}

QList<CheckLine> PreserviceCheck::midiLines() const
{
    if (!m_midi || !m_mappings)
        return {{CheckLine::Area::Midi, CheckLine::Status::Skipped, tr("Not checked: MIDI isn't set up.")}};
    const visualis::MappingProfile &profile = m_mappings->activeProfile();
    visualis::MidiCheck check{.supported = m_midi->supported(),
                              .unavailableReason = m_midi->unavailableReason(),
                              .enabled = m_mappings->midiEnabled(),
                              .profileName = profile.name,
                              .profileHasMidi = std::any_of(profile.mappings.cbegin(), profile.mappings.cend(),
                                                            [](const visualis::Mapping &m) { return m.isMidi(); })};
    for (const MidiInputs::Input &input : m_midi->inputs())
        check.inputs.append({input.name, input.chosen, input.present});
    return visualis::midiChecks(check);
}

void PreserviceCheck::update()
{
    QList<CheckLine> lines;
    if (m_outputs) {
        lines << visualis::displayChecks(m_outputs->outputChecks(), m_outputs->settling());
    } else {
        lines << CheckLine{CheckLine::Area::Displays, CheckLine::Status::Skipped, tr("Not checked: no outputs.")};
    }
    lines << midiLines();
    if (m_services) {
        lines << m_services->preserviceLines();
    } else {
        lines << CheckLine{CheckLine::Area::Media, CheckLine::Status::Skipped, tr("Not checked: no service list.")};
    }
    if (lines == m_lines)
        return;
    m_lines = lines;
    emit changed();
}
