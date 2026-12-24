#include "background/backgroundplayer.h"
#include "background/backgroundsequence.h"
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

    // When the operator mutes a video, the run's later videos start muted too. Nobody clicks when they
    // start, and someone may be speaking.
    void aMuteLastsForTheRun()
    {
        const QUuid a = video("a", MediaAsset::AtEnd::Next), b = still("b", 5'000);
        const QUuid c = video("c", MediaAsset::AtEnd::Next), d = video("d", MediaAsset::AtEnd::Next);
        const QUuid broken = still("broken", 0);
        const QUuid list = playlist({a, b, c, d});
        pick(a, list);
        QVERIFY(!m_player->muted());
        QVERIFY(m_live->toggleBackgroundMuted());
        end("a");
        ready("b");
        QVERIFY(m_live->pickBackground(broken.toString()));   // a pick that fails doesn't end the run
        fail("broken");
        pass(5'000);
        ready("c");
        QVERIFY(m_player->muted());
        QCOMPARE(source("c")->volume, 0.0);

        // The operator turns the sound back on.
        QVERIFY(m_live->toggleBackgroundMuted());
        QVERIFY(!m_player->muted());
        end("c");
        ready("d");
        QVERIFY(!m_player->muted());

        // A new pick isn't muted.
        QVERIFY(m_live->toggleBackgroundMuted());
        pick(c, list);
        QVERIFY(!m_player->muted());
        end("c");
        ready("d");
        QVERIFY(!m_player->muted());
    }

    // A pick starts a new run, also when it's the file on screen, so the old run's mute is over.
    void aPickOfTheStillOnScreenEndsTheRunsMute()
    {
        const QUuid a = video("a", MediaAsset::AtEnd::Next), b = still("b", 5'000);
        const QUuid c = video("c", MediaAsset::AtEnd::Next);
        const QUuid list = playlist({a, b, c});
        pick(a, list);
        QVERIFY(m_live->toggleBackgroundMuted());
        end("a");
        ready("b");
        pick(b, list);
        pass(5'000);
        ready("c");
        QVERIFY(!m_player->muted());
    }

    // The run's mute isn't the operator's mute of this video, so a slide that brings the same video as
    // its own background is heard.
    void aSlidesOwnBackgroundEndsTheRunsMute()
    {
        const QUuid a = video("a", MediaAsset::AtEnd::Next), b = video("b", MediaAsset::AtEnd::Next);
        pick(a, playlist({a, b}));
        QVERIFY(m_live->toggleBackgroundMuted());
        end("a");
        ready("b");
        QVERIFY(m_player->muted());
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));   // as a slide does
        QVERIFY(!m_player->muted());

        // A mute pressed on the video itself stays.
        QVERIFY(m_live->toggleBackgroundMuted());
        QVERIFY(m_live->setBackground(BackgroundRef::media(b), kCut));
        QVERIFY(m_player->muted());
    }

    // While a still is up, the mute key is for the videos after it.
    void theMuteKeyOnAStillIsForTheLaterVideos_data()
    {
        QTest::addColumn<bool>("mutedBefore");
        QTest::addColumn<int>("presses");
        QTest::addColumn<bool>("muted");
        QTest::newRow("heard, pressed once") << false << 1 << true;
        QTest::newRow("heard, pressed twice") << false << 2 << false;
        QTest::newRow("muted, pressed once") << true << 1 << false;
        QTest::newRow("muted, pressed twice") << true << 2 << true;
    }
    void theMuteKeyOnAStillIsForTheLaterVideos()
    {
        QFETCH(bool, mutedBefore);
        QFETCH(int, presses);
        QFETCH(bool, muted);
        const QUuid a = video("a", MediaAsset::AtEnd::Next), b = still("b", 5'000);
        const QUuid c = video("c", MediaAsset::AtEnd::Next);
        pick(a, playlist({a, b, c}));
        if (mutedBefore)
            QVERIFY(m_live->toggleBackgroundMuted());
        end("a");
        ready("b");
        for (int i = 0; i < presses; ++i)
            QVERIFY(m_live->toggleBackgroundMuted());
        pass(5'000);
        ready("c");
        QCOMPARE(m_player->muted(), muted);
    }

    // The mute key pressed on a still outside a playlist does nothing visible, so it mustn't decide how the
    // videos of a later run start.
    void aMuteKeyPressedOnAStillBeforeTheRunDoesntCount_data()
    {
        QTest::addColumn<int>("before");
        QTest::addColumn<int>("during");
        QTest::addColumn<bool>("muted");
        QTest::newRow("once before, once during") << 1 << 1 << true;
        QTest::newRow("twice before, none during") << 2 << 0 << false;
    }
    void aMuteKeyPressedOnAStillBeforeTheRunDoesntCount()
    {
        QFETCH(int, before);
        QFETCH(int, during);
        const QUuid a = still("a", 5'000), v = video("v", MediaAsset::AtEnd::Next);
        const QUuid list = playlist({a, v});
        pick(a, {});
        for (int i = 0; i < before; ++i)
            QVERIFY(m_live->toggleBackgroundMuted());
        pick(a, list);
        for (int i = 0; i < during; ++i)
            QVERIFY(m_live->toggleBackgroundMuted());
        pass(5'000);
        ready("v");
        QTEST(m_player->muted(), "muted");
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

private:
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
