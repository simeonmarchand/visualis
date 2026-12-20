#include "live/preservicecheck.h"

#include <QLocale>

#include <algorithm>

namespace visualis {

using Area = CheckLine::Area;
using Status = CheckLine::Status;

CheckLine mediaCheck(bool checking, const QString &summary)
{
    if (checking)
        return {Area::Media, Status::Checking, QStringLiteral("Checking media…")};
    if (!summary.isEmpty())
        return {Area::Media, Status::Problem, summary};
    return {Area::Media, Status::Ok, QStringLiteral("All media present and verified.")};
}

namespace {

CheckLine outputLine(const OutputCheck &out)
{
    const auto line = [&](Status status, const QString &text) {
        return CheckLine{Area::Displays, status, QStringLiteral("%1: %2").arg(out.title, text)};
    };
    const QString display = out.placement.display.name;
    if (out.placement.isPlaced() && out.turnedOff)
        return line(Status::Problem, QStringLiteral("turned off, so %1 shows black.").arg(display));
    switch (out.placement.status) {
    case OutputPlacement::Status::Placed:
        return line(Status::Ok, QStringLiteral("on %1.").arg(display));
    case OutputPlacement::Status::PlacedInstead:
        return line(Status::Ok,
                    QStringLiteral("on %1, standing in for its chosen display, the operator screen.").arg(display));
    case OutputPlacement::Status::DisplayMissing:
        return line(Status::Problem, QStringLiteral("its display isn't connected."));
    case OutputPlacement::Status::OperatorScreen:
        return line(Status::Problem, QStringLiteral("its display is the operator screen, and no other display is free."));
    case OutputPlacement::Status::NoDisplayChosen:
        break;
    }
    if (!out.needsDisplay)
        return line(Status::Skipped, QStringLiteral("not used, as no display is chosen for it."));
    return line(Status::Problem, QStringLiteral("no display is free for it. Connect one, or choose one in Displays."));
}

} // namespace

QList<CheckLine> displayChecks(const QList<OutputCheck> &outputs, bool settling)
{
    if (settling)
        return {{Area::Displays, Status::Checking, QStringLiteral("Displays are reconnecting…")}};
    QList<CheckLine> lines;
    for (const OutputCheck &out : outputs)
        lines << outputLine(out);
    return lines;
}

QList<CheckLine> midiChecks(const MidiCheck &midi)
{
    const auto line = [](Status status, const QString &text) { return CheckLine{Area::Midi, status, text}; };
    if (!midi.supported)
        return {line(Status::Skipped, QStringLiteral("Not checked: MIDI isn't supported on this computer yet."))};
    if (!midi.profileHasMidi) {
        return {line(Status::Skipped,
                     QStringLiteral("Not checked: the mapping profile \"%1\" has no MIDI cues.").arg(midi.profileName))};
    }
    if (!midi.unavailableReason.isEmpty())
        return {line(Status::Problem, midi.unavailableReason)};

    QList<CheckLine> lines;
    if (!midi.enabled)
        lines << line(Status::Problem, QStringLiteral("MIDI cues are off. The MIDI light turns them on."));
    QStringList listening;
    bool anyChosen = false;
    for (const MidiCheck::Input &input : midi.inputs) {
        if (!input.chosen)
            continue;
        anyChosen = true;
        if (input.present)
            listening << input.name;
        else
            lines << line(Status::Problem, QStringLiteral("%1 isn't connected.").arg(input.name));
    }
    if (!anyChosen)
        lines << line(Status::Problem, QStringLiteral("No MIDI input is chosen. Choose one in the MIDI pane of Settings."));
    if (!listening.isEmpty())
        lines << line(Status::Ok, QStringLiteral("Listening on %1.").arg(listening.join(QStringLiteral(", "))));
    return lines;
}

QList<CheckLine> scriptureChecks(const QList<ReadingCheck> &readings)
{
    const auto line = [](Status status, const QString &text) { return CheckLine{Area::Scripture, status, text}; };
    if (readings.isEmpty())
        return {line(Status::Skipped, QStringLiteral("Not checked: the service has no readings."))};
    QList<CheckLine> lines;
    int fine = 0;
    for (const ReadingCheck &reading : readings) {
        const QString said = reading.warnings.join(QLatin1Char(' '));
        if (!reading.hasSlides) {
            lines << line(Status::Problem, said.isEmpty() ? QStringLiteral("%1: no text.").arg(reading.title)
                                                          : QStringLiteral("%1: no text. %2").arg(reading.title, said));
        } else if (!said.isEmpty()) {
            lines << line(Status::Warning, QStringLiteral("%1: %2").arg(reading.title, said));
        } else {
            ++fine;
        }
    }
    if (fine > 0) {
        lines << line(Status::Ok, fine == 1 ? QStringLiteral("1 reading has its text.")
                                            : QStringLiteral("%1 readings have their text.").arg(fine));
    }
    return lines;
}

QList<CheckLine> deckChecks(const QList<DeckCheck> &decks)
{
    const auto line = [](Status status, const QString &text) { return CheckLine{Area::Decks, status, text}; };
    if (decks.isEmpty())
        return {line(Status::Skipped, QStringLiteral("Not checked: the service has no presentations."))};
    QList<CheckLine> lines;
    int unchanged = 0;
    for (const DeckCheck &deck : decks) {
        if (!deck.state) {
            lines << line(Status::Skipped, QStringLiteral("Not checked: %1 has no deck file on record, as it was "
                                                          "imported before Visualis kept one.")
                                               .arg(deck.title));
            continue;
        }
        switch (*deck.state) {
        case DeckState::Unchanged:
            ++unchanged;
            break;
        case DeckState::Changed:
            lines << line(Status::Problem, QStringLiteral("%1: the deck changed since it was imported. Re-import it "
                                                          "from the item's menu.")
                                               .arg(deck.title));
            break;
        case DeckState::Missing:
            lines << line(Status::Problem, QStringLiteral("%1: the deck file isn't there any more.").arg(deck.title));
            break;
        case DeckState::Unknown:
            lines << line(Status::Checking, QStringLiteral("%1: its deck file hasn't been looked at yet.").arg(deck.title));
            break;
        }
    }
    if (unchanged > 0) {
        lines << line(Status::Ok, unchanged == 1 ? QStringLiteral("1 deck unchanged since import.")
                                                 : QStringLiteral("%1 decks unchanged since import.").arg(unchanged));
    }
    return lines;
}

CheckLine planCheck(bool imported, const QDateTime &lastImportedAt)
{
    if (!imported) {
        return {Area::PlanningCenter, Status::Skipped,
                QStringLiteral("Not checked: the service wasn't imported from Planning Center.")};
    }
    return {Area::PlanningCenter, Status::Skipped,
            QStringLiteral("Not compared with the plan. Last imported %1. Update from Planning Center shows what changed.")
                .arg(QLocale().toString(lastImportedAt.toLocalTime(), QLocale::ShortFormat))};
}

int problemCount(const QList<CheckLine> &lines)
{
    return int(std::count_if(lines.cbegin(), lines.cend(),
                             [](const CheckLine &line) { return line.status == Status::Problem; }));
}

} // namespace visualis
