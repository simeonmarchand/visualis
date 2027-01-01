#pragma once

#include "live/preflight.h"
#include "output/displayplacement.h"
#include "pco/reimport.h"
#include "presentation/decksource.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace visualis {

// The pre-service check (#354, plan 4 Phase 7) is one list of what could go wrong on Sunday.
// The check runs on demand and before going live. It covers the open service's songs and media, the displays,
// MIDI, the service's scripture, slide text and decks, and whether its Planning Center plan changed since
// import (#546). Each function turns state the app already holds into lines for the operator. No
// function reads a file or the network, so the check never blocks on a volume that stopped
// responding. The app compares the plan in the background and passes in the answer.

struct CheckLine {
    enum class Area { Songs, Media, Displays, Midi, Scripture, Text, Decks, PlanningCenter };
    enum class Status {
        Ok,
        Warning,    // it will show, but not as planned, e.g. a reading in its fallback translation
        Problem,    // something won't show or won't respond
        Skipped,    // not checked; the text says why
        Checking,   // the answer isn't in yet
    };
    // What the line offers to do about it.
    enum class Action { None, UpdateFromPlan };
    Area area = Area::Media;
    Status status = Status::Ok;
    QString text;
    Action action = Action::None;

    bool operator==(const CheckLine &) const = default;
};

// Returns up to two problem lines. The first names the songs that aren't in the library. The second names the
// songs with no lyrics to show. A line with no songs to name is left out.
QList<CheckLine> songChecks(const QStringList &notInLibrary, const QStringList &withoutLyrics);

// Returns the media preflight's line (#100), then a warning for the files that are still in iCloud (#631), then
// one problem line that names the media items with no file. `checking` is true while the preflight runs.
QList<CheckLine> mediaChecks(bool checking, const PreflightReport &report, const QStringList &withoutFile);

// The state of one output that the check uses.
struct OutputCheck {
    QString title;                 // "Audience"
    OutputPlacement placement;
    bool takesFreeDisplay = true;  // false for the livestream (#386), used only once a display is chosen
    bool turnedOff = false;        // #422
    QString offShows = QStringLiteral("black");   // what its display shows while it's off
};

// One line per output. `settling` means displays are reconnecting, so placements aren't final yet.
QList<CheckLine> displayChecks(const QList<OutputCheck> &outputs, bool settling);

struct MidiCheck {
    struct Input {
        QString name;
        bool chosen = false;
        bool present = false;

        bool operator==(const Input &) const = default;
    };
    bool supported = true;        // this platform has MIDI
    QString unavailableReason;    // why MIDI can't be used here; "" when it can
    bool enabled = true;          // MIDI cues run (#384)
    QString mappingsProblem;      // why the saved mappings couldn't be read (#610); "" when they were
    QString profileName;          // the mapping profile this computer uses (#381)
    bool profileHasMidi = false;  // it has MIDI rows
    QList<Input> inputs;

    bool operator==(const MidiCheck &) const = default;
};

QList<CheckLine> midiChecks(const MidiCheck &midi);

// A scripture item of the service.
struct ReadingCheck {
    QString title;
    bool hasSlides = false;
    QStringList warnings;   // what its expansion warned about: a fallback, a reference it can't read

    bool operator==(const ReadingCheck &) const = default;
};

// Whether the text of the service's API.Bible readings is still coming (#208).
struct FetchCheck {
    bool fetching = false;
    QString problem;   // why it can't be fetched now; "" when it can

    bool operator==(const FetchCheck &) const = default;
};

// `fetch` adds a line only when a reading doesn't show as planned.
QList<CheckLine> scriptureChecks(const QList<ReadingCheck> &readings, const FetchCheck &fetch = {});

// These are an item's slides whose text the audience output cuts off (#583).
struct TextCheck {
    QString title;
    bool hasText = false;     // a slide that can go live shows the audience text
    QList<int> cutSlides;     // their numbers on Show's tiles

    bool operator==(const TextCheck &) const = default;
};

// `checking` is true while some of the text isn't measured yet.
QList<CheckLine> textChecks(const QList<TextCheck> &items, bool checking);

// A presentation item of the service. `state` comes from DeckWatch (#347) and may be stale while
// a scan hangs. It is none when the item has no deck file on record.
struct DeckCheck {
    QString title;
    std::optional<DeckState> state;
    bool stamped = true;   // false: imported before #347 kept how the deck was, so it can't be compared

    bool operator==(const DeckCheck &) const = default;
};

// `stalled`: DeckWatch's look has hung, as on a network volume that stopped answering, so its
// states may be old. `lastLooked` is when its last look finished; invalid if none has.
QList<CheckLine> deckChecks(const QList<DeckCheck> &decks, bool stalled = false, const QDateTime &lastLooked = {});

// The service's Planning Center plan (#546).
struct PlanCheck {
    // What the comparison of the service with the plan found.
    struct Comparison {
        enum class State {
            NotYet,      // the check hasn't compared it
            Comparing,   // reading the plan
            Done,
            Failed,      // `why` says what went wrong
        };
        State state = State::NotYet;
        QList<ReimportChange> changes;   // Done: the re-import's merge (ReimportResult::changes)
        QString why;
        QDateTime comparedAt;   // Done: when the plan was read

        bool operator==(const Comparison &) const = default;
    };
    bool imported = false;
    QDateTime lastImportedAt;   // invalid if the service file has no import time
    Comparison comparison;

    bool operator==(const PlanCheck &) const = default;
};

// Says whether the plan changed since import, how many items changed, and when it was compared. A
// record that couldn't be read doesn't count as a change, but the line is a warning that says that
// record wasn't compared. When the plan changed, the line offers Update from Planning Center.
CheckLine planCheck(const PlanCheck &plan);

// What the check needs from the open service.
struct ServiceCheck {
    QStringList songsNotInLibrary;   // the titles of the plan's songs that still need a library song (missingPart)
    QStringList songsWithoutLyrics;  // the titles of the songs that show no words (hasNoLyrics)
    QStringList mediaWithoutFile;    // the titles of the media items that still need a file
    bool mediaChecking = false;
    PreflightReport media;
    QList<ReadingCheck> readings;
    FetchCheck fetch;
    QList<TextCheck> texts;
    bool textChecking = false;
    QList<DeckCheck> decks;
    bool decksStalled = false;    // as deckChecks takes them
    QDateTime decksLastLooked;
    PlanCheck plan;
};

// Returns the whole list. Displays and MIDI come first, then the service's songs, media, scripture, slide
// text, decks and Planning Center plan. Songs get a line only when there is a problem. When no service is
// open, each of the other service areas has a line that says it wasn't checked.
QList<CheckLine> preserviceChecks(const QList<OutputCheck> &outputs, bool settling, const MidiCheck &midi,
                                  const std::optional<ServiceCheck> &service);

int problemCount(const QList<CheckLine> &lines);
// "1 problem found." or "N problems found.". With none: "Still checking…" while a line is
// checking, else "No problems found."
QString problemSummary(const QList<CheckLine> &lines);

} // namespace visualis
