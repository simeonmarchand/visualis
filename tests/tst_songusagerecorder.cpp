#include "live/songusagerecorder.h"
#include "live/songusagestore.h"
#include "operatorharness.h"

#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

class TestSongUsageRecorder : public LibraryHarness
{
    Q_OBJECT

    // The recorder, on a clock that only wait() moves.
    struct Recorder
    {
        QDateTime now;
        SongUsageRecorder recorder;

        Recorder(SongLibrary *songs, LiveState *live, const QDateTime &start = {QDate(2026, 12, 20), QTime(9, 0)})
            : now(start), recorder(songs, live)
        {
            recorder.setClock([this] { return now; });
            recorder.setAwakeClock([this] { return now.toMSecsSinceEpoch(); });
            recorder.setDelays(0, 1'000'000);
            recorder.setAudienceShowing(true);
        }
        void wait(int seconds)
        {
            now = now.addSecs(seconds);
            recorder.update();
            QCoreApplication::processEvents();   // runs the save, which has no delay here
        }
    };

    QStringList recorded(const QString &folder = {}) const
    {
        const Library &library = *m_songs->library();
        if (!folder.isEmpty() && library.folder() != folder)
            qFatal("another library is open");
        QStringList titles;
        const SongUsageList list = songUsage(library, QDate(2000, 1, 1), QDate(2100, 1, 1));
        for (const SongUsageEntry &e : list.entries)
            titles << e.usage.song.title;
        return titles;
    }

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    void aShownSongIsRecordedWithItsService()
    {
        makeSundayService();
        Recorder r(m_songs, m_live);
        QVERIFY(m_services->goLive(0, 0));
        r.wait(9);
        QCOMPARE(recorded(), {});
        m_live->next();   // another slide of the same song
        r.wait(1);
        QCOMPARE(recorded(), {"Song 1"});
        const SongUsageEntry e = songUsage(*m_songs->library(), r.now.date(), r.now.date()).entries.first();
        QCOMPARE(e.serviceTitle, QString("Sunday"));
        QCOMPARE(e.usage.shownAt, r.now.addSecs(-10));
    }

    void nothingCountsWhileTheAudienceOutputIsNotShowing()
    {
        makeSongs({"Joy"});
        Recorder r(m_songs, m_live);
        r.recorder.setAudienceShowing(false);
        m_songs->goLive(0);
        r.wait(60);
        r.recorder.setAudienceShowing(true);
        r.wait(6);
        r.recorder.setAudienceShowing(false);   // the projector is unplugged
        r.wait(60);
        QCOMPARE(recorded(), {});
        r.recorder.setAudienceShowing(true);
        r.wait(4);
        QCOMPARE(recorded(), {"Joy"});
    }

    void aBusyLibraryGetsTheEntryLater()
    {
        makeSongs({"Joy"});
        Recorder r(m_songs, m_live);
        r.recorder.setDelays(0, 20);
        OtherProgram other(m_songs->library()->folder());
        QVERIFY(other.holdWriteLock());
        m_songs->goLive(0);
        QElapsedTimer took;
        took.start();
        r.wait(10);
        QVERIFY_DIDNT_WAIT_ON_LOCK(took.elapsed());
        QCOMPARE(recorded(), {});
        QVERIFY(other.releaseLock());
        QTRY_COMPARE(recorded(), QStringList("Joy"));
    }

    // A write could hold up the new slide's first frame, for example on a failing disk.
    void aSlideChangeDoesNotWriteToTheLibrary()
    {
        makeSongs({"Joy"});
        Recorder r(m_songs, m_live);
        m_songs->goLive(0);
        r.now = r.now.addSecs(10);
        m_live->next();
        QCOMPARE(recorded(), {});
        QCoreApplication::processEvents();
        QCOMPARE(recorded(), {"Joy"});
    }

    void aSlideChangeDoesNotHurryTheRetry()
    {
        makeSundayService();
        Recorder r(m_songs, m_live);
        QVERIFY(m_services->goLive(0, 0));
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            r.wait(10);
        }
        QVERIFY(m_services->goLive(1, 0));
        r.wait(10);
        QCOMPARE(recorded(), {});   // both wait for the retry
        r.recorder.finish();
        QCOMPARE(recorded(), QStringList({"Song 1", "Song 2"}));
    }

    void quittingSavesWhatIsPending()
    {
        makeSongs({"Joy", "Noel"});
        Recorder r(m_songs, m_live);
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            m_songs->goLive(0);
            r.wait(10);
        }
        QCOMPARE(recorded(), {});
        // A song that reached 10 s counts even if the timer hasn't run yet.
        m_songs->select(m_songs->songs().first().toMap().value("id").toString());
        m_songs->goLive(0);
        r.now = r.now.addSecs(10);
        r.recorder.finish();
        QCOMPARE(recorded().size(), 2);
    }

    void quittingLogsWhatCouldNotBeSaved()
    {
        makeSongs({"Joy"});
        Recorder r(m_songs, m_live);
        m_songs->goLive(0);
        QVERIFY(QSqlQuery(m_songs->library()->database()).exec("DROP TABLE song_usage"));
        r.wait(10);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("weren't saved.*Joy.*2026-12-20"));
        r.recorder.finish();
    }

    // A pending entry waits for its own library, and is never saved in another one.
    void anEntryGoesOnlyIntoItsOwnLibrary()
    {
        makeSongs({"Joy"});
        const QString first = m_songs->folder();
        Recorder r(m_songs, m_live);
        r.recorder.setDelays(0, 20);
        m_songs->goLive(0);
        QVERIFY(m_songs->openLibrary(m_dir.filePath("elsewhere")));
        r.wait(10);
        QTest::qWait(100);   // several retries
        QCOMPARE(recorded(), {});
        QVERIFY(m_songs->openLibrary(first));
        QTRY_COMPARE(recorded(first), QStringList("Joy"));
    }

    void aSongRestoredAfterACrashIsNotCountedTwice()
    {
        makeSundayService();
        QVERIFY(m_services->goLive(0, 0));
        {
            Recorder before(m_songs, m_live, QDateTime(QDate(2026, 12, 24), QTime(23, 59)));
            before.wait(30);
            QCOMPARE(recorded(), {"Song 1"});
        }
        // The app crashed. The next run starts after midnight, with the song already live.
        Recorder after(m_songs, m_live, QDateTime(QDate(2026, 12, 25), QTime(0, 2)));
        after.wait(20);
        QCOMPARE(recorded(), {"Song 1"});
    }

    // Uses the real clock and a short minimum, to check that the recorder's own timer runs it.
    void theTimerRecordsWithoutAnotherChange()
    {
        makeSongs({"Joy"});
        SongUsageRecorder recorder(m_songs, m_live, 50);
        recorder.setAudienceShowing(true);
        m_songs->goLive(0);
        QTRY_COMPARE(recorded(), QStringList("Joy"));
    }
};

QTEST_MAIN(TestSongUsageRecorder)
#include "tst_songusagerecorder.moc"
