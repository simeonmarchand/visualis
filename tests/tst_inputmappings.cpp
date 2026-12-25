#include "fakemidibackend.h"
#include "input/inputmappings.h"
#include "library/songlibrary.h"
#include "live/livestate.h"
#include "midi/midicuelog.h"
#include "midi/midiinputs.h"
#include "otherprogram.h"
#include "song/slidelist.h"
#include "song/songstore.h"
#include "testsettings.h"

#include <QElapsedTimer>
#include <QQmlApplicationEngine>
#include <QSettings>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace visualis;

namespace {

QVariant roleData(const QAbstractItemModel *model, int row, const QByteArray &role)
{
    return model->data(model->index(row, 0), int(model->roleNames().key(role, -1)));
}

int rowWithKey(const InputMappings *mappings, const QString &key)
{
    for (int row = 0; row < mappings->rowCount(); ++row) {
        if (roleData(mappings, row, "key").toString() == key)
            return row;
    }
    return -1;
}

MidiMessage noteOn(int channel, int note, int velocity = 100)
{
    MidiMessage m;
    m.kind = MidiMessage::Kind::NoteOn;
    m.channel = channel;
    m.data1 = note;
    m.data2 = velocity;
    return m;
}

const MidiInputInfo kVirtual{"virtual", "Visualis", true};

} // namespace

// The mapping profiles in the app (#381). The library stores them, Settings edits them, each
// computer picks one, and MIDI cues run the commands they map to.
class InputMappingsTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        QSettings().clear();
        QVERIFY(m_dir.isValid());
        m_folder = m_dir.filePath(QString::number(++m_n));
        MidiInputs::setQmlBackendFactory([this] {
            auto backend = std::make_unique<FakeMidiBackend>(QList<MidiInputInfo>{kVirtual});
            m_backend = backend.get();
            return backend;
        });
        startApp();
    }

    void cleanup()
    {
        m_engine.reset();
        MidiInputs::setQmlBackendFactory(nullptr);
    }

    void aNewLibraryUsesTheDefaultProfile()
    {
        QCOMPARE(m_mappings->profileNames(), QStringList{"Default"});
        QCOMPARE(m_mappings->activeIndex(), 0);
        QCOMPARE(m_mappings->rowCount(), defaultProfile().mappings.size());
        const int right = rowWithKey(m_mappings, "Right");
        QVERIFY(right >= 0);
        QCOMPARE(roleData(m_mappings, right, "source").toString(), "key");
        QCOMPARE(roleData(m_mappings, right, "command").toString(), "next_slide");
        QVERIFY(m_mappings->keyRows().contains(QVariantMap({{"key", "Right"}, {"command", "next_slide"}, {"argument", {}}, {"repeats", true}})));
    }

    // A held key repeats only if its command steps (#579). This depends on the command, not on the key.
    void onlySteppingRepeatsWhileAKeyIsHeld()
    {
        const int right = rowWithKey(m_mappings, "Right");
        QStringList repeating;
        for (const QString &command : visualis::commandNames()) {
            QVariant argument;
            switch (visualis::commandArgument(command)) {
            case visualis::CommandArgument::None: break;
            case visualis::CommandArgument::SlideIndex:
            case visualis::CommandArgument::ItemIndex: argument = 1; break;
            case visualis::CommandArgument::GroupKey: argument = "C"; break;
            case visualis::CommandArgument::SongSlide:
                argument = visualis::songSlideArgument({QUuid::createUuid(), QUuid::createUuid(), 0});
                break;
            case visualis::CommandArgument::StageMessage:
            case visualis::CommandArgument::StageTimer:
            case visualis::CommandArgument::Prop:
            case visualis::CommandArgument::StageLayout:
            case visualis::CommandArgument::Macro:
                argument = QUuid::createUuid().toString(QUuid::WithoutBraces);
                break;
            case visualis::CommandArgument::Background: argument = "#112233"; break;
            }
            QVERIFY2(m_mappings->setRow(right, {{"command", command}, {"argument", argument}}),
                     qPrintable(command + ": " + m_mappings->report()));
            for (const QVariant &row : m_mappings->keyRows()) {
                const QVariantMap fields = row.toMap();
                if (fields["key"] == "Right" && fields["repeats"].toBool())
                    repeating << command;
            }
        }
        QCOMPARE(repeating, (QStringList{"next_slide", "prev_slide", "next_background", "prev_background"}));
    }

    void editsAreKeptInTheLibrary()
    {
        const int c = rowWithKey(m_mappings, "C");
        QVERIFY(m_mappings->setRow(c, {{"key", "T"}}));
        const int midi = m_mappings->addMidiRow();
        QVERIFY(midi >= 0);
        QVERIFY(m_mappings->setRow(midi, {{"channel", 3}, {"number", 64}, {"command", "black"}}));
        QVERIFY(m_mappings->report().isEmpty());

        QVERIFY(m_songs->openLibrary(m_folder));
        QCOMPARE(rowWithKey(m_mappings, "C"), -1);
        QCOMPARE(roleData(m_mappings, rowWithKey(m_mappings, "T"), "command").toString(), "clear_text");
        QCOMPARE(roleData(m_mappings, midi, "source").toString(), "note_on");
        QCOMPARE(roleData(m_mappings, midi, "channel").toInt(), 3);
        QCOMPARE(roleData(m_mappings, midi, "number").toInt(), 64);
        QCOMPARE(roleData(m_mappings, midi, "command").toString(), "black");
    }

    // Settings keeps the other rows' fields and focus when one row changes.
    void anEditChangesOnlyItsRow()
    {
        QSignalSpy changed(m_mappings, &QAbstractItemModel::dataChanged);
        QSignalSpy reset(m_mappings, &QAbstractItemModel::modelReset);
        QVERIFY(m_mappings->setRow(2, {{"command", "black"}}));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(changed[0][0].value<QModelIndex>().row(), 2);
        QCOMPARE(reset.count(), 0);
    }

    void aRowCantAnswerWhatAnotherRowAnswers()
    {
        const int c = rowWithKey(m_mappings, "C");
        QVERIFY(!m_mappings->setRow(c, {{"key", "B"}}));
        QVERIFY(m_mappings->report().contains("already"));
        QCOMPARE(roleData(m_mappings, c, "key").toString(), "C");

        const int first = m_mappings->addMidiRow();
        const int second = m_mappings->addMidiRow();
        QVERIFY(roleData(m_mappings, first, "number") != roleData(m_mappings, second, "number"));
        QVERIFY(!m_mappings->setRow(second, {{"number", roleData(m_mappings, first, "number")}}));
    }

    // Those keys already mean something in the operator window, and Qt fires neither of two
    // shortcuts on one key.
    void keysTheOperatorWindowUsesAreRefused_data()
    {
        QTest::addColumn<QString>("key");
        QTest::addColumn<bool>("allowed");
        QTest::newRow("Return goes live") << "Return" << false;
        QTest::newRow("Delete deletes") << "Del" << false;
        QTest::newRow("so does Backspace") << "Backspace" << false;
        QTest::newRow("Enter") << "Enter" << false;
        QTest::newRow("Cmd combos are the menus'") << "Ctrl+S" << false;
        QTest::newRow("Option+Up moves an item") << "Alt+Up" << false;
        QTest::newRow("Cmd+Option+K opens Key Mappings") << "Ctrl+Alt+K" << false;
        QTest::newRow("Option+K") << "Alt+K" << true;
        QTest::newRow("Shift+letter jumps to a group") << "Shift+C" << false;
        QTest::newRow("two keys in a row") << "A, B" << false;
        QTest::newRow("Option+F1") << "Alt+F1" << true;
        QTest::newRow("a digit") << "3" << true;
        QTest::newRow("Shift+Right") << "Shift+Right" << true;
    }

    void keysTheOperatorWindowUsesAreRefused()
    {
        QFETCH(QString, key);
        QFETCH(bool, allowed);
        const int row = m_mappings->addKeyRow();
        QVERIFY(row >= 0);
        QCOMPARE(m_mappings->setRow(row, {{"key", key}}), allowed);
        QCOMPARE(m_mappings->report().isEmpty(), allowed);
    }

    void aKeyPressReadsAsItsKey_data()
    {
        QTest::addColumn<int>("key");
        QTest::addColumn<int>("modifiers");
        QTest::addColumn<QString>("text");
        QTest::newRow("page down") << int(Qt::Key_PageDown) << 0 << "PgDown";
        QTest::newRow("letter") << int(Qt::Key_N) << 0 << "N";
        QTest::newRow("option") << int(Qt::Key_F1) << int(Qt::AltModifier) << "Alt+F1";
        QTest::newRow("shift and a letter") << int(Qt::Key_C) << int(Qt::ShiftModifier) << "Shift+C";
        QTest::newRow("shifted symbol") << int(Qt::Key_Exclam) << int(Qt::ShiftModifier) << "!";
        QTest::newRow("keypad digit") << int(Qt::Key_5) << int(Qt::KeypadModifier) << "5";
        QTest::newRow("shift alone") << int(Qt::Key_Shift) << int(Qt::ShiftModifier) << "";
    }

    void aKeyPressReadsAsItsKey()
    {
        QFETCH(int, key);
        QFETCH(int, modifiers);
        QFETCH(QString, text);
        QCOMPARE(InputMappings::keyText(key, modifiers), text);
    }

    // The table offers only arguments that fit, so the operator can't save a row that would
    // do nothing.
    void changingTheCommandFitsItsArgument()
    {
        const int row = m_mappings->addKeyRow();
        QVERIFY(m_mappings->setRow(row, {{"command", "goto_slide"}}));
        QCOMPARE(roleData(m_mappings, row, "argument"), QVariant(0));
        QVERIFY(m_mappings->setRow(row, {{"argument", 4}}));
        QVERIFY(m_mappings->setRow(row, {{"command", "goto_group"}}));
        QCOMPARE(roleData(m_mappings, row, "argument").toString(), "A");
        QVERIFY(m_mappings->setRow(row, {{"command", "clear_all"}}));
        QVERIFY(!roleData(m_mappings, row, "argument").isValid());

        const int midi = m_mappings->addMidiRow();
        QVERIFY(m_mappings->setRow(midi, {{"command", "goto_item"}, {"pass", "item_and_slide"}, {"countFrom", 1}}));
        QCOMPARE(roleData(m_mappings, midi, "pass").toString(), "item_and_slide");
        QVERIFY(!roleData(m_mappings, midi, "argument").isValid());
        // Only Go to Slide and Go to Item take a number from the message.
        QVERIFY(m_mappings->setRow(midi, {{"command", "black"}}));
        QCOMPARE(roleData(m_mappings, midi, "pass").toString(), "");
        QCOMPARE(roleData(m_mappings, midi, "countFrom").toInt(), 0);
    }

    void profilesCanBeAddedDuplicatedRenamedAndRemoved()
    {
        QSignalSpy profilesChanged(m_mappings, &InputMappings::profilesChanged);
        QCOMPARE(m_mappings->addProfile(), 1);
        QCOMPARE(m_mappings->activeIndex(), 1);
        QCOMPARE(m_mappings->rowCount(), defaultProfile().mappings.size());   // the default keys
        QVERIFY(m_mappings->setRow(0, {{"command", "black"}}));

        QCOMPARE(m_mappings->duplicateProfile(1), 2);
        QCOMPARE(m_mappings->profileNames(), (QStringList{"Default", "New Profile", "New Profile Copy"}));
        QCOMPARE(roleData(m_mappings, 0, "command").toString(), "black");

        QVERIFY(!m_mappings->renameProfile(2, " default "));
        QVERIFY(m_mappings->report().contains("already"));
        QVERIFY(!m_mappings->renameProfile(2, "  "));
        QVERIFY(m_mappings->renameProfile(2, " Rehearsal "));
        QCOMPARE(m_mappings->profileNames().last(), "Rehearsal");

        QVERIFY(m_mappings->removeProfile(0));
        QVERIFY(m_mappings->removeProfile(0));
        QCOMPARE(m_mappings->profileNames(), QStringList{"Rehearsal"});
        QVERIFY(!m_mappings->removeProfile(0));   // the last one stays
        QVERIFY(m_mappings->report().contains("last"));
        QVERIFY(profilesChanged.count() >= 5);

        QVERIFY(m_songs->openLibrary(m_folder));
        QCOMPARE(m_mappings->profileNames(), QStringList{"Rehearsal"});
    }

    // A rehearsal laptop sharing the library can use a different profile from the booth computer.
    void eachComputerKeepsItsOwnPick()
    {
        QVERIFY(m_mappings->addProfile() >= 0);
        QVERIFY(m_mappings->renameProfile(1, "Booth"));
        startApp();   // as after a restart
        QCOMPARE(m_mappings->profileNames(), (QStringList{"Default", "Booth"}));
        QCOMPARE(m_mappings->activeIndex(), 1);

        QSettings().clear();   // another computer
        startApp();
        QCOMPARE(m_mappings->activeIndex(), 0);
    }

    void removingTheProfileInUseFallsBackToTheFirst()
    {
        QVERIFY(m_mappings->addProfile() >= 0);
        QVERIFY(m_mappings->addProfile() >= 0);
        m_mappings->setActiveIndex(1);
        QVERIFY(m_mappings->removeProfile(1));
        QCOMPARE(m_mappings->activeIndex(), 0);
        m_mappings->setActiveIndex(1);
        QVERIFY(m_mappings->removeProfile(0));
        QCOMPARE(m_mappings->activeIndex(), 0);   // the same profile, now first
        QCOMPARE(m_mappings->profileNames(), QStringList{"New Profile 2"});
    }

    void switchingProfilesSwitchesTheKeys()
    {
        QVERIFY(m_mappings->addProfile() >= 0);
        QVERIFY(m_mappings->setRow(rowWithKey(m_mappings, "C"), {{"key", "T"}}));
        QSignalSpy keysChanged(m_mappings, &InputMappings::mappingsChanged);
        m_mappings->setActiveIndex(0);
        QCOMPARE(keysChanged.count(), 1);
        QVERIFY(rowWithKey(m_mappings, "C") >= 0);
        QCOMPARE(rowWithKey(m_mappings, "T"), -1);
    }

    void anEditTheLibraryCantTakeChangesNothingAndSaysSo()
    {
        OtherProgram other(m_folder);
        QVERIFY(other.holdWriteLock());
        QElapsedTimer t;
        t.start();
        QVERIFY(!m_mappings->setRow(0, {{"command", "black"}}));
        QCOMPARE(m_mappings->addProfile(), -1);
        QVERIFY(t.elapsed() < 1000);   // didn't wait on the lock
        QCOMPARE(m_mappings->profiles(), MappingProfiles{defaultProfile()});
        QVERIFY(m_mappings->report().contains("in use"));
        QVERIFY(other.releaseLock());
    }

    // #610: when the saved profiles are damaged, the default keys stand in, and no edit saves them over the
    // stored text.
    void damagedProfilesAreNeverSavedOver()
    {
        QVERIFY(m_songs->library()->setSetting("input_mappings", "{oops").ok());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't be read.*damaged"));
        QVERIFY(m_songs->openLibrary(m_folder));
        QCOMPARE(m_mappings->profiles(), MappingProfiles{defaultProfile()});
        QVERIFY(!m_mappings->keyRows().isEmpty());
        QVERIFY2(m_mappings->readProblem().contains("damaged"), qPrintable(m_mappings->readProblem()));

        const auto refused = [&](bool done) {
            const bool ok = !done && m_mappings->report().contains("damaged");
            m_mappings->cancelLearn();
            return ok && m_songs->library()->setting("input_mappings") == "{oops"
                && m_mappings->profiles() == MappingProfiles{defaultProfile()};
        };
        QVERIFY(refused(m_mappings->addKeyRow() >= 0));
        QVERIFY(refused(m_mappings->addMidiRow() >= 0));
        QVERIFY(refused(m_mappings->setRow(0, {{"command", "black"}})));
        QVERIFY(refused(m_mappings->removeRow(0)));
        QVERIFY(refused(m_mappings->addProfile() >= 0));
        QVERIFY(refused(m_mappings->duplicateProfile(0) >= 0));
        QVERIFY(refused(m_mappings->renameProfile(0, "Mine")));
        const auto [song, slide] = pastedSongSlide();
        QVERIFY(refused(m_mappings->setSlideHotKey(song, slide, "F6")));
    }

    // #610: a read that failed is tried again before an edit. The edit named a row of the default profile,
    // so it isn't made to the operator's own rows.
    void anEditAfterAFailedReadBringsTheProfilesBack()
    {
        const int row = m_mappings->addMidiRow();
        QVERIFY(row >= 0);
        const MappingProfiles own = m_mappings->profiles();
        const QString stored = m_songs->library()->setting("input_mappings");
        makeSettingsUnreadable();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("mapping profiles couldn't be read"));
        m_mappings->reload();
        QCOMPARE(m_mappings->profiles(), MappingProfiles{defaultProfile()});
        QVERIFY(!m_mappings->setRow(0, {{"command", "black"}}));
        QVERIFY(!m_mappings->readProblem().isEmpty());

        makeSettingsReadable();
        QVERIFY(!m_mappings->setRow(0, {{"command", "black"}}));
        QVERIFY2(m_mappings->report().contains("again"), qPrintable(m_mappings->report()));
        QCOMPARE(m_mappings->readProblem(), QString());
        QCOMPARE(m_mappings->profiles(), own);
        QCOMPARE(m_songs->library()->setting("input_mappings"), stored);

        QVERIFY(m_mappings->setRow(0, {{"command", "black"}}));
        QCOMPARE(m_mappings->report(), QString());
        QCOMPARE(m_mappings->activeProfile().mappings[row], own[0].mappings[row]);
    }

    // #610: a read that failed only because another program had the library is tried again by itself.
    void aBusyReadIsTriedAgainByItself()
    {
        QVERIFY(m_mappings->addProfile() >= 0);
        QVERIFY(m_mappings->addMidiRow() >= 0);
        const MappingProfiles own = m_mappings->profiles();
        QSqlQuery mode(m_songs->library()->database());
        QVERIFY(mode.exec("PRAGMA journal_mode = DELETE") && mode.next());
        mode.finish();
        OtherProgram other(m_folder);
        QVERIFY(other.holdExclusiveLock());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("mapping profiles couldn't be read.*in use"));
        QElapsedTimer t;
        t.start();
        m_mappings->reload();
        QCOMPARE(m_mappings->profiles(), MappingProfiles{defaultProfile()});
        QVERIFY(m_mappings->readProblem().contains("in use"));
        QVERIFY(!m_mappings->setRow(0, {{"command", "black"}}));
        QVERIFY(m_mappings->report().contains("in use"));
        QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());

        QVERIFY(other.releaseLock());
        QTRY_COMPARE(m_mappings->profiles(), own);
        QCOMPARE(m_mappings->readProblem(), QString());
        QCOMPARE(m_mappings->report(), QString());
        QCOMPARE(m_mappings->activeIndex(), 1);   // this computer's pick is kept too
    }

    // #610: the default profile's rows don't say what the operator's own rows run.
    void whatARowRunsIsUnknownWhileTheProfilesCantBeRead()
    {
        const QString asset = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QCOMPARE(m_mappings->runs("set_background", asset), QVariant(false));
        QVERIFY(m_mappings->setRow(m_mappings->addKeyRow(), {{"command", "set_background"}, {"argument", asset}}));
        QCOMPARE(m_mappings->runs("set_background", asset), QVariant(true));
        makeSettingsUnreadable();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("mapping profiles couldn't be read"));
        m_mappings->reload();
        QVERIFY(!m_mappings->runs("set_background", asset).isValid());
    }

    // #610: an edit keeps the profiles that this version can't use.
    void anEditKeepsASkippedProfile()
    {
        QVERIFY(m_songs->library()->setSetting("input_mappings", R"({"profiles": [
            {"id": "a", "name": "A", "mappings": [{"key": "N", "command": "next_slide"}]},
            {"name": "Sunday band", "mappings": [{"midi": "note_on", "number": 61, "command": "black"}]}]})").ok());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Skipped mapping profile \"Sunday band\""));
        QVERIFY(m_songs->openLibrary(m_folder));
        QVERIFY(m_mappings->setRow(0, {{"key", "M"}}));
        QVERIFY(m_songs->library()->setting("input_mappings").contains("Sunday band"));
    }

    // A MIDI message reaches the live service through the same commands as the keys.
    void aMidiCueRunsItsCommandOnTheLiveService()
    {
        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        auto *midi = m_engine->singletonInstance<MidiInputs *>("Visualis.Ui", "MidiInputs");
        midi->start();
        QVERIFY(m_songs->createFromPaste("Song", "Verse 1\nOne\n\nChorus\nTwo\n\nVerse 2\nThree\n"));
        QVERIFY(m_songs->goLive(0));
        const int row = m_mappings->addMidiRow();
        QVERIFY(m_mappings->setRow(row, {{"channel", 0}, {"number", 0}, {"command", "goto_slide"}, {"pass", "number"}}));

        m_backend->send(kVirtual.key, noteOn(5, 2));
        QTRY_COMPARE(live->slideIndex(), 2);
        m_backend->send(kVirtual.key, noteOn(5, 1));
        QTRY_COMPARE(live->slideIndex(), 1);
    }

    // A slide's hot key (#532) is a key row of the active profile, so Settings lists it, the live
    // keys include it, and the library keeps it.
    void aSlideHotKeyIsAKeyRowOfTheProfile()
    {
        const auto [songId, chorus] = pastedSongSlide();
        QCOMPARE(m_mappings->slideHotKey(songId, chorus), QString());
        const int rows = m_mappings->rowCount();
        QVERIFY(m_mappings->setSlideHotKey(songId, chorus, "1"));
        QCOMPARE(m_mappings->rowCount(), rows + 1);
        QCOMPARE(m_mappings->slideHotKey(songId, chorus), "1");
        const int row = rowWithKey(m_mappings, "1");
        QCOMPARE(roleData(m_mappings, row, "command").toString(), "goto_song_slide");
        QCOMPARE(roleData(m_mappings, row, "argument"), QVariant(QVariantList{songId, chorus}));
        QCOMPARE(roleData(m_mappings, row, "slideText").toString(), "Song: Chorus");
        QVERIFY(m_mappings->keyRows().contains(
            QVariantMap({{"key", "1"}, {"command", "goto_song_slide"}, {"argument", QVariantList{songId, chorus}}, {"repeats", false}})));

        // Another key replaces it.
        QVERIFY(m_mappings->setSlideHotKey(songId, chorus, "Alt+1"));
        QCOMPARE(m_mappings->rowCount(), rows + 1);
        QCOMPARE(m_mappings->slideHotKey(songId, chorus), "Alt+1");

        startApp();
        QCOMPARE(m_mappings->slideHotKey(songId, chorus), "Alt+1");
        QVERIFY(m_mappings->setSlideHotKey(songId, chorus, ""));
        QCOMPARE(m_mappings->rowCount(), rows);
        QCOMPARE(m_mappings->slideHotKey(songId, chorus), QString());
    }

    // The checks for every key row apply, and the refusal names the command the key already runs.
    void aSlideHotKeyCantTakeAKeyInUse()
    {
        const auto [songId, chorus] = pastedSongSlide();
        const int rows = m_mappings->rowCount();
        QVERIFY(!m_mappings->setSlideHotKey(songId, chorus, "C"));
        QVERIFY2(m_mappings->report().contains("Clear Text"), qPrintable(m_mappings->report()));
        QVERIFY(!m_mappings->setSlideHotKey(songId, chorus, "Shift+C"));   // a group's hot key
        QVERIFY(m_mappings->report().contains("group"));
        QVERIFY(!m_mappings->setSlideHotKey(songId, chorus, "Ctrl+1"));
        QVERIFY(!m_mappings->setSlideHotKey("not a song", chorus, "1"));
        QCOMPARE(m_mappings->rowCount(), rows);

        // The refusal names another slide's key by its slide.
        const QString verse = slideKey(storedSong(songId).groups[0].id, 0);
        QVERIFY(m_mappings->setSlideHotKey(songId, verse, "1"));
        QVERIFY(!m_mappings->setSlideHotKey(songId, chorus, "1"));
        QVERIFY2(m_mappings->report().contains("Song: Verse 1"), qPrintable(m_mappings->report()));
        QCOMPARE(m_mappings->slideHotKey(songId, chorus), QString());
    }

    // Settings names a slide the library no longer has, so the operator can remove its row.
    void aSlideHotKeyForADeletedSlideSaysSo()
    {
        const auto [songId, chorus] = pastedSongSlide();
        const QString gone = slideKey(storedSong(songId).groups[1].id, 4);
        QVERIFY(m_mappings->setSlideHotKey(songId, gone, "1"));
        QCOMPARE(roleData(m_mappings, rowWithKey(m_mappings, "1"), "slideText").toString(),
                 "A slide that's no longer in \"Song\"");
        QVERIFY(m_songs->removeSong(songId));
        QCOMPARE(roleData(m_mappings, rowWithKey(m_mappings, "1"), "slideText").toString(),
                 "A song that's no longer in the library");
    }

    // A key row for the slide that has no key, left by moving its row to MIDI and back, doesn't hide
    // the key that works.
    void aSlideHotKeyRowWithNoKeyDoesntHideTheKey()
    {
        const auto [songId, chorus] = pastedSongSlide();
        QVERIFY(m_mappings->setSlideHotKey(songId, chorus, "1"));
        const int first = rowWithKey(m_mappings, "1");
        QVERIFY(m_mappings->setRow(first, {{"source", "note_on"}, {"number", 5}}));
        QVERIFY(m_mappings->setSlideHotKey(songId, chorus, "2"));
        QVERIFY(m_mappings->setRow(first, {{"source", "key"}}));
        QCOMPARE(roleData(m_mappings, first, "key").toString(), QString());
        QCOMPARE(m_mappings->slideHotKey(songId, chorus), "2");

        // A new key replaces the one that works, and Remove Key removes it.
        const int rows = m_mappings->rowCount();
        QVERIFY(m_mappings->setSlideHotKey(songId, chorus, "3"));
        QCOMPARE(m_mappings->rowCount(), rows);
        QCOMPARE(rowWithKey(m_mappings, "2"), -1);
        QCOMPARE(m_mappings->slideHotKey(songId, chorus), "3");
        QVERIFY(m_mappings->setSlideHotKey(songId, chorus, ""));
        QCOMPARE(rowWithKey(m_mappings, "3"), -1);
    }

    // A slide's hot key moved to MIDI in Settings takes the slide live on its cue.
    void aSlideHotKeyCanBeAMidiCue()
    {
        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        const auto [songId, chorus] = pastedSongSlide();
        QVERIFY(m_songs->goLive(0));
        QVERIFY(m_mappings->setSlideHotKey(songId, chorus, "1"));
        const int row = rowWithKey(m_mappings, "1");
        QVERIFY(m_mappings->setRow(row, {{"source", "note_on"}, {"number", 5}}));
        QCOMPARE(roleData(m_mappings, row, "command").toString(), "goto_song_slide");
        QCOMPARE(m_mappings->slideHotKey(songId, chorus), QString());   // not a key any more
        m_mappings->handleMidi(noteOn(1, 5));
        QTRY_COMPARE(live->slideKey(), chorus);
        // The cue log names the slide.
        auto *log = m_engine->singletonInstance<MidiCueLog *>("Visualis.Ui", "MidiCueLog");
        QCOMPARE(roleData(log, 0, "result").toString(), "Go to Song Slide (Song: Chorus)");
    }

    // A cue for an item the service doesn't have changes nothing, and the log says why.
    void aCueWithNothingToDoWarns()
    {
        QVERIFY(m_songs->createFromPaste("Song", "Verse 1\nOne\n\nChorus\nTwo\n"));
        QVERIFY(m_songs->goLive(0));
        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        const int row = m_mappings->addMidiRow();
        QVERIFY(m_mappings->setRow(row, {{"number", 10}, {"command", "goto_item"}, {"argument", 40}}));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Note On 10.*: Go to Item 41 \\(goto_item 40\\) \\(nothing to do\\)$"));
        m_mappings->handleMidi(noteOn(1, 10));
        QCOMPARE(live->slideIndex(), 0);
        QTest::failOnWarning(QRegularExpression(".*"));
        m_mappings->handleMidi(noteOn(1, 11));   // no row: nothing runs, nothing is logged
    }

    // thermo #1: InputMappings used to refuse changing an item-and-slide row's command to Go to Slide.
    void changingAPassRowsCommandKeepsWhatStillFits()
    {
        const int row = m_mappings->addMidiRow();
        QVERIFY(m_mappings->setRow(row, {{"command", "goto_item"}, {"pass", "item_and_slide"}, {"countFrom", 1}}));
        QCOMPARE(roleData(m_mappings, row, "passes").toStringList(), (QStringList{"", "number", "item_and_slide"}));
        QVERIFY(roleData(m_mappings, row, "anyNumber").toBool());
        QVERIFY(m_mappings->setRow(row, {{"command", "goto_slide"}}));
        QCOMPARE(roleData(m_mappings, row, "pass").toString(), "number");
        QCOMPARE(roleData(m_mappings, row, "countFrom").toInt(), 1);
        QCOMPARE(roleData(m_mappings, row, "passes").toStringList(), (QStringList{"", "number"}));
    }

    // #382: Learn on a MIDI row, then send the cue. The next message fills in the row's message,
    // channel and number. The command stays as the operator picked it.
    void learnFillsTheRowFromTheNextMessage()
    {
        startMidi();
        const int row = m_mappings->addMidiRow();
        QVERIFY(m_mappings->setRow(row, {{"command", "black"}}));
        QSignalSpy learning(m_mappings, &InputMappings::learningChanged);
        QVERIFY(m_mappings->learn(row));
        QCOMPARE(m_mappings->learningRow(), row);

        MidiMessage program;
        program.kind = MidiMessage::Kind::ProgramChange;
        program.channel = 9;
        program.data1 = 17;
        m_backend->send(kVirtual.key, program);
        QTRY_COMPARE(m_mappings->learningRow(), -1);
        QCOMPARE(learning.count(), 2);
        QCOMPARE(roleData(m_mappings, row, "source").toString(), "program_change");
        QCOMPARE(roleData(m_mappings, row, "channel").toInt(), 9);
        QCOMPARE(roleData(m_mappings, row, "number").toInt(), 17);
        QCOMPARE(roleData(m_mappings, row, "command").toString(), "black");
        QVERIFY(m_mappings->report().isEmpty());

        QVERIFY(m_songs->openLibrary(m_folder));   // saved
        QCOMPARE(roleData(m_mappings, row, "source").toString(), "program_change");
        QCOMPARE(roleData(m_mappings, row, "number").toInt(), 17);
    }

    // The cue sent in learn mode doesn't run on the live service. The same cue sent afterwards
    // does. Learn mode doesn't overwrite the row with the Note Off that follows a Note On.
    void theLearnedCueRunsNothingUntilLearnEnds()
    {
        startMidi();
        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        QVERIFY(m_songs->createFromPaste("Song", "Verse 1\nOne\n\nChorus\nTwo\n"));
        QVERIFY(m_songs->goLive(0));
        const int row = m_mappings->addMidiRow();
        QVERIFY(m_mappings->setRow(row, {{"command", "next_slide"}}));
        QVERIFY(m_mappings->learn(row));

        MidiMessage noteOff = noteOn(2, 50, 0);
        noteOff.kind = MidiMessage::Kind::NoteOff;
        m_backend->send(kVirtual.key, noteOff);
        m_backend->send(kVirtual.key, noteOn(2, 50));
        QTRY_COMPARE(m_mappings->learningRow(), -1);
        QCOMPARE(roleData(m_mappings, row, "source").toString(), "note_on");
        QCOMPARE(roleData(m_mappings, row, "number").toInt(), 50);
        QCOMPARE(live->slideIndex(), 0);

        m_backend->send(kVirtual.key, noteOn(2, 50));
        QTRY_COMPARE(live->slideIndex(), 1);
    }

    // A message that another row matches is refused, as setRow refuses it. Moving it would take
    // the other row's mapping away without the operator seeing.
    void learningWhatAnotherRowAnswersIsRefused()
    {
        startMidi();
        const int taken = m_mappings->addMidiRow();
        QVERIFY(m_mappings->setRow(taken, {{"channel", 4}, {"number", 70}, {"command", "logo"}}));
        const int row = m_mappings->addMidiRow();
        const Mapping before = m_mappings->activeProfile().mappings[row];
        QVERIFY(m_mappings->learn(row));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Learn for row .* refused"));
        m_backend->send(kVirtual.key, noteOn(4, 70));
        QTRY_COMPARE(m_mappings->learningRow(), -1);
        QCOMPARE(m_mappings->activeProfile().mappings[row], before);
        QCOMPARE(m_mappings->activeProfile().mappings[taken].command, "logo");
        // The report and the log name the cue that came, so the operator can see what was sent.
        const QString report = m_mappings->report();
        QVERIFY2(report.contains("Note On 70") && report.contains(QStringLiteral("Row %1 already").arg(taken + 1)), qPrintable(report));
    }

    // A refused learn is a cue that did nothing, so the log says so at warning level.
    void aRefusedLearnIsLoggedAsAWarning()
    {
        const int taken = m_mappings->addMidiRow();
        QVERIFY(m_mappings->setRow(taken, {{"channel", 1}, {"number", 70}}));
        const int row = m_mappings->addMidiRow();
        QVERIFY(m_mappings->learn(row));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Learn for row %1 refused Note On 70.*Row %2 already")
                                                                  .arg(row + 1).arg(taken + 1)));
        m_mappings->handleMidi(noteOn(1, 70));
        QCOMPARE(m_mappings->learningRow(), -1);
    }

    void aLearnTheLibraryCantSaveChangesNothingAndSaysSo()
    {
        const int row = m_mappings->addMidiRow();
        const Mapping before = m_mappings->activeProfile().mappings[row];
        OtherProgram other(m_folder);
        QVERIFY(other.holdWriteLock());
        QVERIFY(m_mappings->learn(row));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Learn for row .* refused Program Change 9.*in use"));
        MidiMessage program;
        program.kind = MidiMessage::Kind::ProgramChange;
        program.data1 = 9;
        m_mappings->handleMidi(program);
        QCOMPARE(m_mappings->learningRow(), -1);
        QCOMPARE(m_mappings->activeProfile().mappings[row], before);
        QVERIFY2(m_mappings->report().contains("in use"), qPrintable(m_mappings->report()));
        QVERIFY(other.releaseLock());
    }

    // The learning row can only stop being a MIDI row through setRow, not from Settings. Learn
    // mode then ends and cues run as usual.
    void aLearningRowThatBecomesAKeyRowStopsLearning()
    {
        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        QVERIFY(m_songs->createFromPaste("Song", "Verse 1\nOne\n\nChorus\nTwo\n"));
        QVERIFY(m_songs->goLive(0));
        const int cue = m_mappings->addMidiRow();
        QVERIFY(m_mappings->setRow(cue, {{"number", 40}, {"command", "next_slide"}}));
        const int row = m_mappings->addMidiRow();
        QVERIFY(m_mappings->learn(row));
        QVERIFY(m_mappings->setRow(row, {{"source", "key"}}));
        m_mappings->handleMidi(noteOn(1, 40));
        QCOMPARE(m_mappings->learningRow(), -1);
        QCOMPARE(live->slideIndex(), 1);
    }

    // Learn mode ends when the rows it points into can change, so a cue never fills in a row
    // the operator didn't pick.
    void learnModeEndsWhenTheRowsChange()
    {
        const int first = m_mappings->addMidiRow();
        const int second = m_mappings->addMidiRow();
        QVERIFY(m_mappings->learn(first));
        QVERIFY(m_mappings->learn(second));   // moves to the other row
        QCOMPARE(m_mappings->learningRow(), second);
        m_mappings->cancelLearn();
        QCOMPARE(m_mappings->learningRow(), -1);

        QVERIFY(m_mappings->learn(second));
        QVERIFY(m_mappings->removeRow(first));
        QCOMPARE(m_mappings->learningRow(), -1);

        QVERIFY(m_mappings->learn(first));
        QVERIFY(m_mappings->addProfile() >= 0);
        QCOMPARE(m_mappings->learningRow(), -1);

        m_mappings->setActiveIndex(0);
        QVERIFY(m_mappings->learn(first));
        QVERIFY(m_songs->openLibrary(m_folder));
        QCOMPARE(m_mappings->learningRow(), -1);
        m_mappings->handleMidi(noteOn(1, 99));   // nothing to fill in, nothing to crash on
    }

    // A Learn left on in Settings can't take the first cue of the service. A learn that ends
    // before its timeout leaves no timeout report behind.
    void learnModeEndsOnItsOwnWhenNoCueComes()
    {
        startMidi();
        m_mappings->setLearnTimeout(50);
        const int row = m_mappings->addMidiRow();
        QVERIFY(m_mappings->learn(row));
        m_backend->send(kVirtual.key, noteOn(1, 30));
        QTRY_COMPARE(m_mappings->learningRow(), -1);
        QTest::qWait(100);
        QVERIFY(m_mappings->report().isEmpty());

        QVERIFY(m_mappings->learn(row));
        QTRY_COMPARE(m_mappings->learningRow(), -1);
        QVERIFY2(m_mappings->report().contains("No MIDI message"), qPrintable(m_mappings->report()));

        // When only Bank Select came, the report says Learn skips it rather than blaming the inputs.
        QVERIFY(m_mappings->learn(row));
        MidiMessage bank;
        bank.kind = MidiMessage::Kind::ControlChange;
        bank.data1 = 0;
        bank.data2 = 1;
        m_backend->send(kVirtual.key, bank);
        QTRY_COMPARE(m_mappings->learningRow(), -1);
        QVERIFY2(m_mappings->report().contains("Bank Select") && !m_mappings->report().contains("No MIDI message"),
                 qPrintable(m_mappings->report()));
    }

    // The cue log (#383) lists each message from the inputs in use with what it did. It logs
    // after the cue runs, so logging never holds up the cue.
    void eachCueIsLoggedWithWhatItDid()
    {
        startMidi();
        auto *log = m_engine->singletonInstance<MidiCueLog *>("Visualis.Ui", "MidiCueLog");
        QVERIFY(log);
        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        QVERIFY(m_songs->createFromPaste("Song", "Verse 1\nOne\n\nChorus\nTwo\n"));
        QVERIFY(m_songs->goLive(0));
        const int slide = m_mappings->addMidiRow();
        QVERIFY(m_mappings->setRow(slide, {{"channel", 1}, {"number", 20}, {"command", "goto_slide"}, {"argument", 1}}));
        const int item = m_mappings->addMidiRow();
        QVERIFY(m_mappings->setRow(item, {{"channel", 1}, {"number", 21}, {"command", "goto_item"}, {"argument", 40}}));

        int slideWhenLogged = -1;
        connect(log, &QAbstractItemModel::rowsInserted, this, [&] { slideWhenLogged = live->slideIndex(); });
        m_backend->send(kVirtual.key, noteOn(1, 20));
        QTRY_COMPARE(log->rowCount(), 1);
        QCOMPARE(slideWhenLogged, 1);
        QCOMPARE(roleData(log, 0, "input").toString(), "Visualis");
        QCOMPARE(roleData(log, 0, "message").toString(), "Note On 20 (velocity 100), channel 1");
        QCOMPARE(roleData(log, 0, "result").toString(), "Go to Slide 2");
        QCOMPARE(roleData(log, 0, "outcome").toInt(), int(MidiCueLog::Outcome::Ran));

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("nothing to do"));
        m_backend->send(kVirtual.key, noteOn(1, 21));
        QTRY_COMPARE(log->rowCount(), 2);
        QCOMPARE(roleData(log, 0, "result").toString(), "Go to Item 41 (nothing to do)");
        QCOMPARE(roleData(log, 0, "outcome").toInt(), int(MidiCueLog::Outcome::NothingToDo));

        m_backend->send(kVirtual.key, noteOn(1, 22));
        QTRY_COMPARE(log->rowCount(), 3);
        QCOMPARE(roleData(log, 0, "result").toString(), "Unmapped");
        QCOMPARE(roleData(log, 0, "outcome").toInt(), int(MidiCueLog::Outcome::NoMapping));

        // No row can map a Note Off, so the log doesn't call it unmapped.
        MidiMessage noteOff = noteOn(1, 20, 0);
        noteOff.kind = MidiMessage::Kind::NoteOff;
        m_backend->send(kVirtual.key, noteOff);
        QTRY_COMPARE(log->rowCount(), 4);
        QCOMPARE(roleData(log, 0, "message").toString(), "Note Off 20, channel 1");
        QCOMPARE(roleData(log, 0, "result").toString(), "Not a cue");
        QCOMPARE(roleData(log, 0, "outcome").toInt(), int(MidiCueLog::Outcome::NoMapping));
    }

    // A cue that learn mode took (#382) ran nothing, and the log says what learn did with it.
    void cuesTakenByLearnAreLogged()
    {
        startMidi();
        auto *log = m_engine->singletonInstance<MidiCueLog *>("Visualis.Ui", "MidiCueLog");
        const int taken = m_mappings->addMidiRow();
        QVERIFY(m_mappings->setRow(taken, {{"channel", 4}, {"number", 70}, {"command", "logo"}}));
        const int row = m_mappings->addMidiRow();
        QVERIFY(m_mappings->learn(row));

        MidiMessage bank;
        bank.kind = MidiMessage::Kind::ControlChange;
        bank.data1 = 0;
        bank.data2 = 1;
        m_backend->send(kVirtual.key, bank);
        QTRY_COMPARE(log->rowCount(), 1);
        QCOMPARE(roleData(log, 0, "result").toString(), "Learn skipped Bank Select");
        QCOMPARE(roleData(log, 0, "outcome").toInt(), int(MidiCueLog::Outcome::LearnSkipped));

        MidiMessage noteOff = noteOn(1, 30, 0);
        noteOff.kind = MidiMessage::Kind::NoteOff;
        m_backend->send(kVirtual.key, noteOff);
        QTRY_COMPARE(log->rowCount(), 2);
        QCOMPARE(roleData(log, 0, "result").toString(), "Learn skipped it");
        QCOMPARE(roleData(log, 0, "outcome").toInt(), int(MidiCueLog::Outcome::LearnSkipped));

        m_backend->send(kVirtual.key, noteOn(2, 30));
        QTRY_COMPARE(log->rowCount(), 3);
        QCOMPARE(roleData(log, 0, "result").toString(), QStringLiteral("Learned for row %1").arg(row + 1));
        QCOMPARE(roleData(log, 0, "outcome").toInt(), int(MidiCueLog::Outcome::Learn));

        QVERIFY(m_mappings->learn(row));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Learn for row .* refused"));
        m_backend->send(kVirtual.key, noteOn(4, 70));
        QTRY_COMPARE(log->rowCount(), 4);
        const QString refused = roleData(log, 0, "result").toString();
        QVERIFY2(refused.startsWith("Learn refused it") && refused.contains(QStringLiteral("Row %1 already").arg(taken + 1)),
                 qPrintable(refused));
        QCOMPARE(roleData(log, 0, "outcome").toInt(), int(MidiCueLog::Outcome::Learn));
    }

    // While MIDI is off (#384) a mapped cue runs nothing. The cue log says MIDI was off and names
    // the command that didn't run. After MIDI is turned on, the next cue runs.
    void aCueWhileMidiIsOffRunsNothing()
    {
        startMidi();
        auto *log = m_engine->singletonInstance<MidiCueLog *>("Visualis.Ui", "MidiCueLog");
        auto *live = m_engine->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
        QVERIFY(m_songs->createFromPaste("Song", "Verse 1\nOne\n\nChorus\nTwo\n"));
        QVERIFY(m_songs->goLive(0));
        const int row = m_mappings->addMidiRow();
        QVERIFY(m_mappings->setRow(row, {{"channel", 1}, {"number", 20}, {"command", "next_slide"}}));

        QSignalSpy changed(m_mappings, &InputMappings::midiEnabledChanged);
        m_mappings->setMidiEnabled(false);
        m_mappings->setMidiEnabled(false);
        QCOMPARE(changed.count(), 1);
        m_backend->send(kVirtual.key, noteOn(1, 20));
        QTRY_COMPARE(log->rowCount(), 1);
        QCOMPARE(live->slideIndex(), 0);
        QCOMPARE(roleData(log, 0, "result").toString(), "MIDI off, so Next Slide didn't run");
        QCOMPARE(roleData(log, 0, "outcome").toInt(), int(MidiCueLog::Outcome::MidiOff));

        // An unmapped message runs nothing whether MIDI is on or off, so its log entry matches the one with MIDI on.
        m_backend->send(kVirtual.key, noteOn(1, 22));
        QTRY_COMPARE(log->rowCount(), 2);
        QCOMPARE(roleData(log, 0, "result").toString(), "Unmapped");

        m_mappings->setMidiEnabled(true);
        m_backend->send(kVirtual.key, noteOn(1, 20));
        QTRY_COMPARE(live->slideIndex(), 1);
        QCOMPARE(roleData(log, 0, "outcome").toInt(), int(MidiCueLog::Outcome::Ran));
    }

    // Learn runs no command, so it works while MIDI is off. The operator can set up a row
    // during a service without running the band's cues.
    void learnWorksWhileMidiIsOff()
    {
        startMidi();
        m_mappings->setMidiEnabled(false);
        const int row = m_mappings->addMidiRow();
        QVERIFY(m_mappings->learn(row));
        m_backend->send(kVirtual.key, noteOn(3, 45));
        QTRY_COMPARE(m_mappings->learningRow(), -1);
        QCOMPARE(roleData(m_mappings, row, "channel").toInt(), 3);
        QCOMPARE(roleData(m_mappings, row, "number").toInt(), 45);
    }

    // This computer saves the MIDI off setting, so MIDI is still off after a restart.
    // The app log says MIDI started off, so a missed cue can be traced to it.
    void midiOffLastsThroughARestart()
    {
        QVERIFY(m_mappings->midiEnabled());
        m_mappings->setMidiEnabled(false);
        QTest::ignoreMessage(QtInfoMsg, "MIDI starts off, as it was left at the last quit");
        startApp();
        QVERIFY(!m_mappings->midiEnabled());
        m_mappings->setMidiEnabled(true);
        startApp();
        QVERIFY(m_mappings->midiEnabled());
    }

    // A saved value that isn't a yes or no leaves MIDI on, as it is before any choice.
    void anUnreadableMidiSettingLeavesMidiOn()
    {
        QSettings().setValue("midi/enabled", "oops");
        startApp();
        QVERIFY(m_mappings->midiEnabled());
    }

    void learnIsOnlyForMidiRows()
    {
        QVERIFY(!m_mappings->learn(rowWithKey(m_mappings, "Right")));
        QVERIFY(m_mappings->report().contains("key"));
        QVERIFY(!m_mappings->learn(m_mappings->rowCount()));
        QCOMPARE(m_mappings->learningRow(), -1);
    }

    // A library edited by hand or by another version can't take Return away from the operator,
    // or leave two shortcuts on one key so that neither fires.
    void storedKeysThatWouldBreakTheOperatorKeysAreSkipped()
    {
        const QString json = R"({"profiles": [{"id": "a", "name": "A", "mappings": [
            {"key": "PgDown", "command": "next_slide"},
            {"key": "pgdown", "command": "black"},
            {"key": "Return", "command": "clear_all"},
            {"key": "Ctrl+B", "command": "black"},
            {"key": "N", "command": "next_slide"}
        ]}]})";
        QVERIFY(m_songs->library()->setSetting("input_mappings", json).ok());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("pgdown.*same key"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Return.*live"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("Ctrl\\+B.*Cmd"));
        QVERIFY(m_songs->openLibrary(m_folder));
        QCOMPARE(m_mappings->keyRows(), (QVariantList{
                     QVariantMap{{"key", "PgDown"}, {"command", "next_slide"}, {"argument", {}}, {"repeats", true}},
                     QVariantMap{{"key", "N"}, {"command", "next_slide"}, {"argument", {}}, {"repeats", true}},
                 }));
        // They're kept, not deleted for every computer on the next edit (review r1 #4).
        QVERIFY(m_mappings->setRow(0, {{"command", "black"}}));
        const QString stored = m_songs->library()->setting("input_mappings");
        QVERIFY(stored.contains("Return") && stored.contains("Ctrl+B"));
        QCOMPARE(m_mappings->rowCount(), 2);

        // A repeated key is dropped, not kept: once PgDown's row is gone, the operator's clicker
        // mustn't start going to black after a reopen (review r2).
        QVERIFY(!stored.contains("pgdown"));
        QVERIFY(m_mappings->removeRow(0));
        QVERIFY(m_songs->openLibrary(m_folder));
        for (const QVariant &row : m_mappings->keyRows())
            QVERIFY(row.toMap()["key"].toString().compare("pgdown", Qt::CaseInsensitive) != 0);
    }

private:
    // A pasted song "Song" with Verse 1 and a Chorus, giving its id and the key of the Chorus's
    // first slide.
    std::pair<QString, QString> pastedSongSlide()
    {
        if (!m_songs->createFromPaste("Song", "Verse 1\nOne\n\nChorus\nTwo\n"))
            return {};
        const QString id = m_songs->songs().value(0).toMap().value("id").toString();
        return {id, slideKey(storedSong(id).groups.value(1).id, 0)};
    }

    Song storedSong(const QString &id) const
    {
        return SongStore(*m_songs->library()).load(QUuid::fromString(id)).value_or(Song{});
    }

    // A failed read that isn't a lock.
    void makeSettingsUnreadable()
    {
        QVERIFY(QSqlQuery(m_songs->library()->database()).exec("ALTER TABLE setting RENAME TO unreadable"));
    }
    void makeSettingsReadable()
    {
        QVERIFY(QSqlQuery(m_songs->library()->database()).exec("ALTER TABLE unreadable RENAME TO setting"));
    }

    void startMidi()
    {
        m_engine->singletonInstance<MidiInputs *>("Visualis.Ui", "MidiInputs")->start();
    }

    // A fresh engine on the same library and computer settings, as after a restart.
    void startApp()
    {
        m_engine.reset();
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_songs = m_engine->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
        QVERIFY(m_songs->openLibrary(m_folder));
        m_mappings = m_engine->singletonInstance<InputMappings *>("Visualis.Ui", "InputMappings");
        QVERIFY(m_mappings);
    }

    QTemporaryDir m_dir;
    int m_n = 0;
    QString m_folder;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    SongLibrary *m_songs = nullptr;
    InputMappings *m_mappings = nullptr;
    FakeMidiBackend *m_backend = nullptr;
};

QTEST_MAIN(InputMappingsTest)
#include "tst_inputmappings.moc"
