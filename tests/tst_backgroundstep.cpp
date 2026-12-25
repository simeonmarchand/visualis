#include "backgroundsequencefixture.h"

#include "live/commands.h"

#include <QSignalSpy>
#include <QtTest>

using namespace visualis;

// Tests next_background and prev_background (#423), which step the background through its media playlist.
// tst_backgroundsequence tests how the background moves by itself.
class BackgroundStepTest : public BackgroundSequenceFixture
{
    Q_OBJECT

private slots:
    void init() { initFixture(); }
    void cleanup() { cleanupFixture(); }

    void aStepPicksTheFileBesideInThePlaylist()
    {
        const QUuid a = still("a", 0), b = still("b", 0), c = video("c", MediaAsset::AtEnd::Loop);
        const QUuid list = playlist({a, b, c});
        pick(a, list);
        QVERIFY(m_sequence->canStep());
        for (const QUuid &file : {b, c, a}) {   // wraps
            QVERIFY(next());
            QCOMPARE(wanted(), file);
            QCOMPARE(m_live->background().playlist, list);
            ready(m_files[file].path);
            QVERIFY(m_sequence->canStep());
        }
        for (const QUuid &file : {c, b, a}) {
            QVERIFY(previous());
            QCOMPARE(wanted(), file);
            ready(m_files[file].path);
        }
        QVERIFY(m_sequence->alert().isEmpty());
        QVERIFY(!m_sequence->active());   // none of these goes on by itself
    }

    void aStepNeedsAPlaylistWithAnotherFile_data()
    {
        QTest::addColumn<QString>("live");
        QTest::newRow("no background") << "";
        QTest::newRow("picked in All Media") << "all media";
        QTest::newRow("a slide's own background") << "slide";
        QTest::newRow("a color") << "color";
        QTest::newRow("the only file") << "only";
        QTest::newRow("taken out of the playlist") << "taken out";
        QTest::newRow("the playlist was deleted") << "deleted";
    }
    void aStepNeedsAPlaylistWithAnotherFile()
    {
        QFETCH(QString, live);
        const QUuid a = still("a", 0), b = still("b", 0);
        const QUuid list = playlist({a, b});
        if (!live.isEmpty())
            pick(a, live == "all media" ? QUuid() : list);
        if (live == "slide")
            QVERIFY(m_live->setBackground(BackgroundRef::media(a), kCut) && m_live->setBackground(BackgroundRef::media(b), kCut));
        if (live == "color")
            QVERIFY(m_live->pickBackground("#102030"));
        if (live == "only")
            editPlaylist(list, {a});
        if (live == "taken out")
            editPlaylist(list, {b});
        if (live == "deleted")
            editPlaylist(list, {});
        QVERIFY(!m_sequence->canStep());
        const BackgroundLayer before = m_live->background();
        QSignalSpy changed(m_live.get(), &LiveState::changed);
        QVERIFY(!next());
        QVERIFY(!previous());
        QCOMPARE(changed.count(), 0);
        QCOMPARE(m_live->background(), before);
    }

    // When no other file can be shown, the banner says why nothing happened.
    void whenTheOthersAreMissingAStepNamesOne()
    {
        const QUuid a = still("a", 0), b = still("b", 0);
        pick(a, playlist({a, b}));
        m_missing << b;
        const BackgroundLayer before = m_live->background();
        QSignalSpy changed(m_live.get(), &LiveState::changed);
        QVERIFY(!next());
        QCOMPARE(changed.count(), 0);
        QCOMPARE(m_live->background(), before);
        QVERIFY2(m_sequence->alert().contains("\"b\" is missing"), qPrintable(m_sequence->alert()));
    }

    // The rail's buttons, the Live menu and its keys depend on canStep, but a mapped key always runs the
    // command. So canStep must be right before the first file is on screen and while a file loads.
    void canStepIsRightBeforeAFileIsOnScreen()
    {
        const QUuid a = still("a", 0), b = still("b", 0), alone = still("alone", 0);
        const QUuid list = playlist({a, b});
        QVERIFY(m_live->pickBackground(a.toString(), list.toString()));
        QVERIFY(m_sequence->canStep());
        QVERIFY(next());
        QCOMPARE(wanted(), b);
        QVERIFY(m_sequence->canStep());

        QVERIFY(m_live->pickBackground(alone.toString(), playlist({alone}).toString()));
        QVERIFY(!m_sequence->canStep());
        QVERIFY(!next());

        QVERIFY(m_live->pickBackground(a.toString(), list.toString()));
        QVERIFY(m_sequence->canStep());
        editPlaylist(list, {a});   // while it loads
        QVERIFY(!m_sequence->canStep());
        QVERIFY(!next());

        // A missing file comes back, and the library doesn't report it.
        const QUuid other = playlist({a, b});
        m_missing << b;
        pick(a, other);
        m_missing.clear();
        QVERIFY(m_sequence->canStep());
        QVERIFY(next());
    }

    // A step does what a click does. It shows a cleared background, ends a pause and restarts the sound
    // rule. Black stays up.
    void aStepActsLikeAPick()
    {
        const QUuid a = video("a", MediaAsset::AtEnd::Loop), b = still("b", 0);
        pick(a, playlist({a, b}));
        QVERIFY(m_live->toggleBackgroundMuted());
        QVERIFY(m_live->toggleBackgroundPaused());
        m_live->clearBackground();
        QVERIFY(m_live->goToBlack());
        QVERIFY(m_sequence->canStep());   // also while it's cleared
        const Transition fade{TransitionKind::Fade, 700};
        m_live->setOperatorTransition(LiveState::Layer::Background, fade);

        QVERIFY(next());
        const BackgroundLayer layer = m_live->background();
        QCOMPARE(layer.background.mediaAsset(), b);
        QVERIFY(!layer.cleared);
        QVERIFY(!layer.paused);
        QVERIFY(!layer.muted);
        QCOMPARE(layer.transition, fade);
        QCOMPARE(m_live->cover(), LiveState::Cover::Black);
    }

    void aStepStartsTheRunOverFromItsFile()
    {
        const QUuid a = still("a", 5'000), b = still("b", 8'000), c = still("c", 5'000);
        pick(a, playlist({a, b, c}));
        pass(4'000);
        QVERIFY(next());
        ready("b");
        QCOMPARE(m_sequence->timeText(), QStringLiteral("0:08"));
        QCOMPARE(m_sequence->nextTitle(), QStringLiteral("c"));
        pass(7'999);
        QCOMPARE(wanted(), b);
        pass(1);
        QCOMPARE(wanted(), c);
    }

    // Two quick presses move two files, even though the first file never showed.
    void quickStepsAddUp()
    {
        const QUuid a = still("a", 0), b = still("b", 0), c = still("c", 0), d = still("d", 0);
        pick(a, playlist({a, b, c, d}));
        QVERIFY(next());
        QVERIFY(m_sequence->canStep());   // the buttons stay while a file loads
        QVERIFY(!m_sequence->active());
        QVERIFY(next());
        QCOMPARE(wanted(), c);
        QVERIFY(previous());
        QVERIFY(previous());
        QCOMPARE(wanted(), a);   // back to the one still on screen
        QCOMPARE(m_player->showing().mediaAsset(), a);
        QVERIFY(previous());
        ready("d");
        QCOMPARE(m_player->showing().mediaAsset(), d);
    }

    // In a macro (#428), the player and the run get the signal for both steps only at the end.
    void twoStepsInAMacroAddUp()
    {
        const QUuid a = still("a", 0), b = still("b", 0), c = still("c", 0), d = still("d", 0);
        pick(a, playlist({a, b, c, d}));
        const Macro macro{.id = QUuid::createUuid(), .name = "Two On", .steps = {{"next_background"}, {"next_background"}}};
        m_live->setMacros({macro});
        QVERIFY(runCommand(*m_live, "run_macro", macro.id.toString()));
        QCOMPARE(wanted(), c);
        QCOMPARE(m_player->showing().mediaAsset(), a);
        fail("c");
        m_sequence->advanceIfDue();
        QCOMPARE(wanted(), d);   // the run still knows which way the steps went
        ready("d");
        QCOMPARE(m_player->showing().mediaAsset(), d);
    }

    // The run gets the signal for the new background only at the end of the macro, but the step counts from it.
    void aStepAfterABackgroundFromNoPlaylistDoesNothing()
    {
        const QUuid a = still("a", 0), b = still("b", 0);
        pick(a, playlist({a, b}));
        const QList<StepRun> ran = runMacro(*m_live, Macro{.id = QUuid::createUuid(), .name = "Blue",
                                                           .steps = {{"set_background", "#112233"}, {"next_background"}}});
        QVERIFY(ran[0].did);
        QVERIFY(!ran[1].did);
        QCOMPARE(m_live->background().background, BackgroundRef::solid("#112233"));
    }

    // What a macro cleared stays cleared when its new background won't load, as when the commands run one by one.
    void aFailedBackgroundLeavesWhatTheMacroCleared_data()
    {
        QTest::addColumn<QString>("loading");   // the file still loading when the steps run, or ""
        QTest::addColumn<QStringList>("steps");
        QTest::newRow("clear, then set") << QString("") << QStringList{"clear_all", "set_background"};
        QTest::newRow("set, then clear") << QString("") << QStringList{"set_background", "clear_background"};
        QTest::newRow("next, then clear") << QString("") << QStringList{"next_background", "clear_background"};
        QTest::newRow("clear, then set, during a load") << QString("b") << QStringList{"clear_all", "set_background"};
        QTest::newRow("set, then clear, during a load") << QString("b") << QStringList{"set_background", "clear_background"};
        QTest::newRow("clear, then set the one loading") << QString("c") << QStringList{"clear_all", "set_background"};
    }

    void aFailedBackgroundLeavesWhatTheMacroCleared()
    {
        QFETCH(QString, loading);
        QFETCH(QStringList, steps);
        for (const bool asMacro : {false, true}) {
            if (loading == "c" && !asMacro)
                continue;   // one by one, the second pick of a loading file shows the old one again (#605)
            cleanupFixture();
            initFixture();
            const QUuid a = still("a", 0), b = still("b", 0), c = still("c", 0);
            pick(a, playlist({a, c}));
            if (!loading.isEmpty())
                QVERIFY(m_live->pickBackground((loading == "b" ? b : c).toString()));
            Macro macro{.id = QUuid::createUuid(), .name = "Start"};
            for (const QString &command : steps)
                macro.steps << MacroStep{command, command == "set_background" ? c.toString(QUuid::WithoutBraces) : QVariant()};
            if (asMacro) {
                runMacro(*m_live, macro);
            } else {
                for (const MacroStep &step : macro.steps)
                    runCommand(*m_live, step.command, step.argument);
            }
            QCOMPARE(wanted(), c);
            fail("c");
            QCOMPARE(wanted(), a);
            QVERIFY2(m_live->backgroundCleared(), asMacro ? "macro" : "one by one");
        }
    }

    // A step taken while the run's next file loads counts from that file.
    void aStepWhileTheRunLoadsGoesOneFurther()
    {
        const QUuid a = still("a", 5'000), b = still("b", 5'000), c = still("c", 5'000);
        pick(a, playlist({a, b, c}));
        pass(5'000);
        QCOMPARE(wanted(), b);
        QVERIFY(next());
        QCOMPARE(wanted(), c);
    }

    void aStepSkipsAMissingFileAndNamesIt()
    {
        const QUuid a = still("a", 0), b = still("b", 0), c = still("c", 0);
        pick(a, playlist({a, b, c}));
        m_missing << b;
        QVERIFY(next());
        QCOMPARE(wanted(), c);
        QVERIFY2(m_sequence->alert().contains("\"b\" is missing"), qPrintable(m_sequence->alert()));
        ready("c");
        QVERIFY(!m_sequence->alert().isEmpty());
        QVERIFY(previous());
        QCOMPARE(wanted(), a);
    }

    // A step skips a file that fails to load and continues in the direction of the press.
    void aStepGoesPastAFileThatWontLoad_data()
    {
        QTest::addColumn<bool>("back");
        QTest::addColumn<bool>("cleared");
        QTest::newRow("next") << false << false;
        QTest::newRow("previous") << true << false;
        QTest::newRow("next, from a cleared background") << false << true;
    }
    void aStepGoesPastAFileThatWontLoad()
    {
        QFETCH(bool, back);
        QFETCH(bool, cleared);
        const QUuid a = still("a", 0), b = still("b", 0), c = still("c", 0), d = still("d", 0);
        const QUuid list = back ? playlist({d, c, b, a}) : playlist({a, b, c, d});
        pick(a, list);
        if (cleared)
            m_live->clearBackground();
        const auto press = [&] { return back ? previous() : next(); };
        QVERIFY(press());
        QVERIFY(press());
        fail("c");
        m_sequence->advanceIfDue();
        QCOMPARE(wanted(), d);   // on from c, not from a
        QCOMPARE(m_live->background().playlist, list);
        QVERIFY(!m_live->backgroundCleared());
        ready("d");
        QVERIFY2(m_sequence->alert().contains("\"c\" was skipped"), qPrintable(m_sequence->alert()));
        QVERIFY(back ? next() : previous());   // a new press tries it again
        QCOMPARE(wanted(), c);
    }

    void whenNoOtherFileLoadsAStepChangesNothing_data()
    {
        QTest::addColumn<bool>("cleared");
        QTest::newRow("showing") << false;
        QTest::newRow("cleared") << true;
    }
    void whenNoOtherFileLoadsAStepChangesNothing()
    {
        QFETCH(bool, cleared);
        const QUuid a = still("a", 5'000), b = still("b", 5'000), c = still("c", 5'000);
        const QUuid list = playlist({a, b, c});
        pick(a, list);
        if (cleared)
            m_live->clearBackground();
        const int before = totalLoads();
        QVERIFY(next());
        fail("b");
        m_sequence->advanceIfDue();
        fail("c");
        for (int i = 0; i < 3; ++i)
            pass(60'000);
        QCOMPARE(totalLoads(), before + 2);   // each is tried once
        QCOMPARE(wanted(), a);
        QCOMPARE(m_live->background().playlist, list);
        QCOMPARE(m_live->backgroundCleared(), cleared);
        QVERIFY(m_sequence->alert().contains("\"c\" was skipped"));
        QVERIFY(m_sequence->canStep());   // a press tries again
    }

    // If the operator acts while a step's file loads or just after it fails, the operator's action stands
    // and the step ends.
    void theOperatorEndsAStepThatFails_data()
    {
        QTest::addColumn<QString>("action");
        QTest::addColumn<bool>("afterTheFailure");
        QTest::newRow("a click on the same file while it loads") << "same file" << false;
        for (const char *action : {"clear", "pause", "pick"}) {
            QTest::addRow("%s while it loads", action) << action << false;
            QTest::addRow("%s just after it failed", action) << action << true;
        }
    }
    void theOperatorEndsAStepThatFails()
    {
        QFETCH(QString, action);
        QFETCH(bool, afterTheFailure);
        const QUuid a = video("a", MediaAsset::AtEnd::Loop), b = still("b", 0), c = still("c", 0), other = still("other", 0);
        const QUuid list = playlist({a, b, c});
        pick(a, list);
        const auto act = [&] {
            if (action == "clear")
                m_live->clearBackground();
            else if (action == "pause")
                m_live->toggleBackgroundPaused();
            else if (action == "same file")
                m_live->pickBackground(b.toString(), list.toString());
            else
                m_live->pickBackground(other.toString());
        };
        QVERIFY(next());
        if (!afterTheFailure)
            act();
        if (action != "pick" || afterTheFailure)
            fail("b");
        if (afterTheFailure)
            act();
        m_sequence->advanceIfDue();
        QCOMPARE(wanted(), action == "pick" ? other : a);
        QCOMPARE(m_live->backgroundCleared(), action == "clear");
        QCOMPARE(m_live->backgroundPaused(), action == "pause");
    }

    // A step checks the file, then LiveState checks it, then the player does. The file can go missing
    // between those checks, so LiveState or the player can refuse it during the pick.
    void aFileThatVanishesDuringTheStepIsSkipped_data()
    {
        QTest::addColumn<int>("checks");
        QTest::newRow("LiveState refuses it") << 1;
        QTest::newRow("the player refuses it") << 2;
    }
    void aFileThatVanishesDuringTheStepIsSkipped()
    {
        QFETCH(int, checks);
        const QUuid a = still("a", 0), b = still("b", 0), c = still("c", 0);
        const QUuid list = playlist({a, b, c});
        pick(a, list);
        m_vanishAfter[b] = checks;
        QVERIFY(next());
        QVERIFY(m_missing.contains(b));
        QCOMPARE(wanted(), a);
        m_sequence->advanceIfDue();
        QCOMPARE(wanted(), c);
        ready("c");
        QVERIFY2(m_sequence->alert().contains("\"b\" was skipped"), qPrintable(m_sequence->alert()));

        // The step is over. When the operator picks that file and it fails, no step continues from it.
        m_missing.clear();
        QVERIFY(m_live->pickBackground(b.toString(), list.toString()));
        fail("b");
        m_sequence->advanceIfDue();
        QCOMPARE(wanted(), c);
        QVERIFY(m_sequence->alert().isEmpty());
    }

    // The banner stays up while a step skips a file that fails to load.
    void theAlertStaysWhileAStepGoesOn()
    {
        const QUuid a = still("a", 0), b = still("b", 0), c = still("c", 0);
        pick(a, playlist({a, b, c}));
        QVERIFY(next());
        fail("b");
        QVERIFY(!m_sequence->alert().isEmpty());
        int blanks = 0;
        connect(m_sequence.get(), &BackgroundSequence::changed, this, [&] { blanks += m_sequence->alert().isEmpty(); });
        m_sequence->advanceIfDue();
        QCOMPARE(wanted(), c);
        ready("c");
        QCOMPARE(blanks, 0);
        QVERIFY(!m_sequence->alert().isEmpty());
    }

    // The timer also moves past a failed file, without a direct call from the test.
    void aFailedStepGoesOnByItself()
    {
        const QUuid a = still("a", 0), b = still("b", 0), c = still("c", 0);
        pick(a, playlist({a, b, c}));
        QVERIFY(next());
        fail("b");
        QTRY_COMPARE(wanted(), c);
    }

private:
    bool next() { return runCommand(*m_live, "next_background"); }
    bool previous() { return runCommand(*m_live, "prev_background"); }
};

QTEST_MAIN(BackgroundStepTest)
#include "tst_backgroundstep.moc"
