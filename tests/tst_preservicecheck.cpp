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

// MIDI that can be used, with a profile that has MIDI cues, listening on one input.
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
    void midiUnavailable();
    void midiTurnedOff();
    void midiChosenInputDisconnected();
    void midiNoInputChosen();
    void readingsWithTheirText();
    void readingInItsFallback();
    void readingWithNoText();
    void noReadingsIsSkipped();
    void decksUnchanged();
    void deckChangedOrMissing();
    void deckNotScannedYet();
    void deckWithNoFileOnRecordIsSkipped();
    void noPresentationsIsSkipped();
    void planNotImported();
    void planImportedIsNotComparedYet();
    void problemCountCountsProblemsOnly();
};

void TestPreserviceCheck::mediaFoundNothingWrong()
{
    const CheckLine line = mediaCheck(false, "");
    QCOMPARE(line.area, Area::Media);
    QCOMPARE(line.status, Status::Ok);
    QCOMPARE(line.text, "All media present and verified.");
}

void TestPreserviceCheck::mediaStillChecking()
{
    // A summary from the last run is old news while a new one runs.
    QCOMPARE(mediaCheck(true, "1 item has missing media."),
             (CheckLine{Area::Media, Status::Checking, "Checking media…"}));
}

void TestPreserviceCheck::mediaProblemsAreThePreflightSummary()
{
    QCOMPARE(mediaCheck(false, "2 items have missing media."),
             (CheckLine{Area::Media, Status::Problem, "2 items have missing media."}));
}

void TestPreserviceCheck::outputOnItsDisplay()
{
    QCOMPARE(displayChecks({output("Audience", OutputPlacement::Status::Placed, "W156F1")}, false),
             (QList<CheckLine>{{Area::Displays, Status::Ok, "Audience: on W156F1."}}));
}

void TestPreserviceCheck::outputOnAStandIn()
{
    // #456: its chosen display is the operator screen, so it shows on a free one. It shows,
    // so it's no problem, but the operator should know where.
    QCOMPARE(displayChecks({output("Stage", OutputPlacement::Status::PlacedInstead, "DELL U2720Q")}, false),
             (QList<CheckLine>{{Area::Displays, Status::Ok,
                                "Stage: on DELL U2720Q, standing in for its chosen display, the operator screen."}}));
}

void TestPreserviceCheck::outputWaitingForItsDisplay()
{
    QCOMPARE(displayChecks({output("Audience", OutputPlacement::Status::DisplayMissing)}, false),
             (QList<CheckLine>{{Area::Displays, Status::Problem, "Audience: its display isn't connected."}}));
}

void TestPreserviceCheck::outputWhoseDisplayIsTheOperatorScreen()
{
    QCOMPARE(displayChecks({output("Audience", OutputPlacement::Status::OperatorScreen)}, false),
             (QList<CheckLine>{{Area::Displays, Status::Problem,
                                "Audience: its display is the operator screen, and no other display is free."}}));
}

void TestPreserviceCheck::outputWithNoDisplayFree()
{
    OutputCheck stage = output("Stage", OutputPlacement::Status::NoDisplayChosen);
    QCOMPARE(displayChecks({stage}, false),
             (QList<CheckLine>{{Area::Displays, Status::Problem,
                                "Stage: no display is free for it. Connect one, or choose one in Displays."}}));
}

void TestPreserviceCheck::outputTurnedOff()
{
    // #422: off keeps it on its display, showing black, so nothing the service sends shows.
    OutputCheck audience = output("Audience", OutputPlacement::Status::Placed, "W156F1");
    audience.turnedOff = true;
    QCOMPARE(displayChecks({audience}, false),
             (QList<CheckLine>{{Area::Displays, Status::Problem, "Audience: turned off, so W156F1 shows black."}}));

    // The livestream keeps its background when off, so a keyed stream still shows the camera.
    OutputCheck livestream = output("Livestream", OutputPlacement::Status::Placed, "Encoder");
    livestream.needsDisplay = false;
    livestream.turnedOff = true;
    livestream.offShows = "only its background";
    QCOMPARE(displayChecks({livestream}, false),
             (QList<CheckLine>{{Area::Displays, Status::Problem,
                                "Livestream: turned off, so Encoder shows only its background."}}));
}

void TestPreserviceCheck::livestreamNotUsedIsSkipped()
{
    OutputCheck livestream = output("Livestream", OutputPlacement::Status::NoDisplayChosen);
    livestream.needsDisplay = false;
    const QList<CheckLine> lines = displayChecks(
        {output("Audience", OutputPlacement::Status::Placed, "A"), livestream}, false);
    QCOMPARE(lines.size(), 2);
    QCOMPARE(lines[1], (CheckLine{Area::Displays, Status::Skipped, "Livestream: not used, as no display is chosen for it."}));
}

void TestPreserviceCheck::livestreamChosenButMissingIsAProblem()
{
    OutputCheck livestream = output("Livestream", OutputPlacement::Status::DisplayMissing);
    livestream.needsDisplay = false;
    QCOMPARE(statuses(displayChecks({livestream}, false)), QList<Status>{Status::Problem});
}

void TestPreserviceCheck::displaysReconnecting()
{
    // Placements move once the displays settle, so one line says so instead of each output's.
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
    // A church that runs no cues needs no input; nothing is wrong.
    MidiCheck midi = midiReady();
    midi.profileHasMidi = false;
    midi.inputs.clear();
    QCOMPARE(midiChecks(midi), (QList<CheckLine>{{Area::Midi, Status::Skipped,
                                                  "Not checked: the mapping profile \"Playback\" has no MIDI cues."}}));
}

void TestPreserviceCheck::midiUnavailable()
{
    MidiCheck midi = midiReady();
    midi.unavailableReason = "CoreMIDI didn't start.";
    QCOMPARE(midiChecks(midi), (QList<CheckLine>{{Area::Midi, Status::Problem, "CoreMIDI didn't start."}}));
}

void TestPreserviceCheck::midiTurnedOff()
{
    // #384: the MIDI light turns cues off; the inputs are still worth checking.
    MidiCheck midi = midiReady();
    midi.enabled = false;
    QCOMPARE(midiChecks(midi),
             (QList<CheckLine>{{Area::Midi, Status::Problem, "MIDI cues are off. The MIDI light turns them on."},
                               {Area::Midi, Status::Ok, "Listening on IAC Driver Bus 1."}}));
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

void TestPreserviceCheck::readingsWithTheirText()
{
    QCOMPARE(scriptureChecks({{"John 3:16", true, {}}, {"Romans 8:28-39", true, {}}}),
             (QList<CheckLine>{{Area::Scripture, Status::Ok, "2 readings have their text."}}));
    QCOMPARE(scriptureChecks({{"John 3:16", true, {}}}),
             (QList<CheckLine>{{Area::Scripture, Status::Ok, "1 reading has its text."}}));
}

void TestPreserviceCheck::readingInItsFallback()
{
    // It shows, in another translation than planned: worth a look, not a stop.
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
    // DeckWatch says Unknown for a deck it hasn't scanned, as during a scan that hangs (#347).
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

void TestPreserviceCheck::planNotImported()
{
    QCOMPARE(planCheck(false, {}), (CheckLine{Area::PlanningCenter, Status::Skipped,
                                              "Not checked: the service wasn't imported from Planning Center."}));
}

void TestPreserviceCheck::planImportedIsNotComparedYet()
{
    // Comparing with the plan is #546; until then the line says what it can, and that it didn't.
    const QDateTime at(QDate(2026, 12, 18), QTime(14, 5), QTimeZone::UTC);
    const CheckLine line = planCheck(true, at);
    QCOMPARE(line.area, Area::PlanningCenter);
    QCOMPARE(line.status, Status::Skipped);
    QVERIFY2(line.text.startsWith("Not compared with the plan. Last imported "), qPrintable(line.text));
    QVERIFY2(line.text.contains(QLocale().toString(at.toLocalTime(), QLocale::ShortFormat)), qPrintable(line.text));
    QVERIFY2(line.text.endsWith("Update from Planning Center shows what changed."), qPrintable(line.text));
}

void TestPreserviceCheck::problemCountCountsProblemsOnly()
{
    QCOMPARE(problemCount({{Area::Media, Status::Problem, "a"}, {Area::Midi, Status::Warning, "b"},
                           {Area::Decks, Status::Skipped, "c"}, {Area::Displays, Status::Problem, "d"},
                           {Area::Scripture, Status::Checking, "e"}, {Area::Media, Status::Ok, "f"}}),
             2);
}

QTEST_GUILESS_MAIN(TestPreserviceCheck)
#include "tst_preservicecheck.moc"
