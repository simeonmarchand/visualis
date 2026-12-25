#include "input/mappingprofile.h"

#include "live/commands.h"

#include <QtTest>

using namespace visualis;

namespace {

using Kind = MidiMessage::Kind;
using Source = Mapping::Source;
using Pass = Mapping::Pass;

MidiMessage message(Kind kind, int channel, int data1, int data2 = 100)
{
    MidiMessage m;
    m.kind = kind;
    m.channel = channel;
    m.data1 = data1;
    m.data2 = data2;
    return m;
}

Mapping passRow(Source source, int channel, Pass pass, const QString &command, int countFrom = 0, int number = 0)
{
    Mapping m;
    m.source = source;
    m.channel = channel;
    m.number = number;
    m.pass = pass;
    m.countFrom = countFrom;
    m.command = command;
    return m;
}

Mapping keyRow(const QString &key, const QString &command, const QVariant &argument = {})
{
    Mapping m;
    m.key = key;
    m.command = command;
    m.argument = argument;
    return m;
}

Mapping midiRow(Source source, int channel, int number, const QString &command, const QVariant &argument = {})
{
    Mapping m;
    m.source = source;
    m.channel = channel;
    m.number = number;
    m.command = command;
    m.argument = argument;
    return m;
}

// A slide's hot key argument (#532) holds the song's id and the slide's key, "<group id>/<index>".
const QVariantList kSongSlide{QStringLiteral("6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a10"),
                              QStringLiteral("9b2d4e61-7c3a-4f58-8e19-a0b2c3d4e5f6/1")};

MappingProfile profileOf(const QList<Mapping> &rows)
{
    return {"p", "Test", rows};
}

QString commandRun(const MappingProfile &profile, const MidiMessage &m)
{
    const auto call = commandFor(profile, m);
    return call ? call->command : QString();
}

} // namespace

// The mapping table (#381). It tests which command a key or MIDI message runs in each profile,
// and how the library stores profiles.
class MappingProfileTest : public QObject
{
    Q_OBJECT

private slots:
    // The pre-service check (#354) checks the MIDI inputs only for a profile with MIDI rows.
    void hasMidiIsTrueForAProfileWithAMidiRow()
    {
        MappingProfile profile = defaultProfile();
        QVERIFY(!profile.hasMidi());
        profile.mappings.append(Mapping{.source = Mapping::Source::NoteOn, .number = 60, .command = "next_slide"});
        QVERIFY(profile.hasMidi());
    }

    void aNoteOnRunsTheRowForItsNoteAndChannel()
    {
        const MappingProfile p = profileOf({midiRow(Source::NoteOn, 2, 60, "clear_all")});
        QCOMPARE(commandFor(p, message(Kind::NoteOn, 2, 60)), (CommandCall{"clear_all", {}}));
        QCOMPARE(commandRun(p, message(Kind::NoteOn, 3, 60)), QString());
        QCOMPARE(commandRun(p, message(Kind::NoteOn, 2, 61)), QString());
        QCOMPARE(commandRun(p, message(Kind::NoteOff, 2, 60)), QString());
        QCOMPARE(commandRun(p, message(Kind::ControlChange, 2, 60)), QString());
    }

    void aRowForAnyChannelMatchesEveryChannel()
    {
        const MappingProfile p = profileOf({midiRow(Source::ProgramChange, 0, 5, "black")});
        QCOMPARE(commandRun(p, message(Kind::ProgramChange, 1, 5, 0)), "black");
        QCOMPARE(commandRun(p, message(Kind::ProgramChange, 16, 5, 0)), "black");
        QCOMPARE(commandRun(p, message(Kind::ProgramChange, 16, 6, 0)), QString());
    }

    // A button that sends 127 on press and 0 on release runs its command once.
    void aControlChangeRunsOnlyWhenItsValueIsntZero()
    {
        const MappingProfile p = profileOf({midiRow(Source::ControlChange, 1, 20, "next_slide")});
        QCOMPARE(commandRun(p, message(Kind::ControlChange, 1, 20, 127)), "next_slide");
        QCOMPARE(commandRun(p, message(Kind::ControlChange, 1, 20, 1)), "next_slide");
        QCOMPARE(commandRun(p, message(Kind::ControlChange, 1, 20, 0)), QString());
    }

    void theMostSpecificRowWins()
    {
        // Listed least specific first, so table order can't decide the match.
        const MappingProfile p = profileOf({
            passRow(Source::NoteOn, 0, Pass::Number, "goto_slide"),
            passRow(Source::NoteOn, 1, Pass::Number, "goto_item"),
            midiRow(Source::NoteOn, 0, 60, "black"),
            midiRow(Source::NoteOn, 1, 60, "clear_all"),
        });
        QCOMPARE(commandRun(p, message(Kind::NoteOn, 1, 60)), "clear_all");
        QCOMPARE(commandRun(p, message(Kind::NoteOn, 2, 60)), "black");
        QCOMPARE(commandRun(p, message(Kind::NoteOn, 1, 61)), "goto_item");
        QCOMPARE(commandRun(p, message(Kind::NoteOn, 2, 61)), "goto_slide");
    }

    // Plan 5.8's scheme, where the note or program number is the slide or item.
    void aPassRowTakesTheNumberFromTheMessage()
    {
        const MappingProfile p = profileOf({
            passRow(Source::NoteOn, 1, Pass::Number, "goto_slide"),
            passRow(Source::ProgramChange, 1, Pass::Number, "goto_item", 1),
            passRow(Source::ControlChange, 1, Pass::Number, "goto_slide", 0, 20),
        });
        QCOMPARE(commandFor(p, message(Kind::NoteOn, 1, 3)), (CommandCall{"goto_slide", 3}));
        QCOMPARE(commandFor(p, message(Kind::NoteOn, 1, 0)), (CommandCall{"goto_slide", 0}));
        // Counting from 1, program 1 is the first item, and program 0 runs nothing.
        QCOMPARE(commandFor(p, message(Kind::ProgramChange, 1, 1, 0)), (CommandCall{"goto_item", 0}));
        QCOMPARE(commandFor(p, message(Kind::ProgramChange, 1, 0, 0)), std::nullopt);
        // A control change's value is the number, and 0 counts.
        QCOMPARE(commandFor(p, message(Kind::ControlChange, 1, 20, 7)), (CommandCall{"goto_slide", 7}));
        QCOMPARE(commandFor(p, message(Kind::ControlChange, 1, 20, 0)), (CommandCall{"goto_slide", 0}));
        QCOMPARE(commandFor(p, message(Kind::ControlChange, 1, 21, 7)), std::nullopt);
    }

    // ProPresenter's slide controls, which Playback's ProPresenter cues use. The note is the
    // item and the velocity is the slide.
    void anItemAndSlideRowTakesTheItemFromTheNoteAndTheSlideFromTheVelocity()
    {
        // A velocity of 0 is a Note Off, so velocity 1 is always the first slide. countFrom is for
        // the item only, since a sender may number items from 0 and slides from 1 (review r1 #1).
        const MappingProfile from0 = profileOf({passRow(Source::NoteOn, 1, Pass::ItemAndSlide, "goto_item")});
        QCOMPARE(commandFor(from0, message(Kind::NoteOn, 1, 0, 1)), (CommandCall{"goto_item", QVariantList{0, 0}}));
        QCOMPARE(commandFor(from0, message(Kind::NoteOn, 1, 2, 5)), (CommandCall{"goto_item", QVariantList{2, 4}}));
        const MappingProfile from1 = profileOf({passRow(Source::NoteOn, 1, Pass::ItemAndSlide, "goto_item", 1)});
        QCOMPARE(commandFor(from1, message(Kind::NoteOn, 1, 1, 1)), (CommandCall{"goto_item", QVariantList{0, 0}}));
        QCOMPARE(commandFor(from1, message(Kind::NoteOn, 1, 0, 1)), std::nullopt);
    }

    void rowsThatCantBeUsedAreExplained_data()
    {
        QTest::addColumn<Mapping>("row");
        QTest::addColumn<bool>("usable");
        QTest::newRow("key") << keyRow("PgDown", "next_slide") << true;
        QTest::newRow("key not set yet") << keyRow("", "next_slide") << true;
        QTest::newRow("no command") << keyRow("X", "") << false;
        QTest::newRow("unknown command") << keyRow("X", "launch_rockets") << false;
        QTest::newRow("slide number") << keyRow("X", "goto_slide", 2) << true;
        QTest::newRow("no slide number") << keyRow("X", "goto_slide") << false;
        QTest::newRow("slide number as text") << keyRow("X", "goto_slide", "2") << false;
        QTest::newRow("negative item") << keyRow("X", "goto_item", -1) << false;
        QTest::newRow("group key") << keyRow("X", "goto_group", "C") << true;
        QTest::newRow("group key not a letter") << keyRow("X", "goto_group", "1") << false;
        QTest::newRow("song slide") << keyRow("X", "goto_song_slide", kSongSlide) << true;
        QTest::newRow("song slide not set") << keyRow("X", "goto_song_slide") << false;
        QTest::newRow("song slide, song not an id")
            << keyRow("X", "goto_song_slide", QVariantList{"song", kSongSlide[1]}) << false;
        QTest::newRow("song slide, key with no index")
            << keyRow("X", "goto_song_slide", QVariantList{kSongSlide[0], "9b2d4e61-7c3a-4f58-8e19-a0b2c3d4e5f6"}) << false;
        QTest::newRow("song slide, key with no group")
            << keyRow("X", "goto_song_slide", QVariantList{kSongSlide[0], "chorus/1"}) << false;
        QTest::newRow("song slide, negative index")
            << keyRow("X", "goto_song_slide", QVariantList{kSongSlide[0], "9b2d4e61-7c3a-4f58-8e19-a0b2c3d4e5f6/-1"}) << false;
        QTest::newRow("song slide, a third part") << keyRow("X", "goto_song_slide", kSongSlide + QVariantList{1}) << false;
        QTest::newRow("stage timer") << keyRow("X", "start_stage_timer", "6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a10") << true;
        QTest::newRow("no stage timer") << keyRow("X", "start_stage_timer") << false;
        QTest::newRow("pause the stage timer") << keyRow("X", "pause_stage_timer") << true;
        QTest::newRow("channel 17") << midiRow(Source::NoteOn, 17, 60, "black") << false;
        QTest::newRow("note 128") << midiRow(Source::NoteOn, 1, 128, "black") << false;
        QTest::newRow("pass on a key") << [] { Mapping m = keyRow("X", "goto_slide"); m.pass = Pass::Number; return m; }() << false;
        QTest::newRow("pass for clear") << passRow(Source::NoteOn, 1, Pass::Number, "clear_all") << false;
        QTest::newRow("item and slide from a program") << passRow(Source::ProgramChange, 1, Pass::ItemAndSlide, "goto_item") << false;
        QTest::newRow("count from 2") << passRow(Source::NoteOn, 1, Pass::Number, "goto_slide", 2) << false;
    }

    void rowsThatCantBeUsedAreExplained()
    {
        QFETCH(Mapping, row);
        QFETCH(bool, usable);
        QCOMPARE(mappingProblem(row).isEmpty(), usable);
    }

    void thePassesARowCanUseFollowItsSourceAndCommand()
    {
        using Arg = CommandArgument;
        QCOMPARE(allowedPasses(Source::Key, Arg::ItemIndex), QList<Pass>{Pass::None});
        QCOMPARE(allowedPasses(Source::NoteOn, Arg::None), QList<Pass>{Pass::None});
        QCOMPARE(allowedPasses(Source::NoteOn, Arg::GroupKey), QList<Pass>{Pass::None});
        QCOMPARE(allowedPasses(Source::NoteOn, Arg::SlideIndex), (QList<Pass>{Pass::None, Pass::Number}));
        QCOMPARE(allowedPasses(Source::NoteOn, Arg::ItemIndex), (QList<Pass>{Pass::None, Pass::Number, Pass::ItemAndSlide}));
        QCOMPARE(allowedPasses(Source::ControlChange, Arg::ItemIndex), (QList<Pass>{Pass::None, Pass::Number}));
        QCOMPARE(allowedPasses(Source::NoteOn, Arg::SongSlide), QList<Pass>{Pass::None});
    }

    // Settings changes one field at a time, so the rest of the row adjusts to match. A row is never
    // refused because of a field the operator didn't touch (thermo #1).
    void anEditedRowIsFittedToWhatItCanTake_data()
    {
        QTest::addColumn<Mapping>("before");
        QTest::addColumn<Mapping>("edited");
        QTest::addColumn<Mapping>("expected");

        const Mapping itemAndSlide = passRow(Source::NoteOn, 1, Pass::ItemAndSlide, "goto_item", 1);
        QTest::newRow("item and slide, then Go to Slide")
            << itemAndSlide << [&] { Mapping m = itemAndSlide; m.command = "goto_slide"; return m; }()
            << passRow(Source::NoteOn, 1, Pass::Number, "goto_slide", 1);
        QTest::newRow("item and slide, then a program change")
            << itemAndSlide << [&] { Mapping m = itemAndSlide; m.source = Source::ProgramChange; return m; }()
            << passRow(Source::ProgramChange, 1, Pass::Number, "goto_item", 1);
        const Mapping slideFromNote = passRow(Source::NoteOn, 1, Pass::Number, "goto_slide", 1);
        QTest::newRow("a pass, then Clear All")
            << slideFromNote << [&] { Mapping m = slideFromNote; m.command = "clear_all"; return m; }()
            << midiRow(Source::NoteOn, 1, 0, "clear_all");
        const Mapping slideFromCc = passRow(Source::ControlChange, 1, Pass::Number, "goto_slide", 0, 20);
        QTest::newRow("a control change keeps its controller")
            << slideFromCc << slideFromCc << slideFromCc;
        QTest::newRow("a pass that answers any note drops its number")
            << midiRow(Source::NoteOn, 1, 64, "goto_slide", 3)
            << [] { Mapping m = midiRow(Source::NoteOn, 1, 64, "goto_slide", 3); m.pass = Pass::Number; return m; }()
            << passRow(Source::NoteOn, 1, Pass::Number, "goto_slide");
        const Mapping slide4 = keyRow("G", "goto_slide", 4);
        QTest::newRow("a slide, then Go to Group")
            << slide4 << [&] { Mapping m = slide4; m.command = "goto_group"; return m; }() << keyRow("G", "goto_group", "A");
        QTest::newRow("a slide, then Go to Item")
            << slide4 << [&] { Mapping m = slide4; m.command = "goto_item"; return m; }() << keyRow("G", "goto_item", 0);
        QTest::newRow("a slide, then another slide")
            << slide4 << keyRow("G", "goto_slide", 6) << keyRow("G", "goto_slide", 6);
        QTest::newRow("a slide, then Clear All")
            << slide4 << [&] { Mapping m = slide4; m.command = "clear_all"; return m; }() << keyRow("G", "clear_all");
        QTest::newRow("MIDI, then a key")
            << slideFromNote << [&] { Mapping m = slideFromNote; m.source = Source::Key; return m; }() << keyRow("", "goto_slide", 0);
        QTest::newRow("a key, then MIDI")
            << slide4 << [&] { Mapping m = slide4; m.source = Source::NoteOn; return m; }() << midiRow(Source::NoteOn, 0, 0, "goto_slide", 4);
        // A slide's hot key (#532) moved to MIDI in Settings keeps its slide.
        const Mapping hotKey = keyRow("G", "goto_song_slide", kSongSlide);
        QTest::newRow("a slide hot key, then MIDI")
            << hotKey << [&] { Mapping m = hotKey; m.source = Source::NoteOn; return m; }()
            << midiRow(Source::NoteOn, 0, 0, "goto_song_slide", kSongSlide);
        QTest::newRow("a slide hot key, then Clear All")
            << hotKey << [&] { Mapping m = hotKey; m.command = "clear_all"; return m; }() << keyRow("G", "clear_all");
    }

    void anEditedRowIsFittedToWhatItCanTake()
    {
        QFETCH(Mapping, before);
        QFETCH(Mapping, edited);
        QFETCH(Mapping, expected);
        const Mapping row = fitted(edited, before);
        QCOMPARE(row, expected);
        QCOMPARE(mappingProblem(row), QString());
    }

    // Settings has no way to pick a song's slide, so choosing Go to Song Slide there leaves the row
    // without one and says where to set it (#532).
    void aSongSlideIsntPickedInSettings()
    {
        const Mapping slide4 = keyRow("G", "goto_slide", 4);
        Mapping edited = slide4;
        edited.command = "goto_song_slide";
        const Mapping row = fitted(edited, slide4);
        QVERIFY(!row.argument.isValid());
        QVERIFY(mappingProblem(row).contains("Hot Key"));
    }

    void rowsWithTheSameTriggerAreFound()
    {
        QVERIFY(sameTrigger(keyRow("C", "clear_text"), keyRow("C", "black")));
        QVERIFY(!sameTrigger(keyRow("C", "clear_text"), keyRow("B", "clear_text")));
        QVERIFY(!sameTrigger(keyRow("", "clear_text"), keyRow("", "black")));   // keys not set yet
        QVERIFY(sameTrigger(midiRow(Source::NoteOn, 1, 60, "black"), midiRow(Source::NoteOn, 1, 60, "logo")));
        QVERIFY(!sameTrigger(midiRow(Source::NoteOn, 1, 60, "black"), midiRow(Source::NoteOn, 0, 60, "logo")));
        QVERIFY(!sameTrigger(midiRow(Source::NoteOn, 1, 60, "black"), midiRow(Source::ControlChange, 1, 60, "logo")));
        QVERIFY(sameTrigger(passRow(Source::NoteOn, 1, Pass::Number, "goto_slide"),
                            passRow(Source::NoteOn, 1, Pass::ItemAndSlide, "goto_item")));
        QVERIFY(!sameTrigger(passRow(Source::NoteOn, 1, Pass::Number, "goto_slide"), midiRow(Source::NoteOn, 1, 60, "black")));
        QVERIFY(sameTrigger(passRow(Source::ControlChange, 1, Pass::Number, "goto_slide", 0, 20),
                            midiRow(Source::ControlChange, 1, 20, "black")));
    }

    // #382: learn mode takes the message, channel and number from the cue it receives, and keeps
    // the row's command.
    void aLearnedRowTakesTheMessageChannelAndNumber_data()
    {
        QTest::addColumn<int>("kind");
        QTest::addColumn<int>("source");
        QTest::newRow("note on") << int(MidiMessage::Kind::NoteOn) << int(Source::NoteOn);
        QTest::newRow("program change") << int(MidiMessage::Kind::ProgramChange) << int(Source::ProgramChange);
        QTest::newRow("control change") << int(MidiMessage::Kind::ControlChange) << int(Source::ControlChange);
    }

    void aLearnedRowTakesTheMessageChannelAndNumber()
    {
        QFETCH(int, kind);
        QFETCH(int, source);
        const Mapping before = midiRow(Source::NoteOn, 0, 60, "black");
        const std::optional<Mapping> row = learned(before, message(MidiMessage::Kind(kind), 12, 33, 0));
        QVERIFY(row);
        QCOMPARE(row->source, Source(source));
        QCOMPARE(row->channel, 12);
        QCOMPARE(row->number, 33);
        QCOMPARE(row->command, "black");
    }

    // A button release and a fader send these messages. No row can match them, so learn mode
    // waits for the next message.
    void aMessageNoRowAnswersIsntLearned_data()
    {
        QTest::addColumn<int>("kind");
        QTest::newRow("note off") << int(MidiMessage::Kind::NoteOff);
        QTest::newRow("pitch bend") << int(MidiMessage::Kind::PitchBend);
        QTest::newRow("channel pressure") << int(MidiMessage::Kind::ChannelPressure);
        QTest::newRow("poly pressure") << int(MidiMessage::Kind::PolyPressure);
    }

    void aMessageNoRowAnswersIsntLearned()
    {
        QFETCH(int, kind);
        QVERIFY(!learned(midiRow(Source::NoteOn, 1, 60, "black"), message(MidiMessage::Kind(kind), 1, 61, 64)));
        QVERIFY(!canBeMapped(MidiMessage::Kind(kind)));
    }

    // The cue log (#383) calls a message of these kinds unmapped when no row has it.
    void noteOnProgramChangeAndControlChangeCanBeMapped()
    {
        QVERIFY(canBeMapped(MidiMessage::Kind::NoteOn));
        QVERIFY(canBeMapped(MidiMessage::Kind::ProgramChange));
        QVERIFY(canBeMapped(MidiMessage::Kind::ControlChange));
    }

    // Ableton and some hardware send Bank Select (CC 0, then CC 32) before a Program Change, so
    // learn mode waits for the Program Change. A row can still be set to CC 0 or 32 by hand.
    void bankSelectIsntLearned()
    {
        const Mapping row = midiRow(Source::NoteOn, 1, 60, "black");
        QVERIFY(!learned(row, message(MidiMessage::Kind::ControlChange, 1, 0, 1)));
        QVERIFY(!learned(row, message(MidiMessage::Kind::ControlChange, 1, 32, 0)));
        QVERIFY(learned(row, message(MidiMessage::Kind::ControlChange, 1, 1, 64)));
    }

    // A key row stays a key row. Learn mode fills in MIDI rows only.
    void aKeyRowIsntLearned()
    {
        QVERIFY(!learned(keyRow("C", "black"), message(MidiMessage::Kind::NoteOn, 1, 60, 100)));
    }

    // The velocity or value isn't part of what a row matches. A row that takes its number from
    // the message keeps matching every number.
    void aLearnedPassRowKeepsItsPass()
    {
        const Mapping slide = passRow(Source::NoteOn, 0, Pass::Number, "goto_slide", 1);
        const std::optional<Mapping> fromNote = learned(slide, message(MidiMessage::Kind::NoteOn, 3, 7, 90));
        QVERIFY(fromNote);
        QCOMPARE(fromNote->pass, Pass::Number);
        QCOMPARE(fromNote->countFrom, 1);
        QCOMPARE(fromNote->channel, 3);
        QVERIFY(answersAnyNumber(*fromNote));

        // A program change can't pass both the item and the slide, so it passes the item, as when
        // the operator picks Program Change for the row.
        const Mapping item = passRow(Source::NoteOn, 1, Pass::ItemAndSlide, "goto_item");
        const std::optional<Mapping> fromProgram = learned(item, message(MidiMessage::Kind::ProgramChange, 1, 4, 0));
        QVERIFY(fromProgram);
        QCOMPARE(fromProgram->source, Source::ProgramChange);
        QCOMPARE(fromProgram->pass, Pass::Number);
        QCOMPARE(mappingProblem(*fromProgram), QString());

        // A control change passes its value, so learn mode learns the controller number.
        const std::optional<Mapping> fromControl = learned(slide, message(MidiMessage::Kind::ControlChange, 2, 20, 127));
        QVERIFY(fromControl);
        QCOMPARE(fromControl->number, 20);
        QCOMPARE(fromControl->pass, Pass::Number);
    }

    // The keys Visualis had before #381, so nothing changes until the operator edits them.
    void theDefaultProfileHasTheKeysVisualisAlwaysHad()
    {
        const MappingProfile p = defaultProfile();
        QCOMPARE(p.name, "Default");
        QHash<QString, QString> keys;
        for (const Mapping &m : p.mappings) {
            QVERIFY(!m.isMidi());
            QVERIFY(mappingProblem(m).isEmpty());
            keys.insert(m.key, m.command);
        }
        const QHash<QString, QString> expected = {
            {"Right", "next_slide"}, {"Down", "next_slide"}, {"Space", "next_slide"}, {"PgDown", "next_slide"},
            {"Left", "prev_slide"}, {"Up", "prev_slide"}, {"PgUp", "prev_slide"}, {"C", "clear_text"},
            {"B", "clear_background"}, {"Esc", "clear_all"}, {".", "black"}, {"F12", "logo"}, {"L", "logo"},
        };
        QCOMPARE(keys, expected);
        QCOMPARE(p.mappings.size(), expected.size());
    }

    void profilesRoundTripThroughJson()
    {
        MappingProfile service = defaultProfile();
        service.mappings << midiRow(Source::NoteOn, 1, 60, "clear_all")
                         << midiRow(Source::ControlChange, 0, 7, "goto_group", "C")
                         << passRow(Source::NoteOn, 2, Pass::ItemAndSlide, "goto_item", 1)
                         << passRow(Source::ControlChange, 3, Pass::Number, "goto_slide", 0, 21)
                         << keyRow("G", "goto_item", 2)
                         << keyRow("H", "goto_slide", 4)
                         << keyRow("", "black")
                         << keyRow("S", "goto_song_slide", kSongSlide)
                         << midiRow(Source::NoteOn, 1, 61, "goto_song_slide", kSongSlide);
        const MappingProfile rehearsal{"r-1", "Rehearsal", {keyRow("N", "next_slide")}};
        const SavedProfiles read = profilesFromJson(profilesToJson({service, rehearsal}));
        QCOMPARE(read.profiles, (MappingProfiles{service, rehearsal}));
        QCOMPARE(read.warnings, QStringList());
        QCOMPARE(read.error, QString());
    }

    // #610. The default profile stands in, and the error keeps the caller from saving it over the stored text.
    void unreadableProfilesGiveTheDefaultAndAnError_data()
    {
        QTest::addColumn<QString>("json");
        QTest::newRow("empty") << "";
        QTest::newRow("not JSON") << "{profiles";
        QTest::newRow("an array") << "[]";
        QTest::newRow("no profile list") << R"({"profiles": 3})";
        QTest::newRow("profiles without ids") << R"({"profiles": [{"name": "A", "mappings": []}]})";
    }

    void unreadableProfilesGiveTheDefaultAndAnError()
    {
        QFETCH(QString, json);
        const SavedProfiles read = profilesFromJson(json);
        QCOMPARE(read.profiles, MappingProfiles{defaultProfile()});
        QVERIFY(!read.error.isEmpty());
    }

    // An empty list holds nothing that an edit could lose.
    void anEmptyListGivesTheDefaultWithoutAnError()
    {
        const SavedProfiles read = profilesFromJson(R"({"profiles": []})");
        QCOMPARE(read.profiles, MappingProfiles{defaultProfile()});
        QCOMPARE(read.error, QString());
        QCOMPARE(read.warnings.size(), 1);
    }

    // A bad row is skipped with a warning, and the other rows still load.
    void badRowsAreSkippedWithAWarning()
    {
        const QString json = R"({"profiles": [
            {"id": "a", "name": "A", "mappings": [
                {"key": "N", "command": "next_slide"},
                {"key": "M", "command": "launch_rockets"},
                {"midi": "pitch_bend", "number": 1, "command": "black"},
                {"midi": "note_on", "number": 300, "command": "black"},
                {"midi": "note_on", "pass": "sideways", "command": "goto_slide"},
                {"key": "N", "command": "black"},
                {"midi": "program_change", "channel": 2, "number": 4, "command": "logo"}
            ]},
            {"id": "a", "name": "Same id", "mappings": []},
            {"id": "b", "mappings": "none"},
            {"id": "c"}
        ]})";
        const SavedProfiles read = profilesFromJson(json);
        const MappingProfiles &profiles = read.profiles;
        QCOMPARE(profiles.size(), 2);
        QCOMPARE(profiles[0].mappings, (QList<Mapping>{keyRow("N", "next_slide"), midiRow(Source::ProgramChange, 2, 4, "logo")}));
        QCOMPARE(profiles[1].id, "c");
        QVERIFY(!profiles[1].name.isEmpty());
        QCOMPARE(profiles[1].mappings, QList<Mapping>());
        QCOMPARE(read.warnings.size(), 7);
        QCOMPARE(read.error, QString());

        // A row this version can't use may come from a newer one sharing the library, so it's
        // kept and written back as it was (review r1 #4). A row that only repeats an earlier
        // trigger is dropped: kept, it would start to run once the earlier row is gone (r2).
        QCOMPARE(profiles[0].keptRows.size(), 4);
        QCOMPARE(profiles[0].keptRows[0]["command"].toString(), "launch_rockets");
        const MappingProfiles again = profilesFromJson(profilesToJson(profiles)).profiles;
        QCOMPARE(again[0].mappings, profiles[0].mappings);
        QCOMPARE(again[0].keptRows, profiles[0].keptRows);

        // A profile that can't be used is written back too (#610).
        QCOMPARE(read.skipped.size(), 2);
        QCOMPARE(profilesFromJson(profilesToJson(profiles, read.skipped)).skipped, read.skipped);
    }
};

QTEST_GUILESS_MAIN(MappingProfileTest)
#include "tst_mappingprofile.moc"
