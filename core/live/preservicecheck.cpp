#include "live/preservicecheck.h"

#include "live/wordlist.h"

#include <QLocale>
#include <QSet>

#include <algorithm>

namespace visualis {

using Area = CheckLine::Area;
using Status = CheckLine::Status;

namespace {

// A problem line that names items. The text is `one` or `many`, where %1 in `many` is the count. The
// first few names follow.
CheckLine namedProblemLine(Area area, const QString &one, const QString &many, const QStringList &titles)
{
    constexpr qsizetype kNamed = 3;
    QStringList quoted;   // a title can have commas in it
    for (const QString &title : titles)
        quoted << QStringLiteral("\"%1\"").arg(title);
    const QString what = titles.size() == 1 ? one : many.arg(titles.size());
    return {area, Status::Problem, QStringLiteral("%1: %2.").arg(what, firstInWords(quoted, kNamed))};
}

} // namespace

QList<CheckLine> songChecks(const QStringList &notInLibrary, const QStringList &withoutLyrics)
{
    QList<CheckLine> lines;
    if (!notInLibrary.isEmpty()) {
        lines << namedProblemLine(Area::Songs, QStringLiteral("1 song isn't in the library, so it shows nothing"),
                                  QStringLiteral("%1 songs aren't in the library, so they show nothing"), notInLibrary);
    }
    if (!withoutLyrics.isEmpty()) {
        lines << namedProblemLine(Area::Songs, QStringLiteral("1 song has no lyrics to show"),
                                  QStringLiteral("%1 songs have no lyrics to show"), withoutLyrics);
    }
    return lines;
}

QList<CheckLine> mediaChecks(bool checking, const PreflightReport &report, const QStringList &withoutFile)
{
    QList<CheckLine> lines;
    if (checking)
        lines << CheckLine{Area::Media, Status::Checking, QStringLiteral("Checking media…")};
    else if (!report.problems.isEmpty())
        lines << CheckLine{Area::Media, Status::Problem, report.problems};
    else if (report.waiting.isEmpty() && withoutFile.isEmpty())
        lines << CheckLine{Area::Media, Status::Ok, QStringLiteral("All media present and verified.")};
    if (!checking && !report.waiting.isEmpty())
        lines << CheckLine{Area::Media, Status::Warning, report.waiting};
    if (!withoutFile.isEmpty()) {
        lines << namedProblemLine(Area::Media, QStringLiteral("1 media item has no file, so it shows nothing"),
                                  QStringLiteral("%1 media items have no file, so they show nothing"), withoutFile);
    }
    return lines;
}

namespace {

CheckLine outputLine(const OutputCheck &out)
{
    const auto line = [&](Status status, const QString &text) {
        return CheckLine{Area::Displays, status, QStringLiteral("%1 — %2.").arg(out.title, text)};
    };
    const QString placed = placementText(out.placement, out.takesFreeDisplay);
    switch (out.placement.status) {
    case OutputPlacement::Status::Placed:
    case OutputPlacement::Status::PlacedInstead:
        // Off is the operator's choice (#422), so it's a warning, not a problem.
        if (out.turnedOff) {
            return line(Status::Warning,
                        QStringLiteral("turned off, so %1 shows %2").arg(out.placement.display.name, out.offShows));
        }
        // A stand-in (#456) shows on a display the operator didn't choose, such as a lobby TV.
        return line(out.placement.status == OutputPlacement::Status::Placed ? Status::Ok : Status::Warning, placed);
    case OutputPlacement::Status::NoDisplayChosen:
        return line(out.takesFreeDisplay ? Status::Problem : Status::Skipped, placed);
    case OutputPlacement::Status::DisplayMissing:
    case OutputPlacement::Status::OperatorScreen:
        return line(Status::Problem, placed);
    }
    return line(Status::Problem, placed);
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
    if (!midi.mappingsProblem.isEmpty()) {
        return {line(Status::Problem,
                     QStringLiteral("The saved mappings couldn't be read, so only the default keys work and no MIDI cue does: %1.")
                         .arg(midi.mappingsProblem))};
    }
    if (!midi.profileHasMidi) {
        return {line(Status::Skipped,
                     QStringLiteral("Not checked: the mapping profile \"%1\" has no MIDI cues.").arg(midi.profileName))};
    }
    if (!midi.enabled) {
        // Off is the operator's choice (#384) and stays off after a restart, so nothing else about
        // MIDI can matter to this service. What would stop it working is named, for when it's on.
        QStringList gone;
        for (const MidiCheck::Input &input : midi.inputs) {
            if (input.chosen && !input.present)
                gone << input.name;
        }
        QString text = QStringLiteral("MIDI cues are off. The MIDI light turns them on.");
        if (gone.size() == 1)
            text += QStringLiteral(" %1 isn't connected either.").arg(gone.first());
        else if (gone.size() > 1)
            text += QStringLiteral(" %1 and %2 aren't connected either.").arg(gone.mid(0, gone.size() - 1).join(", "), gone.last());
        if (!midi.unavailableReason.isEmpty())
            text += QLatin1Char(' ') + midi.unavailableReason;
        return {line(Status::Warning, text)};
    }
    if (!midi.unavailableReason.isEmpty())
        return {line(Status::Problem, midi.unavailableReason)};

    QList<CheckLine> lines;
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
        lines << line(Status::Problem, QStringLiteral("No MIDI input is chosen. Tick one in the MIDI tab of Settings."));
    if (!listening.isEmpty())
        lines << line(Status::Ok, QStringLiteral("Listening on %1.").arg(listening.join(QStringLiteral(", "))));
    return lines;
}

QList<CheckLine> scriptureChecks(const QList<ReadingCheck> &readings, const FetchCheck &fetch)
{
    const auto line = [](Status status, const QString &text) { return CheckLine{Area::Scripture, status, text}; };
    if (readings.isEmpty())
        return {line(Status::Skipped, QStringLiteral("Not checked: the service has no readings."))};
    QList<CheckLine> lines;
    if (std::any_of(readings.cbegin(), readings.cend(), [](const ReadingCheck &r) { return !r.warnings.isEmpty(); })) {
        if (!fetch.problem.isEmpty())
            lines << line(Status::Warning, fetch.problem);
        else if (fetch.fetching)
            lines << line(Status::Checking, QStringLiteral("Getting text from API.Bible…"));
    }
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

namespace {

// Returns "slide 3", "slides 3 and 5" or "slides 3, 5 and 7". Past eight slides, it gives a count of the
// rest.
QString slidesText(const QList<int> &numbers)
{
    constexpr qsizetype kNamed = 8;
    QStringList parts;
    for (const int number : numbers)
        parts << QString::number(number);
    return (numbers.size() == 1 ? QStringLiteral("slide ") : QStringLiteral("slides ")) + firstInWords(parts, kNamed);
}

} // namespace

QList<CheckLine> textChecks(const QList<TextCheck> &items, bool checking)
{
    const auto line = [](Status status, const QString &text) { return CheckLine{Area::Text, status, text}; };
    if (std::none_of(items.cbegin(), items.cend(), [](const TextCheck &item) { return item.hasText; }))
        return {line(Status::Skipped, QStringLiteral("Not checked: the service has no slides with text."))};
    QList<CheckLine> lines;
    for (const TextCheck &item : items) {
        if (!item.cutSlides.isEmpty()) {
            lines << line(Status::Problem,
                          QStringLiteral("%1: text is cut off on %2.").arg(item.title, slidesText(item.cutSlides)));
        }
    }
    if (checking)
        lines << line(Status::Checking, QStringLiteral("Checking slide text…"));
    else if (lines.isEmpty())
        lines << line(Status::Ok, QStringLiteral("All slide text fits."));
    return lines;
}

QList<CheckLine> deckChecks(const QList<DeckCheck> &decks, bool stalled, const QDateTime &lastLooked)
{
    const auto line = [](Status status, const QString &text) { return CheckLine{Area::Decks, status, text}; };
    if (decks.isEmpty())
        return {line(Status::Skipped, QStringLiteral("Not checked: the service has no presentations."))};
    QList<CheckLine> lines;
    int unchanged = 0;
    for (const DeckCheck &deck : decks) {
        if (!deck.state) {
            lines << line(Status::Skipped,
                          QStringLiteral("Not checked: %1 has no deck file on record to compare.").arg(deck.title));
            continue;
        }
        if (!deck.stamped && *deck.state != DeckState::Missing) {
            lines << line(Status::Skipped, QStringLiteral("Not checked: %1 was imported before Visualis tracked deck "
                                                          "changes. Re-import it to track them.")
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
            // While a look hangs, the stall's warning below stands for these.
            if (!stalled)
                lines << line(Status::Checking, QStringLiteral("%1: its deck file hasn't been looked at yet.").arg(deck.title));
            break;
        }
    }
    if (stalled) {
        // DeckWatch's states may be from before the files went out of reach (#347), so they
        // can't vouch that a deck is unchanged now.
        lines << line(Status::Warning,
                      lastLooked.isValid()
                          ? QStringLiteral("Can't reach the deck files, so a change since %1 wouldn't show.")
                                .arg(QLocale().toString(lastLooked.toLocalTime().time(), QLocale::ShortFormat))
                          : QStringLiteral("Can't reach the deck files yet."));
    } else if (unchanged > 0) {
        lines << line(Status::Ok, unchanged == 1 ? QStringLiteral("1 deck unchanged since import.")
                                                 : QStringLiteral("%1 decks unchanged since import.").arg(unchanged));
    }
    return lines;
}

CheckLine planCheck(const PlanCheck &plan)
{
    using State = PlanCheck::Comparison::State;
    const auto line = [](Status status, const QString &text) { return CheckLine{Area::PlanningCenter, status, text}; };
    if (!plan.imported)
        return line(Status::Skipped, QStringLiteral("Not checked: the service wasn't imported from Planning Center."));
    const QString when = plan.lastImportedAt.isValid()
                             ? QStringLiteral(" Last imported %1.")
                                   .arg(QLocale().toString(plan.lastImportedAt.toLocalTime(), QLocale::ShortFormat))
                             : QString();
    switch (plan.comparison.state) {
    case State::NotYet:
        return line(Status::Skipped, QStringLiteral("Not compared with the plan yet.") + when);
    case State::Comparing:
        return line(Status::Checking, QStringLiteral("Comparing with the plan in Planning Center…"));
    case State::Failed:
        return line(Status::Warning, QStringLiteral("Not compared with the plan. %1").arg(plan.comparison.why) + when);
    case State::Done:
        break;
    }
    QList<ReimportChange> changes;
    QSet<QString> items;   // a deleted item has no item id, only its Planning Center id
    bool unreadable = false;
    for (const ReimportChange &change : plan.comparison.changes) {
        if (change.kind == ReimportChange::Kind::Unreadable) {
            unreadable = true;
            continue;
        }
        changes << change;
        items.insert(change.itemId.isNull() ? change.pcoItemId : change.itemId.toString());
    }
    const QString partly = unreadable ? QStringLiteral(" Part of the plan couldn't be read, so it wasn't all compared.")
                                      : QString();
    const QString at = plan.comparison.comparedAt.isValid()
                           ? QStringLiteral(" Compared at %1.")
                                 .arg(QLocale().toString(plan.comparison.comparedAt.toLocalTime().time(),
                                                         QLocale::ShortFormat))
                           : QString();
    if (changes.isEmpty()) {
        // What couldn't be read could have changed: a song swapped in its slot wouldn't show.
        return line(unreadable ? Status::Warning : Status::Ok,
                    QStringLiteral("Unchanged in Planning Center since import.") + partly + at);
    }
    // `needsSave` only supplies wording for an empty list, and this list isn't empty.
    CheckLine changed = line(Status::Warning, (items.size() == 1 ? QStringLiteral("1 item changed")
                                                                 : QStringLiteral("%1 items changed").arg(items.size()))
                                                  + QStringLiteral(" in Planning Center since import. ")
                                                  + reimportSummary(changes, false) + partly + at);
    changed.action = CheckLine::Action::UpdateFromPlan;
    return changed;
}

QList<CheckLine> preserviceChecks(const QList<OutputCheck> &outputs, bool settling, const MidiCheck &midi,
                                  const std::optional<ServiceCheck> &service)
{
    QList<CheckLine> lines = displayChecks(outputs, settling) + midiChecks(midi);
    if (!service) {
        for (const Area area : {Area::Media, Area::Scripture, Area::Text, Area::Decks, Area::PlanningCenter})
            lines.append({area, Status::Skipped, QStringLiteral("Not checked: no service is open.")});
        return lines;
    }
    lines << songChecks(service->songsNotInLibrary, service->songsWithoutLyrics)
          << mediaChecks(service->mediaChecking, service->media, service->mediaWithoutFile);
    lines << scriptureChecks(service->readings, service->fetch) << textChecks(service->texts, service->textChecking)
          << deckChecks(service->decks, service->decksStalled, service->decksLastLooked);
    lines << planCheck(service->plan);
    return lines;
}

int problemCount(const QList<CheckLine> &lines)
{
    return int(std::count_if(lines.cbegin(), lines.cend(),
                             [](const CheckLine &line) { return line.status == Status::Problem; }));
}

QString problemSummary(const QList<CheckLine> &lines)
{
    const int problems = problemCount(lines);
    if (problems == 0) {
        const bool checking = std::any_of(lines.cbegin(), lines.cend(),
                                          [](const CheckLine &line) { return line.status == Status::Checking; });
        return checking ? QStringLiteral("Still checking…") : QStringLiteral("No problems found.");
    }
    return problems == 1 ? QStringLiteral("1 problem found.") : QStringLiteral("%1 problems found.").arg(problems);
}

} // namespace visualis
