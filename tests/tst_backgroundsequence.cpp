#include "background/backgroundplayer.h"
#include "background/backgroundsequence.h"
#include "live/commands.h"
#include "live/livestate.h"

#include <QSignalSpy>
#include <QTemporaryFile>
#include <QtTest>

#include "fakebackgroundsource.h"

using namespace visualis;

namespace {
const Transition kCut{TransitionKind::Cut, 600};
}

// The background moves through its media playlist by itself (#574). Fakes replace the player's sources
// and the clock, so the tests don't wait for a file's length. The tests of the timers and of a dip wait
// about a second.
class BackgroundSequenceTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_now = 1'000'000;
        m_sources.clear();
        m_live = std::make_unique<LiveState>();
        m_live->setMediaCheck([this](const QUuid &id) {
            ++m_checks;
            if (m_files.contains(id) && !m_missing.contains(id))
                return m_files[id];
            MediaCheck c = m_files.value(id);
            c.status = MediaStatus::Missing;
            c.message = QStringLiteral("\"%1\" is missing from the media folder.").arg(c.path);
            return c;
        });
        m_player = std::make_unique<BackgroundPlayer>(m_live.get(), [this](MediaAsset::Kind kind) {
            auto source = std::make_unique<FakeSource>(kind);
            m_sources << source.get();
            return std::unique_ptr<BackgroundSource>(std::move(source));
        });
        m_sequence = std::make_unique<BackgroundSequence>(
            m_live.get(), m_player.get(), [this](const QUuid &playlist) {
                ++m_lists;
                return m_playlists.value(playlist);
            },
            [this](const QUuid &file) { return m_files.value(file).path; });
        m_sequence->setClock([this] { return m_now; });
    }
    void cleanup()
    {
        m_sequence.reset();
        m_player.reset();
        m_live.reset();
        m_files.clear();
        m_missing.clear();
        m_playlists.clear();
    }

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

    // #423: next_background and prev_background go through the playlist by hand.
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
        QTest::newRow("the others are missing") << "missing";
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
        if (live == "missing") {
            m_missing << b;
            m_sequence->refresh();
        }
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

    // As a click does: it shows a cleared background, ends a pause and starts the sound rule over. Black
    // stays up.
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

    // Two quick presses go two files on, though the first file never showed.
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

    // A step while the run's own next file loads counts from that file.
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

    // A file that won't load is passed over in the direction of the press.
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

    // What the operator does while a step's file loads wins, also when that file then fails.
    void theOperatorEndsAStepThatFails_data()
    {
        QTest::addColumn<QString>("action");
        QTest::addColumn<bool>("afterTheFailure");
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
        pick(a, playlist({a, b, c}));
        const auto act = [&] {
            if (action == "clear")
                m_live->clearBackground();
            else if (action == "pause")
                m_live->toggleBackgroundPaused();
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

    // The timer goes on past a failed file, not only a test's own call.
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
    QUuid add(const QString &name, MediaAsset::Kind kind)
    {
        const QUuid id = QUuid::createUuid();
        MediaCheck c;
        c.status = MediaStatus::Ok;
        c.kind = kind;
        c.path = name;
        m_files[id] = c;
        return id;
    }
    QUuid still(const QString &name, qint64 ms)
    {
        const QUuid id = add(name, MediaAsset::Kind::Image);
        m_files[id].stillMs = ms;
        return id;
    }
    QUuid video(const QString &name, MediaAsset::AtEnd atEnd)
    {
        const QUuid id = add(name, MediaAsset::Kind::Video);
        m_files[id].atEnd = atEnd;
        return id;
    }
    QUuid playlist(const QList<QUuid> &files)
    {
        const QUuid id = QUuid::createUuid();
        m_playlists[id] = files;
        return id;
    }
    void editPlaylist(const QUuid &id, const QList<QUuid> &files)
    {
        m_playlists[id] = files;
        m_sequence->refresh();
    }
    // Puts a file on screen, as a click in the media pane does.
    void pick(const QUuid &file, const QUuid &list)
    {
        QVERIFY(m_live->pickBackground(file.toString(), list.isNull() ? QString() : list.toString()));
        if (m_player->showing().mediaAsset() != file)
            ready(m_files[file].path);
        QCOMPARE(m_player->showing().mediaAsset(), file);
    }
    void pass(qint64 ms)
    {
        m_now += ms;
        m_sequence->advanceIfDue();
    }
    QUuid wanted() const { return m_live->background().background.mediaAsset(); }

    FakeSource *source(const QString &path) const
    {
        for (FakeSource *s : m_sources) {
            if (s->running && s->path == path)
                return s;
        }
        return nullptr;
    }
    void ready(const QString &path)
    {
        QVERIFY2(source(path), qPrintable(path));
        source(path)->becomeReady();
    }
    void fail(const QString &path)
    {
        QVERIFY2(source(path), qPrintable(path));
        source(path)->fail("no picture");
    }
    void end(const QString &path)
    {
        QVERIFY2(source(path), qPrintable(path));
        source(path)->end();
        m_sequence->advanceIfDue();
    }
    int totalLoads() const
    {
        int n = 0;
        for (const FakeSource *s : m_sources)
            n += s->loads;
        return n;
    }

    qint64 m_now = 0;
    int m_checks = 0;   // files checked on disk
    int m_lists = 0;    // playlists read
    QHash<QUuid, MediaCheck> m_files;
    QSet<QUuid> m_missing;
    QHash<QUuid, QList<QUuid>> m_playlists;
    QList<FakeSource *> m_sources;
    std::unique_ptr<LiveState> m_live;
    std::unique_ptr<BackgroundPlayer> m_player;
    std::unique_ptr<BackgroundSequence> m_sequence;
};

QTEST_MAIN(BackgroundSequenceTest)
#include "tst_backgroundsequence.moc"
