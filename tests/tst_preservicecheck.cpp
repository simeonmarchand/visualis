#include "live/preservicecheck.h"

#include <QtTest>

using namespace visualis;

using Area = CheckLine::Area;
using Status = CheckLine::Status;

namespace {

QList<Status> statuses(const QList<CheckLine> &lines)
{
    QList<Status> out;
    for (const CheckLine &line : lines)
        out << line.status;
    return out;
}

OutputCheck output(const QString &title, OutputPlacement::Status status, const QString &display = {})
{
    OutputCheck out;
    out.title = title;
    out.placement.status = status;
    out.placement.display.name = display;
    return out;
}

// Usable MIDI: a profile with MIDI cues, listening on one input.
MidiCheck midiReady()
{
    MidiCheck midi;
    midi.profileName = "Playback";
    midi.profileHasMidi = true;
    midi.inputs = {{"IAC Driver Bus 1", true, true}, {"Launchpad", false, true}};
    return midi;
}

} // namespace

class TestPreserviceCheck : public QObject
{
    Q_OBJECT

private slots:
    void mediaFoundNothingWrong();
    void mediaStillChecking();
    void mediaProblemsAreThePreflightSummary();
    void mediaStillInICloudIsAWarning();
    void mediaItemsWithNoFileAreNamed();
    void songsNotInTheLibraryAreNamed();
    void songsWithNoLyricsAreNamed();
    void moreThanThreeNamesAreCounted();
    void outputOnItsDisplay();
    void outputOnAStandIn();
    void outputWaitingForItsDisplay();
    void outputWhoseDisplayIsTheOperatorScreen();
    void outputWithNoDisplayFree();
    void outputTurnedOff();
    void livestreamNotUsedIsSkipped();
    void livestreamChosenButMissingIsAProblem();
    void displaysReconnecting();
    void midiListening();
    void midiUnsupportedIsSkipped();
    void midiNotMappedIsSkipped();
    void unreadMappingsAreAProblem();
    void midiUnavailable();
    void midiTurnedOff();
    void midiChosenInputDisconnected();
    void midiNoInputChosen();
    void allSlideTextFits();
    void cutTextIsListedByItemAndSlide();
    void cutTextFoundSoFarShowsWhileChecking();
    void noSlideTextIsSkipped();
    void readingsWithTheirText();
    void readingInItsFallback();
    void readingWithNoText();
    void noReadingsIsSkipped();
    void saysWhyAReadingsTextCantBeFetched();
    void decksUnchanged();
    void deckChangedOrMissing();
    void deckNotScannedYet();
    void deckWithNoFileOnRecordIsSkipped();
    void noPresentationsIsSkipped();
    void deckImportedBeforeItsChangesWereTrackedIsSkipped();
    void deckFilesOutOfReachDontVouchForUnchanged();
    void planNotImported();
    void planNotComparedYet();
    void planBeingCompared();
    void planUnchangedSinceImport();
    void planChangedSinceImportCountsItems();
    void planPartlyUnreadableIsNotAChange();
    void planSaysWhenItWasCompared();
    void planThatCouldNotBeReadIsAWarning();
    void problemCountCountsProblemsOnly();
    void problemSummary();
    void theListGoesDisplaysMidiThenTheService();
    void noServiceOpen();
};

void TestPreserviceCheck::mediaFoundNothingWrong()
{
    QCOMPARE(mediaChecks(false, {"", ""}, {}),
             (QList<CheckLine>{{Area::Media, Status::Ok, "All media present and verified."}}));
}

void TestPreserviceCheck::mediaStillChecking()
{
    // A summary from the last run is out of date while a new run is in progress.
    QCOMPARE(mediaChecks(true, {"1 item has missing media.", ""}, {}),
             (QList<CheckLine>{{Area::Media, Status::Checking, "Checking media…"}}));
}

void TestPreserviceCheck::mediaProblemsAreThePreflightSummary()
{
    QCOMPARE(mediaChecks(false, {"2 items have missing media.", ""}, {}),
             (QList<CheckLine>{{Area::Media, Status::Problem, "2 items have missing media."}}));
}

// #631: a late file isn't a problem, but the list doesn't say that all media is present.
void TestPreserviceCheck::mediaStillInICloudIsAWarning()
{
    const CheckLine late{Area::Media, Status::Warning, "\"a.mov\" is still in iCloud. Visualis downloads it before the date of a service that uses it, or when you pick it."};
    QCOMPARE(mediaChecks(false, {"", late.text}, {}), QList<CheckLine>{late});
    // The summary includes a file that couldn't be downloaded, so both lines show.
    QCOMPARE(mediaChecks(false, {"\"b.mov\" couldn't be downloaded.", late.text}, {}),
             (QList<CheckLine>{{Area::Media, Status::Problem, "\"b.mov\" couldn't be downloaded."}, late}));
    QCOMPARE(mediaChecks(true, {"", late.text}, {}),
             (QList<CheckLine>{{Area::Media, Status::Checking, "Checking media…"}}));
}

void TestPreserviceCheck::mediaItemsWithNoFileAreNamed()
{
    // The list doesn't say that all media is present when a media item has no file.
    const CheckLine one{Area::Media, Status::Problem, "1 media item has no file, so it shows nothing: \"Countdown\"."};
    QCOMPARE(mediaChecks(false, {"", ""}, {"Countdown"}), QList<CheckLine>{one});
    QCOMPARE(mediaChecks(false, {"", ""}, {"Countdown", "Offering video"}),
             (QList<CheckLine>{{Area::Media, Status::Problem,
                                "2 media items have no file, so they show nothing: \"Countdown\" and \"Offering video\"."}}));
    // The list keeps the media check's lines about the other files.
    QCOMPARE(mediaChecks(true, {"", ""}, {"Countdown"}),
             (QList<CheckLine>{{Area::Media, Status::Checking, "Checking media…"}, one}));
    QCOMPARE(mediaChecks(false, {"1 item has missing media.", ""}, {"Countdown"}),
             (QList<CheckLine>{{Area::Media, Status::Problem, "1 item has missing media."}, one}));
}

void TestPreserviceCheck::songsNotInTheLibraryAreNamed()
{
    QCOMPARE(songChecks({}, {}), QList<CheckLine>());
    QCOMPARE(songChecks({"Amazing Grace"}, {}),
             (QList<CheckLine>{{Area::Songs, Status::Problem,
                                "1 song isn't in the library, so it shows nothing: \"Amazing Grace\"."}}));
    QCOMPARE(songChecks({"Amazing Grace", "Holy, Holy, Holy", "Doxology"}, {}),
             (QList<CheckLine>{{Area::Songs, Status::Problem,
                                "3 songs aren't in the library, so they show nothing: \"Amazing Grace\", "
                                "\"Holy, Holy, Holy\" and \"Doxology\"."}}));
}

void TestPreserviceCheck::songsWithNoLyricsAreNamed()
{
    const CheckLine one{Area::Songs, Status::Problem, "1 song has no lyrics to show: \"Doxology\"."};
    QCOMPARE(songChecks({}, {"Doxology"}), QList<CheckLine>{one});
    QCOMPARE(songChecks({}, {"Doxology", "Amazing Grace"}),
             (QList<CheckLine>{{Area::Songs, Status::Problem,
                                "2 songs have no lyrics to show: \"Doxology\" and \"Amazing Grace\"."}}));
    // These songs get their own line, because the operator fixes them in a different way.
    QCOMPARE(songChecks({"Joy"}, {"Doxology"}), (QList<CheckLine>{songChecks({"Joy"}, {}).first(), one}));
}

void TestPreserviceCheck::moreThanThreeNamesAreCounted()
{
    QCOMPARE(songChecks({}, {"A", "B", "C", "D"}).first().text,
             "4 songs have no lyrics to show: \"A\", \"B\", \"C\" and 1 more.");
    QCOMPARE(songChecks({"A", "B", "C", "D"}, {}).first().text,
             "4 songs aren't in the library, so they show nothing: \"A\", \"B\", \"C\" and 1 more.");
    QCOMPARE(mediaChecks(false, {"", ""}, {"A", "B", "C", "D", "E"}).first().text,
             "5 media items have no file, so they show nothing: \"A\", \"B\", \"C\" and 2 more.");
}

void TestPreserviceCheck::outputOnItsDisplay()
{
    QCOMPARE(displayChecks({output("Audience", OutputPlacement::Status::Placed, "W156F1")}, false),
             (QList<CheckLine>{{Area::Displays, Status::Ok, "Audience — On W156F1."}}));
}

void TestPreserviceCheck::outputOnAStandIn()
{
    // #456. Its chosen display is the operator screen, so the output shows on a free display
    // the operator didn't choose, such as a lobby TV. It shows, but not as planned: a warning.
    QCOMPARE(displayChecks({output("Stage", OutputPlacement::Status::PlacedInstead, "DELL U2720Q")}, false),
             (QList<CheckLine>{{Area::Displays, Status::Warning,
                                "Stage — On DELL U2720Q for now: the chosen display is the operator screen."}}));
}

void TestPreserviceCheck::outputWaitingForItsDisplay()
{
    QCOMPARE(displayChecks({output("Audience", OutputPlacement::Status::DisplayMissing)}, false),
             (QList<CheckLine>{{Area::Displays, Status::Problem, "Audience — Waiting: display not connected."}}));
}

void TestPreserviceCheck::outputWhoseDisplayIsTheOperatorScreen()
{
    QCOMPARE(displayChecks({output("Audience", OutputPlacement::Status::OperatorScreen)}, false),
             (QList<CheckLine>{{Area::Displays, Status::Problem,
                                "Audience — Waiting: chosen display is the operator screen, and no other is free."}}));

    // The livestream never looks for another display (#386), so its line doesn't say none is free.
    OutputCheck livestream = output("Livestream", OutputPlacement::Status::OperatorScreen);
    livestream.takesFreeDisplay = false;
    QCOMPARE(displayChecks({livestream}, false),
             (QList<CheckLine>{{Area::Displays, Status::Problem,
                                "Livestream — Waiting: chosen display is the operator screen."}}));
}

void TestPreserviceCheck::outputWithNoDisplayFree()
{
    OutputCheck stage = output("Stage", OutputPlacement::Status::NoDisplayChosen);
    QCOMPARE(displayChecks({stage}, false),
             (QList<CheckLine>{{Area::Displays, Status::Problem, "Stage — Waiting: no free display."}}));
}

void TestPreserviceCheck::outputTurnedOff()
{
    // #422. Off keeps the output on its display, showing black. The operator chose that, so it's a
    // warning, not a problem.
    OutputCheck audience = output("Audience", OutputPlacement::Status::Placed, "W156F1");
    audience.turnedOff = true;
    QCOMPARE(displayChecks({audience}, false),
             (QList<CheckLine>{{Area::Displays, Status::Warning, "Audience — turned off, so W156F1 shows black."}}));

    // The livestream keeps its background when off, so a keyed stream still shows the camera.
    OutputCheck livestream = output("Livestream", OutputPlacement::Status::Placed, "Encoder");
    livestream.takesFreeDisplay = false;
    livestream.turnedOff = true;
    livestream.offShows = "only its background";
    QCOMPARE(displayChecks({livestream}, false),
             (QList<CheckLine>{{Area::Displays, Status::Warning,
                                "Livestream — turned off, so Encoder shows only its background."}}));
}

void TestPreserviceCheck::livestreamNotUsedIsSkipped()
{
    OutputCheck livestream = output("Livestream", OutputPlacement::Status::NoDisplayChosen);
    livestream.takesFreeDisplay = false;
    const QList<CheckLine> lines = displayChecks(
        {output("Audience", OutputPlacement::Status::Placed, "A"), livestream}, false);
    QCOMPARE(lines.size(), 2);
    QCOMPARE(lines[1], (CheckLine{Area::Displays, Status::Skipped, "Livestream — Not in use: no display chosen."}));
}

void TestPreserviceCheck::livestreamChosenButMissingIsAProblem()
{
    OutputCheck livestream = output("Livestream", OutputPlacement::Status::DisplayMissing);
    livestream.takesFreeDisplay = false;
    QCOMPARE(statuses(displayChecks({livestream}, false)), QList<Status>{Status::Problem});
}

void TestPreserviceCheck::displaysReconnecting()
{
    // Placements change once the displays settle, so one line reports that instead of a line per output.
    QCOMPARE(displayChecks({output("Audience", OutputPlacement::Status::DisplayMissing),
                            output("Stage", OutputPlacement::Status::Placed, "B")},
                           true),
             (QList<CheckLine>{{Area::Displays, Status::Checking, "Displays are reconnecting…"}}));
}

void TestPreserviceCheck::midiListening()
{
    MidiCheck midi = midiReady();
    midi.inputs << MidiCheck::Input{"Network Session", true, true};
    QCOMPARE(midiChecks(midi),
             (QList<CheckLine>{{Area::Midi, Status::Ok, "Listening on IAC Driver Bus 1, Network Session."}}));
}

void TestPreserviceCheck::midiUnsupportedIsSkipped()
{
    MidiCheck midi = midiReady();
    midi.supported = false;
    QCOMPARE(midiChecks(midi),
             (QList<CheckLine>{{Area::Midi, Status::Skipped, "Not checked: MIDI isn't supported on this computer yet."}}));
}

void TestPreserviceCheck::midiNotMappedIsSkipped()
{
    // A church that runs no cues needs no input, so nothing is wrong.
    MidiCheck midi = midiReady();
    midi.profileHasMidi = false;
    midi.inputs.clear();
    QCOMPARE(midiChecks(midi), (QList<CheckLine>{{Area::Midi, Status::Skipped,
                                                  "Not checked: the mapping profile \"Playback\" has no MIDI cues."}}));
}

// #610. The default profile is used and has no MIDI cues. That must not look like a church that runs none.
void TestPreserviceCheck::unreadMappingsAreAProblem()
{
    MidiCheck midi = midiReady();
    midi.profileHasMidi = false;
    midi.mappingsProblem = "the library is in use by another program";
    QCOMPARE(midiChecks(midi), (QList<CheckLine>{{Area::Midi, Status::Problem,
                                                  "The saved mappings couldn't be read, so only the default keys work and no "
                                                  "MIDI cue does: the library is in use by another program."}}));
}

void TestPreserviceCheck::midiUnavailable()
{
    MidiCheck midi = midiReady();
    midi.unavailableReason = "CoreMIDI didn't start.";
    QCOMPARE(midiChecks(midi), (QList<CheckLine>{{Area::Midi, Status::Problem, "CoreMIDI didn't start."}}));
}

void TestPreserviceCheck::midiTurnedOff()
{
    // #384. The MIDI light turns cues off. Off is the operator's choice and stays off after a
    // restart, so it's one warning. An input that isn't there can't matter while cues are off.
    MidiCheck midi = midiReady();
    midi.enabled = false;
    QCOMPARE(midiChecks(midi),
             (QList<CheckLine>{{Area::Midi, Status::Warning, "MIDI cues are off. The MIDI light turns them on."}}));

    midi.inputs << MidiCheck::Input{"MIDI Interface", true, false} << MidiCheck::Input{"Launchpad", true, false};
    QCOMPARE(midiChecks(midi),
             (QList<CheckLine>{{Area::Midi, Status::Warning,
                                "MIDI cues are off. The MIDI light turns them on. MIDI Interface and Launchpad "
                                "aren't connected either."}}));

    // Turning it on wouldn't help when MIDI can't start, so the warning says that too.
    midi.inputs = {{"MIDI Interface", true, false}};
    midi.unavailableReason = "CoreMIDI didn't start.";
    QCOMPARE(midiChecks(midi),
             (QList<CheckLine>{{Area::Midi, Status::Warning,
                                "MIDI cues are off. The MIDI light turns them on. MIDI Interface isn't connected "
                                "either. CoreMIDI didn't start."}}));
}

void TestPreserviceCheck::midiChosenInputDisconnected()
{
    MidiCheck midi = midiReady();
    midi.inputs << MidiCheck::Input{"MIDI Interface", true, false};
    QCOMPARE(midiChecks(midi), (QList<CheckLine>{{Area::Midi, Status::Problem, "MIDI Interface isn't connected."},
                                                 {Area::Midi, Status::Ok, "Listening on IAC Driver Bus 1."}}));

    midi.inputs = {{"MIDI Interface", true, false}};
    QCOMPARE(midiChecks(midi), (QList<CheckLine>{{Area::Midi, Status::Problem, "MIDI Interface isn't connected."}}));
}

void TestPreserviceCheck::midiNoInputChosen()
{
    MidiCheck midi = midiReady();
    midi.inputs = {{"Launchpad", false, true}};
    QCOMPARE(midiChecks(midi), (QList<CheckLine>{{Area::Midi, Status::Problem,
                                                  "No MIDI input is chosen. Tick one in the MIDI tab of Settings."}}));
}

void TestPreserviceCheck::allSlideTextFits()
{
    QCOMPARE(textChecks({{"Amazing Grace", true, {}}, {"Countdown", false, {}}}, false),
             (QList<CheckLine>{{Area::Text, Status::Ok, "All slide text fits."}}));
}

void TestPreserviceCheck::cutTextIsListedByItemAndSlide()
{
    QCOMPARE(textChecks({{"Amazing Grace", true, {3}},
                         {"Joy to the World", true, {}},
                         {"John 3", true, {3, 5}},
                         {"Psalm 119", true, {3, 5, 7}},
                         {"Notices", true, {1, 2, 3, 4, 5, 6, 7, 8}},
                         {"Sermon", true, {1, 2, 3, 4, 5, 6, 7, 8, 11, 12, 13, 14}}},
                        false),
             (QList<CheckLine>{
                 {Area::Text, Status::Problem, "Amazing Grace: text is cut off on slide 3."},
                 {Area::Text, Status::Problem, "John 3: text is cut off on slides 3 and 5."},
                 {Area::Text, Status::Problem, "Psalm 119: text is cut off on slides 3, 5 and 7."},
                 {Area::Text, Status::Problem, "Notices: text is cut off on slides 1, 2, 3, 4, 5, 6, 7 and 8."},
                 {Area::Text, Status::Problem, "Sermon: text is cut off on slides 1, 2, 3, 4, 5, 6, 7, 8 and 4 more."},
             }));
}

void TestPreserviceCheck::cutTextFoundSoFarShowsWhileChecking()
{
    QCOMPARE(textChecks({{"Amazing Grace", true, {3}}, {"John 3", true, {}}}, true),
             (QList<CheckLine>{{Area::Text, Status::Problem, "Amazing Grace: text is cut off on slide 3."},
                               {Area::Text, Status::Checking, "Checking slide text…"}}));
}

void TestPreserviceCheck::noSlideTextIsSkipped()
{
    const QList<CheckLine> skipped{{Area::Text, Status::Skipped, "Not checked: the service has no slides with text."}};
    QCOMPARE(textChecks({}, false), skipped);
    QCOMPARE(textChecks({{"Countdown", false, {}}}, false), skipped);
}

void TestPreserviceCheck::readingsWithTheirText()
{
    QCOMPARE(scriptureChecks({{"John 3:16", true, {}}, {"Romans 8:28-39", true, {}}}),
             (QList<CheckLine>{{Area::Scripture, Status::Ok, "2 readings have their text."}}));
    QCOMPARE(scriptureChecks({{"John 3:16", true, {}}}),
             (QList<CheckLine>{{Area::Scripture, Status::Ok, "1 reading has its text."}}));
}

void TestPreserviceCheck::readingInItsFallback()
{
    // The reading shows, but in a different translation than planned, so it's a warning, not a problem.
    QCOMPARE(scriptureChecks({{"John 3:16", true, {"NIV shows in KJV: NIV isn't installed."}},
                              {"Psalm 23", true, {}}}),
             (QList<CheckLine>{{Area::Scripture, Status::Warning, "John 3:16: NIV shows in KJV: NIV isn't installed."},
                               {Area::Scripture, Status::Ok, "1 reading has its text."}}));
}

void TestPreserviceCheck::readingWithNoText()
{
    QCOMPARE(scriptureChecks({{"Hezekiah 1:1", false, {"Couldn't read the reference \"Hezekiah 1:1\": no such book"}}}),
             (QList<CheckLine>{{Area::Scripture, Status::Problem,
                                "Hezekiah 1:1: no text. Couldn't read the reference \"Hezekiah 1:1\": no such book"}}));
    QCOMPARE(scriptureChecks({{"John 3:16", false, {}}}),
             (QList<CheckLine>{{Area::Scripture, Status::Problem, "John 3:16: no text."}}));
}

void TestPreserviceCheck::noReadingsIsSkipped()
{
    QCOMPARE(scriptureChecks({}),
             (QList<CheckLine>{{Area::Scripture, Status::Skipped, "Not checked: the service has no readings."}}));
}

// #208
void TestPreserviceCheck::saysWhyAReadingsTextCantBeFetched()
{
    const QList<ReadingCheck> missing{{"John 3:16", true, {"John 3:16 shows in BSB."}}, {"Romans 8", true, {}}};
    const CheckLine reading{Area::Scripture, Status::Warning, "John 3:16: John 3:16 shows in BSB."};
    const CheckLine fine{Area::Scripture, Status::Ok, "1 reading has its text."};
    QCOMPARE(scriptureChecks(missing, {false, "API.Bible rejected the key."}),
             (QList<CheckLine>{{Area::Scripture, Status::Warning, "API.Bible rejected the key."}, reading, fine}));
    QCOMPARE(scriptureChecks(missing, {true, ""}),
             (QList<CheckLine>{{Area::Scripture, Status::Checking, "Getting text from API.Bible…"}, reading, fine}));
    // The problem doesn't affect a service whose readings all show as planned.
    QCOMPARE(scriptureChecks({{"Romans 8", true, {}}}, {true, "Couldn't reach API.Bible."}), QList<CheckLine>{fine});
}

void TestPreserviceCheck::decksUnchanged()
{
    QCOMPARE(deckChecks({{"Sermon", DeckState::Unchanged}, {"Announcements", DeckState::Unchanged}}),
             (QList<CheckLine>{{Area::Decks, Status::Ok, "2 decks unchanged since import."}}));
}

void TestPreserviceCheck::deckChangedOrMissing()
{
    QCOMPARE(deckChecks({{"Sermon", DeckState::Changed}, {"Announcements", DeckState::Missing},
                         {"Offering", DeckState::Unchanged}}),
             (QList<CheckLine>{{Area::Decks, Status::Problem,
                                "Sermon: the deck changed since it was imported. Re-import it from the item's menu."},
                               {Area::Decks, Status::Problem, "Announcements: the deck file isn't there any more."},
                               {Area::Decks, Status::Ok, "1 deck unchanged since import."}}));
}

void TestPreserviceCheck::deckNotScannedYet()
{
    // DeckWatch reports Unknown for a deck it hasn't scanned, as during a scan that hangs (#347).
    QCOMPARE(deckChecks({{"Sermon", DeckState::Unknown}}),
             (QList<CheckLine>{{Area::Decks, Status::Checking, "Sermon: its deck file hasn't been looked at yet."}}));
}

void TestPreserviceCheck::deckWithNoFileOnRecordIsSkipped()
{
    QCOMPARE(deckChecks({{"Old sermon", std::nullopt}}),
             (QList<CheckLine>{{Area::Decks, Status::Skipped,
                                "Not checked: Old sermon has no deck file on record to compare."}}));
}

void TestPreserviceCheck::noPresentationsIsSkipped()
{
    QCOMPARE(deckChecks({}),
             (QList<CheckLine>{{Area::Decks, Status::Skipped, "Not checked: the service has no presentations."}}));
}

void TestPreserviceCheck::deckImportedBeforeItsChangesWereTrackedIsSkipped()
{
    // Imported between schema v13 and #347: the deck's path is known but not how it was when
    // imported, so DeckWatch can only ever say Unknown.
    DeckCheck deck{"Sermon", DeckState::Unknown};
    deck.stamped = false;
    QCOMPARE(deckChecks({deck}),
             (QList<CheckLine>{{Area::Decks, Status::Skipped,
                                "Not checked: Sermon was imported before Visualis tracked deck changes. Re-import "
                                "it to track them."}}));

    // DeckWatch still knows when its file is gone, and a re-import can't fix that.
    deck.state = DeckState::Missing;
    QCOMPARE(deckChecks({deck}),
             (QList<CheckLine>{{Area::Decks, Status::Problem, "Sermon: the deck file isn't there any more."}}));
}

void TestPreserviceCheck::deckFilesOutOfReachDontVouchForUnchanged()
{
    // #347: a look that hangs on a network volume leaves DeckWatch's last answer, which may be
    // old. The pastor may have edited the deck since, so "unchanged" can't be vouched for.
    const QDateTime lastLooked(QDate(2026, 12, 20), QTime(9, 15));
    const QList<CheckLine> lines = deckChecks({{"Sermon", DeckState::Unchanged}, {"Offering", DeckState::Changed}},
                                              true, lastLooked);
    QCOMPARE(lines.size(), 2);
    QCOMPARE(lines[0].status, Status::Problem);   // a change it saw still stands
    QCOMPARE(lines[1], (CheckLine{Area::Decks, Status::Warning,
                                  QStringLiteral("Can't reach the deck files, so a change since %1 wouldn't show.")
                                      .arg(QLocale().toString(lastLooked.time(), QLocale::ShortFormat))}));

    // A first look that hangs, as with the NAS down on Sunday morning: the warning stands for the
    // decks not looked at yet, so nothing stays "checking" for as long as the hang lasts.
    QCOMPARE(deckChecks({{"Sermon", DeckState::Unknown}}, true, {}),
             (QList<CheckLine>{{Area::Decks, Status::Warning, "Can't reach the deck files yet."}}));
}

void TestPreserviceCheck::planNotImported()
{
    QCOMPARE(planCheck({}), (CheckLine{Area::PlanningCenter, Status::Skipped,
                                       "Not checked: the service wasn't imported from Planning Center."}));
}

namespace {

const QDateTime kImportedAt(QDate(2026, 12, 18), QTime(14, 5), QTimeZone::UTC);
using Compared = PlanCheck::Comparison::State;
using Kind = ReimportChange::Kind;

PlanCheck imported(Compared state, const QList<ReimportChange> &changes = {}, const QDateTime &at = kImportedAt)
{
    PlanCheck plan;
    plan.imported = true;
    plan.lastImportedAt = at;
    plan.comparison.state = state;
    plan.comparison.changes = changes;
    return plan;
}

QString shortTime(const QDateTime &at)
{
    return QLocale().toString(at.toLocalTime(), QLocale::ShortFormat);
}

} // namespace

void TestPreserviceCheck::planNotComparedYet()
{
    // The comparison reads Planning Center, so it doesn't start until the check runs.
    QCOMPARE(planCheck(imported(Compared::NotYet)),
             (CheckLine{Area::PlanningCenter, Status::Skipped,
                        "Not compared with the plan yet. Last imported " + shortTime(kImportedAt) + "."}));
    // A service file can name a plan with no import time.
    QCOMPARE(planCheck(imported(Compared::NotYet, {}, {})).text, QStringLiteral("Not compared with the plan yet."));
}

void TestPreserviceCheck::planBeingCompared()
{
    QCOMPARE(planCheck(imported(Compared::Comparing)),
             (CheckLine{Area::PlanningCenter, Status::Checking, "Comparing with the plan in Planning Center…"}));
}

void TestPreserviceCheck::planUnchangedSinceImport()
{
    QCOMPARE(planCheck(imported(Compared::Done)),
             (CheckLine{Area::PlanningCenter, Status::Ok, "Unchanged in Planning Center since import."}));
}

void TestPreserviceCheck::planChangedSinceImportCountsItems()
{
    const QUuid a = QUuid::createUuid(), b = QUuid::createUuid();
    const PlanCheck plan = imported(
        Compared::Done, {{Kind::Added, a, "Offering", {}, {}, {}},
                         {Kind::Moved, b, "Welcome", {}, {}, {}},
                         {Kind::Changed, b, "Welcome", "title", "Hello → Welcome", {}},   // the same item again
                         {Kind::ChangedButDeleted, {}, "Countdown", {}, {}, "9001"}});    // deleted here: no item id
    QCOMPARE(planCheck(plan),
             (CheckLine{Area::PlanningCenter, Status::Warning,
                        "3 items changed in Planning Center since import. 1 added, 1 moved, 1 changed, "
                        "1 you removed changed in Planning Center.",
                        CheckLine::Action::UpdateFromPlan}));

    // The operator's own edit takes precedence over Planning Center's edit, but the plan still counts
    // as changed.
    QCOMPARE(planCheck(imported(Compared::Done, {{Kind::KeptEdit, a, "Offering", "title", "Offering → Tithes", {}}})).text,
             QStringLiteral("1 item changed in Planning Center since import. Kept 1 of your edits."));
}

void TestPreserviceCheck::planPartlyUnreadableIsNotAChange()
{
    // A record that never parses fails on every read. It isn't a change, but the line says that
    // record wasn't compared, and it's a warning: a song swapped in its slot wouldn't show.
    const QUuid a = QUuid::createUuid(), b = QUuid::createUuid();
    const ReimportChange item{Kind::Unreadable, a, "Song", {}, "couldn't be read from Planning Center; left as it was", {}};
    const ReimportChange wholePlan{Kind::Unreadable, {}, {}, {}, "part of the plan couldn't be read", {}};
    QCOMPARE(planCheck(imported(Compared::Done, {item, wholePlan})),
             (CheckLine{Area::PlanningCenter, Status::Warning,
                        "Unchanged in Planning Center since import. Part of the plan couldn't be read, so it wasn't "
                        "all compared."}));
    QCOMPARE(planCheck(imported(Compared::Done, {item, {Kind::Added, b, "Offering", {}, {}, {}}})),
             (CheckLine{Area::PlanningCenter, Status::Warning,
                        "1 item changed in Planning Center since import. 1 added. Part of the plan couldn't be read, "
                        "so it wasn't all compared.",
                        CheckLine::Action::UpdateFromPlan}));
}

void TestPreserviceCheck::planSaysWhenItWasCompared()
{
    // Opening the check again can show an answer from a minute ago, so the line says when it's from.
    PlanCheck plan = imported(Compared::Done);
    plan.comparison.comparedAt = QDateTime(QDate(2026, 12, 20), QTime(9, 41), QTimeZone::UTC);
    QCOMPARE(planCheck(plan).text,
             "Unchanged in Planning Center since import. Compared at "
                 + QLocale().toString(plan.comparison.comparedAt.toLocalTime().time(), QLocale::ShortFormat) + ".");
}

void TestPreserviceCheck::planThatCouldNotBeReadIsAWarning()
{
    // When the operator isn't signed in, is offline, or is rate-limited, the line never passes silently.
    PlanCheck plan = imported(Compared::Failed);
    plan.comparison.why = "Not signed in to Planning Center.";
    QCOMPARE(planCheck(plan),
             (CheckLine{Area::PlanningCenter, Status::Warning,
                        "Not compared with the plan. Not signed in to Planning Center. Last imported "
                            + shortTime(kImportedAt) + "."}));
}

void TestPreserviceCheck::problemCountCountsProblemsOnly()
{
    QCOMPARE(problemCount({{Area::Media, Status::Problem, "a"}, {Area::Midi, Status::Warning, "b"},
                           {Area::Decks, Status::Skipped, "c"}, {Area::Displays, Status::Problem, "d"},
                           {Area::Scripture, Status::Checking, "e"}, {Area::Media, Status::Ok, "f"}}),
             2);
}

void TestPreserviceCheck::problemSummary()
{
    QCOMPARE(visualis::problemSummary({{Area::Media, Status::Ok, "a"}, {Area::Midi, Status::Warning, "b"}}),
             QStringLiteral("No problems found."));
    QCOMPARE(visualis::problemSummary({{Area::Media, Status::Problem, "a"}}), QStringLiteral("1 problem found."));
    // A check still running may yet find one.
    QCOMPARE(visualis::problemSummary({{Area::Media, Status::Checking, "a"}, {Area::Midi, Status::Ok, "b"}}),
             QStringLiteral("Still checking…"));
    QCOMPARE(visualis::problemSummary({{Area::Media, Status::Checking, "a"}, {Area::Decks, Status::Problem, "b"}}),
             QStringLiteral("1 problem found."));
    QCOMPARE(visualis::problemSummary({{Area::Media, Status::Problem, "a"}, {Area::Decks, Status::Problem, "b"}}),
             QStringLiteral("2 problems found."));
}

void TestPreserviceCheck::theListGoesDisplaysMidiThenTheService()
{
    ServiceCheck service;
    service.readings = {{"John 3:16", true, {}}};
    service.decks = {{"Sermon", DeckState::Unchanged}};
    service.songsNotInLibrary = {"Amazing Grace"};
    service.songsWithoutLyrics = {"Doxology"};
    const QList<CheckLine> lines = preserviceChecks({output("Audience", OutputPlacement::Status::Placed, "A")}, false,
                                                    midiReady(), service);
    QList<Area> areas;
    for (const CheckLine &line : lines)
        areas << line.area;
    QCOMPARE(areas, (QList<Area>{Area::Displays, Area::Midi, Area::Songs, Area::Songs, Area::Media, Area::Scripture,
                                 Area::Text, Area::Decks, Area::PlanningCenter}));
    QCOMPARE(lines.mid(2, 2), songChecks({"Amazing Grace"}, {"Doxology"}));
    QCOMPARE(lines[8], planCheck({}));
}

void TestPreserviceCheck::noServiceOpen()
{
    // The displays and MIDI belong to this computer, so the check covers them with no service open.
    const QList<CheckLine> lines = preserviceChecks({output("Audience", OutputPlacement::Status::Placed, "A")}, false,
                                                    midiReady(), std::nullopt);
    QCOMPARE(lines.mid(2), (QList<CheckLine>{{Area::Media, Status::Skipped, "Not checked: no service is open."},
                                             {Area::Scripture, Status::Skipped, "Not checked: no service is open."},
                                             {Area::Text, Status::Skipped, "Not checked: no service is open."},
                                             {Area::Decks, Status::Skipped, "Not checked: no service is open."},
                                             {Area::PlanningCenter, Status::Skipped, "Not checked: no service is open."}}));
    QCOMPARE(lines[0].area, Area::Displays);
    QCOMPARE(lines[1].area, Area::Midi);
}

QTEST_GUILESS_MAIN(TestPreserviceCheck)
#include "tst_preservicecheck.moc"
