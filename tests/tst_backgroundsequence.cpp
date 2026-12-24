#include "backgroundsequencefixture.h"

#include <QSignalSpy>
#include <QTemporaryFile>
#include <QtTest>

using namespace visualis;

// Tests that the background moves through its media playlist by itself (#574). The tests of the timers
// and of a dip wait about a second. tst_backgroundstep tests the operator's own steps.
class BackgroundSequenceTest : public BackgroundSequenceFixture
{
    Q_OBJECT

private slots:
    void init() { initFixture(); }
    void cleanup() { cleanupFixture(); }

    void aStillGoesOnWhenItsTimeIsUp()
    {
        const QUuid a = still("a", 10'000), b = still("b", 5'000);
        const QUuid list = playlist({a, b});
        pick(a, list);
        pass(9'999);
        QCOMPARE(wanted(), a);
        pass(1);
        QCOMPARE(wanted(), b);
        QCOMPARE(m_live->background().playlist, list);
        ready("b");
        pass(5'000);
        QCOMPARE(wanted(), a);   // the last goes on to the first
    }

    // The timer calls advanceIfDue(). It restarts if it fires early, for example after the Mac sleeps.
    void theTimerGoesOn()
    {
        const QUuid a = still("a", 1'000), b = still("b", 0);
        pick(a, playlist({a, b}));
        QTest::qWait(1'100);   // the awake clock stood still
        QCOMPARE(wanted(), a);
        m_now += 1'000;
        QTRY_COMPARE(wanted(), b);
    }

    void aStillWithoutALengthStays()
    {
        const QUuid a = still("a", 0), b = still("b", 5'000);
        pick(a, playlist({a, b}));
        QVERIFY(!m_sequence->active());
        pass(3'600'000);
        QCOMPARE(wanted(), a);
    }

    void nothingGoesOnWithoutAPlaylist()
    {
        const QUuid a = still("a", 5'000), b = still("b", 5'000), v = video("v", MediaAsset::AtEnd::Next);
        playlist({a, b, v});
        pick(a, {});
        QVERIFY(!m_sequence->active());
        pass(60'000);
        QCOMPARE(wanted(), a);

        pick(v, {});
        end("v");
        QCOMPARE(wanted(), v);
        QVERIFY(m_live->background().paused);   // on its last frame
        QVERIFY(!m_sequence->active());
    }

    void aVideoGoesOnAtItsEnd_data()
    {
        QTest::addColumn<MediaAsset::AtEnd>("atEnd");
        QTest::addColumn<bool>("goesOn");
        QTest::newRow("loop") << MediaAsset::AtEnd::Loop << false;
        QTest::newRow("hold") << MediaAsset::AtEnd::Hold << false;
        QTest::newRow("next") << MediaAsset::AtEnd::Next << true;
    }
    void aVideoGoesOnAtItsEnd()
    {
        QFETCH(MediaAsset::AtEnd, atEnd);
        QFETCH(bool, goesOn);
        const QUuid v = video("v", atEnd), a = still("a", 5'000);
        pick(v, playlist({v, a}));
        QCOMPARE(m_sequence->active(), goesOn);
        QCOMPARE(source("v")->playOnce, atEnd != MediaAsset::AtEnd::Loop);
        pass(3'600'000);
        QCOMPARE(wanted(), v);   // a video's own end decides, not the clock
        if (atEnd != MediaAsset::AtEnd::Loop)
            end("v");
        QCOMPARE(wanted(), goesOn ? a : v);
        QVERIFY(!goesOn || !m_live->background().paused);
    }

    void theOrderIsReadWhenItGoesOn()
    {
        const QUuid a = still("a", 10'000), b = still("b", 10'000), c = still("c", 10'000);
        const QUuid list = playlist({a, b, c});
        pick(a, list);
        QCOMPARE(m_sequence->nextTitle(), QStringLiteral("b"));
        pass(4'000);
        editPlaylist(list, {a, c, b});
        QCOMPARE(m_sequence->nextTitle(), QStringLiteral("c"));
        QCOMPARE(m_sequence->timeText(), QStringLiteral("0:06"));   // an edit doesn't restart the time
        pass(6'000);
        QCOMPARE(wanted(), c);
    }

    void theFileStaysWhenThereIsNowhereToGo_data()
    {
        QTest::addColumn<bool>("isVideo");
        QTest::addColumn<bool>("listed");
        QTest::newRow("still, the only file") << false << true;
        QTest::newRow("still, taken out") << false << false;
        QTest::newRow("video, the only file") << true << true;
        QTest::newRow("video, taken out") << true << false;
    }
    void theFileStaysWhenThereIsNowhereToGo()
    {
        QFETCH(bool, isVideo);
        QFETCH(bool, listed);
        const QUuid a = isVideo ? video("a", MediaAsset::AtEnd::Next) : still("a", 5'000);
        const QUuid b = still("b", 5'000);
        const QUuid list = playlist({a, b});
        pick(a, list);
        QVERIFY(m_sequence->active());
        editPlaylist(list, listed ? QList<QUuid>{a} : QList<QUuid>{b});
        QVERIFY(!m_sequence->active());
        if (isVideo)
            end("a");
        pass(60'000);
        QCOMPARE(wanted(), a);

        // Adding a file now mustn't change the picture immediately.
        editPlaylist(list, {a, b});
        m_sequence->advanceIfDue();
        QCOMPARE(wanted(), a);
    }

    void aMissingFileIsSkippedAndNamed()
    {
        const QUuid a = still("a", 5'000), b = still("b", 5'000), c = still("c", 5'000);
        const QUuid list = playlist({a, b, c});
        m_missing << b;
        pick(a, list);
        QCOMPARE(m_sequence->nextTitle(), QStringLiteral("c"));
        QVERIFY2(m_sequence->alert().contains("\"b\" is missing"), qPrintable(m_sequence->alert()));
        pass(5'000);
        ready("c");
        QVERIFY(!m_sequence->alert().isEmpty());   // it stays while the run goes round
        pass(5'000);
        ready("a");
        m_missing.clear();
        m_sequence->refresh();   // as the media library's change does
        pass(5'000);
        ready("b");
        QVERIFY(m_sequence->alert().isEmpty());

        m_missing << c;
        m_sequence->refresh();
        QVERIFY(!m_sequence->alert().isEmpty());
        pick(a, {});   // the run is over
        QVERIFY(m_sequence->alert().isEmpty());
    }

    void aFileThatWontLoadIsSkippedAndNamed()
    {
        const QUuid a = still("a", 5'000), b = still("b", 5'000), c = still("c", 5'000);
        const QUuid list = playlist({a, b, c});
        pick(a, list);
        pass(5'000);
        fail("b");
        m_sequence->advanceIfDue();
        QCOMPARE(wanted(), c);
        ready("c");
        QVERIFY2(m_sequence->alert().contains("\"b\"") && m_sequence->alert().contains("no picture"),
                 qPrintable(m_sequence->alert()));
        // The next time through the playlist, the file is tried again.
        pass(5'000);
        ready("a");
        pass(5'000);
        QCOMPARE(wanted(), b);
        ready("b");
        QVERIFY(m_sequence->alert().isEmpty());
    }

    // The banner goes away when the operator fixes or removes the file it names.
    void aSkippedFilesAlertGoesWhenTheFileIsDealtWith_data()
    {
        QTest::addColumn<bool>("wontLoad");   // else it's missing
        QTest::addColumn<bool>("takenOut");   // else it's put back or replaced
        QTest::newRow("missing, taken out of the playlist") << false << true;
        QTest::newRow("missing, put back") << false << false;
        QTest::newRow("won't load, taken out of the playlist") << true << true;
        QTest::newRow("won't load, replaced") << true << false;
    }
    void aSkippedFilesAlertGoesWhenTheFileIsDealtWith()
    {
        QFETCH(bool, wontLoad);
        QFETCH(bool, takenOut);
        QTemporaryFile broken;
        QVERIFY(broken.open());
        const QUuid a = still("a", 5'000), b = still(broken.fileName(), 5'000), c = still("c", 5'000);
        const QUuid list = playlist({a, b, c});
        if (!wontLoad)
            m_missing << b;
        pick(a, list);
        pass(5'000);
        if (wontLoad) {
            fail(broken.fileName());
            m_sequence->advanceIfDue();
        }
        ready("c");
        QVERIFY(!m_sequence->alert().isEmpty());
        m_sequence->refresh();   // some other change
        QVERIFY(!m_sequence->alert().isEmpty());

        if (takenOut) {
            editPlaylist(list, {a, c});
        } else {
            m_missing.clear();
            QVERIFY(broken.setFileTime(QDateTime::currentDateTime().addSecs(60), QFileDevice::FileModificationTime));
            m_sequence->refresh();
        }
        QVERIFY(m_sequence->alert().isEmpty());
    }

    // A file check may wait seconds for a sleeping drive, which would delay the outputs. So the
    // countdown and slide changes check no files.
    void nothingIsCheckedWhileNothingChanges()
    {
        const QUuid a = still("a", 60'000), b = still("b", 5'000), c = still("c", 5'000);
        m_missing << b;
        pick(a, playlist({a, b, c}));
        m_checks = 0;
        m_lists = 0;
        QSignalSpy changed(m_sequence.get(), &BackgroundSequence::changed);
        m_now += 1'000;
        QTRY_COMPARE(m_sequence->timeText(), QStringLiteral("0:59"));   // the countdown's own timer
        m_now += 1'000;
        QTRY_COMPARE(m_sequence->timeText(), QStringLiteral("0:58"));
        m_live->clearText();
        for (int i = 0; i < 3; ++i)
            emit m_live->changed();   // as each slide change does
        pass(10'000);
        QVERIFY(m_live->toggleBackgroundPaused());
        QVERIFY(m_live->toggleBackgroundPaused());
        QCOMPARE(m_sequence->timeText(), QStringLiteral("0:48"));
        QCOMPARE(m_checks, 0);
        QCOMPARE(m_lists, 0);
    }

    // If a file goes missing after it was announced, the check finds that when its turn comes.
    void aFileThatWentMissingSinceIsSkipped()
    {
        const QUuid a = still("a", 5'000), b = still("b", 5'000), c = still("c", 5'000);
        pick(a, playlist({a, b, c}));
        QCOMPARE(m_sequence->nextTitle(), QStringLiteral("b"));
        m_missing << b;
        pass(5'000);
        m_sequence->advanceIfDue();
        QCOMPARE(wanted(), c);
        QVERIFY2(m_sequence->alert().contains("\"b\""), qPrintable(m_sequence->alert()));
    }

    // Picking the still on screen again gives it its full time.
    void aPickOfTheStillOnScreenStartsItsTimeOver()
    {
        const QUuid a = still("a", 5'000), b = still("b", 5'000);
        const QUuid list = playlist({a, b});
        pick(a, list);
        pass(4'000);
        pick(a, list);
        QCOMPARE(m_sequence->timeText(), QStringLiteral("0:05"));
        pass(4'999);
        QCOMPARE(wanted(), a);
        pass(1);
        QCOMPARE(wanted(), b);
    }

    // Retrying the same broken files repeatedly would keep the decoder busy for the whole service.
    void whenNoFileLoadsEachIsTriedOnce_data()
    {
        QTest::addColumn<bool>("isVideo");
        QTest::newRow("from a still") << false;
        QTest::newRow("from a video") << true;
    }
    void whenNoFileLoadsEachIsTriedOnce()
    {
        QFETCH(bool, isVideo);
        const QUuid a = isVideo ? video("a", MediaAsset::AtEnd::Next) : still("a", 5'000);
        const QUuid b = still("b", 5'000), c = still("c", 5'000);
        const QUuid list = playlist({a, b, c});
        pick(a, list);
        if (isVideo)
            end("a");
        else
            pass(5'000);
        fail("b");
        m_sequence->advanceIfDue();
        fail("c");
        const int loads = totalLoads();
        for (int i = 0; i < 5; ++i) {
            m_sequence->refresh();
            pass(60'000);
        }
        QCOMPARE(totalLoads(), loads);
        QCOMPARE(wanted(), a);
        QCOMPARE(m_player->showing().mediaAsset(), a);
        QVERIFY(!m_sequence->active());
        QVERIFY(!m_live->backgroundAlert().isEmpty());

        // A click on the file on screen starts a new run, with its full time.
        QVERIFY(m_live->pickBackground(a.toString(), list.toString()));
        m_sequence->advanceIfDue();
        QCOMPARE(wanted(), a);
        if (!isVideo) {
            QCOMPARE(m_sequence->timeText(), QStringLiteral("0:05"));
            pass(5'000);
            QCOMPARE(wanted(), b);
        }
    }

    // A still whose time ran out with nowhere to go gets its full time when a file is added.
    void aFileAddedAfterEveryOtherFailedWaitsItsTurn()
    {
        const QUuid a = still("a", 5'000), b = still("b", 5'000), d = still("d", 5'000);
        const QUuid list = playlist({a, b});
        pick(a, list);
        pass(5'000);
        fail("b");
        pass(60'000);
        QCOMPARE(wanted(), a);

        editPlaylist(list, {a, b, d});
        m_sequence->advanceIfDue();
        QCOMPARE(wanted(), a);
        QCOMPARE(m_sequence->timeText(), QStringLiteral("0:05"));
        pass(5'000);
        QCOMPARE(wanted(), d);
    }

    void whatTheOperatorPicksEndsTheRun()
    {
        const QUuid a = still("a", 5'000), b = still("b", 5'000), other = still("other", 5'000);
        const QUuid list = playlist({a, b});
        pick(a, list);
        pass(4'000);
        pick(other, {});
        pass(60'000);
        QCOMPARE(wanted(), other);

        pick(a, list);
        QVERIFY(m_live->pickBackground(""));
        pass(60'000);
        QCOMPARE(wanted(), QUuid());

        // The operator clicks the file on screen in All Media.
        pick(a, list);
        QVERIFY(m_live->pickBackground(a.toString()));
        QVERIFY(!m_sequence->active());
        pass(60'000);
        QCOMPARE(wanted(), a);
    }

    // The operator's click while the next file loads takes priority, whether that file then loads or not.
    void aPickWhileTheNextFileLoadsWins_data()
    {
        QTest::addColumn<bool>("theOldOne");
        QTest::newRow("another file") << false;
        QTest::newRow("the one still on screen") << true;
    }
    void aPickWhileTheNextFileLoadsWins()
    {
        QFETCH(bool, theOldOne);
        const QUuid a = still("a", 5'000), b = still("b", 5'000), other = still("other", 0);
        const QUuid list = playlist({a, b});
        pick(a, list);
        pass(5'000);
        QCOMPARE(wanted(), b);
        const QUuid picked = theOldOne ? a : other;
        QVERIFY(m_live->pickBackground(picked.toString(), theOldOne ? list.toString() : QString()));
        m_sequence->advanceIfDue();
        QCOMPARE(wanted(), picked);
        if (theOldOne)
            QCOMPARE(m_sequence->timeText(), QStringLiteral("0:05"));   // its full time again
        else
            ready("other");
        QCOMPARE(m_player->showing().mediaAsset(), picked);
    }

    // A pick that fails leaves the run as it was.
    void anOperatorsFailedPickKeepsTheRun()
    {
        const QUuid a = still("a", 5'000), b = still("b", 5'000), broken = still("broken", 0);
        const QUuid list = playlist({a, b});
        pick(a, list);
        QVERIFY(m_live->pickBackground(broken.toString()));
        fail("broken");
        QCOMPARE(wanted(), a);
        QVERIFY(m_sequence->active());
        pass(5'000);
        QCOMPARE(wanted(), b);
    }

    void aClearedBackgroundWaits()
    {
        const QUuid a = still("a", 5'000), b = still("b", 5'000);
        pick(a, playlist({a, b}));
        pass(3'000);
        m_live->clearBackground();
        QVERIFY(!m_sequence->active());
        pass(60'000);
        QCOMPARE(wanted(), a);
        QVERIFY(m_live->backgroundCleared());

        m_live->showBackground();
        QCOMPARE(m_sequence->timeText(), QStringLiteral("0:05"));   // its full time
        pass(4'999);
        QCOMPARE(wanted(), a);
        pass(1);
        QCOMPARE(wanted(), b);
    }

    void aVideoThatEndedWhileClearedGoesOnWhenShown()
    {
        const QUuid v = video("v", MediaAsset::AtEnd::Next), b = still("b", 5'000);
        pick(v, playlist({v, b}));
        m_live->clearBackground();
        end("v");
        m_sequence->refresh();
        m_sequence->advanceIfDue();
        QCOMPARE(wanted(), v);
        QVERIFY(m_live->backgroundCleared());

        m_live->showBackground();
        m_sequence->advanceIfDue();
        QCOMPARE(wanted(), b);
    }

    // If the operator presses Clear while the next file loads, nothing brings the background back.
    void aClearWhileTheNextFileLoadsHolds_data()
    {
        QTest::addColumn<bool>("loads");
        QTest::newRow("it loads") << true;
        QTest::newRow("it fails") << false;
    }
    void aClearWhileTheNextFileLoadsHolds()
    {
        QFETCH(bool, loads);
        const QUuid a = still("a", 5'000), b = still("b", 5'000), c = still("c", 5'000);
        pick(a, playlist({a, b, c}));
        pass(5'000);
        m_live->clearBackground();
        if (loads)
            ready("b");
        else
            fail("b");
        pass(60'000);
        QVERIFY(m_live->backgroundCleared());
        QCOMPARE(wanted(), loads ? b : a);
        m_live->showBackground();
        QCOMPARE(m_sequence->timeText(), QStringLiteral("0:05"));
    }

    void pauseStopsTheClock()
    {
        const QUuid a = still("a", 10'000), b = still("b", 5'000);
        pick(a, playlist({a, b}));
        pass(4'000);
        QVERIFY(m_live->toggleBackgroundPaused());
        pass(60'000);
        QCOMPARE(wanted(), a);
        QVERIFY(m_sequence->active());   // the rail keeps its Play button
        QCOMPARE(m_sequence->timeText(), QStringLiteral("0:06"));
        QVERIFY(m_live->toggleBackgroundPaused());
        pass(5'999);
        QCOMPARE(wanted(), a);
        pass(1);
        QCOMPARE(wanted(), b);
        QVERIFY(!m_live->background().paused);
    }

    // Pressing Pause while the next file loads stops the run on whichever file is then on screen.
    void aPauseWhileTheNextFileLoadsHolds_data()
    {
        QTest::addColumn<bool>("isVideo");
        QTest::addColumn<bool>("loads");
        QTest::newRow("after a still, it loads") << false << true;
        QTest::newRow("after a still, it fails") << false << false;
        QTest::newRow("after a video, it loads") << true << true;
        QTest::newRow("after a video, it fails") << true << false;
    }
    void aPauseWhileTheNextFileLoadsHolds()
    {
        QFETCH(bool, isVideo);
        QFETCH(bool, loads);
        const QUuid a = isVideo ? video("a", MediaAsset::AtEnd::Next) : still("a", 5'000);
        const QUuid b = still("b", 5'000), c = still("c", 5'000);
        pick(a, playlist({a, b, c}));
        if (isVideo)
            end("a");
        else
            pass(5'000);
        QCOMPARE(wanted(), b);
        QVERIFY(m_live->toggleBackgroundPaused());
        if (loads)
            ready("b");
        else
            fail("b");
        pass(60'000);
        QCOMPARE(wanted(), loads ? b : a);
        QVERIFY(m_live->background().paused);
    }

    // The end of a video can be reported just after the operator pauses it.
    void aVideoPausedJustBeforeItsEndStays()
    {
        const QUuid v = video("v", MediaAsset::AtEnd::Next), b = still("b", 5'000);
        pick(v, playlist({v, b}));
        QVERIFY(m_live->toggleBackgroundPaused());
        end("v");
        QCOMPARE(wanted(), v);
        QVERIFY(m_live->toggleBackgroundPaused());   // Play starts it over
        end("v");
        QCOMPARE(wanted(), b);
    }

    // A mute is for the video it's pressed on. The run's next video starts by its own rule, also after a
    // still and a file that fails.
    void aMuteIsForOneVideoOnly()
    {
        const QUuid a = video("a", MediaAsset::AtEnd::Next), b = still("b", 5'000), broken = still("broken", 5'000);
        const QUuid c = video("c", MediaAsset::AtEnd::Next), d = video("d", MediaAsset::AtEnd::Loop);
        pick(a, playlist({a, b, broken, c, d}));
        QVERIFY(!m_player->muted());
        QVERIFY(m_live->toggleBackgroundMuted());
        QVERIFY(m_player->muted());
        end("a");
        ready("b");
        pass(5'000);
        fail("broken");
        m_sequence->advanceIfDue();
        ready("c");
        QVERIFY(!m_player->muted());
        QVERIFY(source("c")->volume > 0);
        end("c");
        ready("d");
        QVERIFY(m_player->muted());   // it loops
    }

    void blackAndTheLogoDontStopIt()
    {
        const QUuid a = still("a", 5'000), b = still("b", 5'000);
        pick(a, playlist({a, b}));
        m_live->goToBlack();
        pass(5'000);
        QCOMPARE(wanted(), b);
        QCOMPARE(m_live->cover(), LiveState::Cover::Black);
    }

    void theTimeStartsWhenTheStillIsOnScreen()
    {
        const QUuid a = still("a", 5'000), b = still("b", 5'000), c = still("c", 5'000);
        pick(a, playlist({a, b, c}));
        pass(5'000);
        QCOMPARE(wanted(), b);
        pass(60'000);   // still loading
        QCOMPARE(wanted(), b);
        ready("b");
        QCOMPARE(m_sequence->timeText(), QStringLiteral("0:05"));
        pass(5'000);
        QCOMPARE(wanted(), c);
    }

    // The first half of a dip fades the old file out, so the new one isn't on screen yet.
    void theTimeStartsWhenADipShowsTheStill()
    {
        const QUuid a = still("a", 5'000), b = still("b", 5'000), c = still("c", 5'000);
        pick(a, playlist({a, b, c}));
        m_live->setOperatorTransition(LiveState::Layer::Background, Transition{TransitionKind::Dip, 1'000});
        pass(5'000);
        ready("b");
        QCOMPARE(m_player->showing().mediaAsset(), b);
        pass(60'000);
        QCOMPARE(wanted(), b);
        QVERIFY(m_sequence->active());
        QCOMPARE(m_sequence->timeText(), QStringLiteral("0:05"));
        QTRY_VERIFY(!m_player->changing());
        pass(5'000);
        QCOMPARE(wanted(), c);
    }

    void aNewLengthCountsTheTimeAlreadyRun()
    {
        const QUuid a = still("a", 30'000), b = still("b", 5'000);
        pick(a, playlist({a, b}));
        pass(12'000);
        m_files[a].stillMs = 20'000;
        m_sequence->refresh();
        QCOMPARE(m_sequence->timeText(), QStringLiteral("0:08"));
        m_files[a].stillMs = 10'000;
        m_sequence->refresh();
        m_sequence->advanceIfDue();
        QCOMPARE(wanted(), b);
    }

    // A still that gets a length while it is on screen isn't replaced the moment the operator sets it.
    void aFirstLengthStartsFromFull()
    {
        const QUuid a = still("a", 0), b = still("b", 5'000);
        pick(a, playlist({a, b}));
        pass(60'000);
        m_files[a].stillMs = 10'000;
        m_sequence->refresh();
        QCOMPARE(m_sequence->timeText(), QStringLiteral("0:10"));
        pass(10'000);
        QCOMPARE(wanted(), b);
    }

    // Clear and Show don't make a held last frame go on.
    void aHeldLastFrameComesBackAfterAClear()
    {
        const QUuid v = video("v", MediaAsset::AtEnd::Hold), b = still("b", 5'000);
        pick(v, playlist({v, b}));
        end("v");
        m_files[v].atEnd = MediaAsset::AtEnd::Next;
        m_player->setAtEnd(v, MediaAsset::AtEnd::Next);
        m_sequence->refresh();
        m_live->clearBackground();
        m_live->showBackground();
        m_sequence->advanceIfDue();
        QCOMPARE(wanted(), v);
    }

    void aVideoSetToHoldBeforeItsEndStays()
    {
        const QUuid v = video("v", MediaAsset::AtEnd::Next), b = still("b", 5'000);
        pick(v, playlist({v, b}));
        m_files[v].atEnd = MediaAsset::AtEnd::Hold;
        m_player->setAtEnd(v, MediaAsset::AtEnd::Hold);
        m_sequence->refresh();
        QVERIFY(!m_sequence->active());
        end("v");
        QCOMPARE(wanted(), v);
        // The operator sets Next while the video holds its last frame. It applies the next time the
        // video plays.
        m_files[v].atEnd = MediaAsset::AtEnd::Next;
        m_player->setAtEnd(v, MediaAsset::AtEnd::Next);
        m_sequence->refresh();
        m_sequence->advanceIfDue();
        QCOMPARE(wanted(), v);
        QVERIFY(m_live->toggleBackgroundPaused());   // Play starts it over
        QVERIFY(m_sequence->active());
        end("v");
        QCOMPARE(wanted(), b);
    }

    // The background changes with the transition a click would use. That is the operator's when one is set.
    void itUsesTheTransitionOfAClick()
    {
        const QUuid a = still("a", 5'000), b = still("b", 5'000);
        pick(a, playlist({a, b}));
        const Transition fade{TransitionKind::Fade, 700};
        m_live->setOperatorTransition(LiveState::Layer::Background, fade);
        pass(5'000);
        QCOMPARE(wanted(), b);
        QCOMPARE(m_live->background().transition, fade);
    }

    void aCrashBringsTheRunBack()
    {
        const QUuid a = still("a", 5'000), b = still("b", 5'000);
        BackgroundLayer saved{BackgroundRef::media(a), false, kCut};
        saved.playlist = playlist({a, b});
        m_live->restoreBackground(saved);
        ready("a");
        QCOMPARE(m_sequence->timeText(), QStringLiteral("0:05"));
        pass(5'000);
        QCOMPARE(wanted(), b);
    }

    void saysWhatsNextAndWhen()
    {
        const QUuid a = still("a", 65'000), v = video("v", MediaAsset::AtEnd::Next);
        QSignalSpy changed(m_sequence.get(), &BackgroundSequence::changed);
        pick(a, playlist({a, v}));
        QVERIFY(m_sequence->active());
        QCOMPARE(m_sequence->nextTitle(), QStringLiteral("v"));
        QCOMPARE(m_sequence->timeText(), QStringLiteral("1:05"));
        QVERIFY(changed.count() > 0);
        changed.clear();
        m_sequence->refresh();
        QCOMPARE(changed.count(), 0);
        pass(1);
        QCOMPARE(m_sequence->timeText(), QStringLiteral("1:05"));   // rounded up, so it never says 0:00 early
        pass(64'000);
        QCOMPARE(m_sequence->timeText(), QStringLiteral("0:01"));

        pass(1'000);
        QVERIFY(m_sequence->active());   // the line stays while the next file loads
        ready("v");
        QCOMPARE(m_sequence->nextTitle(), QStringLiteral("a"));
        QVERIFY(m_sequence->timeText().isEmpty());   // the transport shows a video's time
    }
};

QTEST_MAIN(BackgroundSequenceTest)
#include "tst_backgroundsequence.moc"
