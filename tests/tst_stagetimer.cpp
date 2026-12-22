#include "live/stagetimerstate.h"

#include <QSignalSpy>
#include <QTest>
#include <QTimeZone>

#include <limits>

using namespace visualis;

namespace {

const QTimeZone kNewYork("America/New_York");

// A local time in New York, so no test depends on this computer's time zone.
QDateTime at(const char *isoLocal)
{
    const QDateTime t = QDateTime::fromString(QString::fromLatin1(isoLocal), Qt::ISODate);
    return QDateTime(t.date(), t.time(), kNewYork);
}

StageTimer countdown(int seconds) { return {QUuid::createUuid(), "Sermon", StageTimer::Kind::Countdown, seconds, {}, {}}; }
StageTimer until(int hour, int minute) { return {QUuid::createUuid(), "Service", StageTimer::Kind::Until, 300, QTime(hour, minute), {}}; }
StageTimer countUp() { return {QUuid::createUuid(), "Worship", StageTimer::Kind::CountUp, 300, {}, {}}; }

// A state object whose clock the test sets.
struct Running {
    explicit Running(const QList<StageTimer> &saved)
    {
        state.setClock([this] { return now; });
        state.setSaved(saved);
    }
    QString text() const { return state.live().text(now); }

    QDateTime now = at("2026-12-20T10:00:00");
    StageTimerState state;
    QSignalSpy changed{&state, &StageTimerState::changed};
};

} // namespace

// Tests for the stage timers (#372). They cover the saved timer and the reading of a running one.
// Every test passes in the time, so none waits for a timer to count.
class StageTimerTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { QVERIFY(kNewYork.isValid()); }

    void aCountdownReads_data()
    {
        QTest::addColumn<qint64>("ms");
        QTest::addColumn<QString>("text");
        QTest::newRow("five minutes") << qint64(300'000) << "5:00";
        QTest::newRow("just started") << qint64(299'999) << "5:00";
        QTest::newRow("a second later") << qint64(299'000) << "4:59";
        QTest::newRow("last second") << qint64(1000) << "0:01";
        QTest::newRow("1 ms left") << qint64(1) << "0:01";
        QTest::newRow("zero") << qint64(0) << "0:00";
        QTest::newRow("1 ms over") << qint64(-1) << "0:00";
        QTest::newRow("almost a second over") << qint64(-999) << "0:00";
        QTest::newRow("a second over") << qint64(-1000) << "-0:01";
        QTest::newRow("15 s over") << qint64(-15'400) << "-0:15";
        QTest::newRow("just under an hour") << qint64(3'599'000) << "59:59";
        QTest::newRow("rounds up to an hour") << qint64(3'599'001) << "1:00:00";
        QTest::newRow("an hour") << qint64(3'600'000) << "1:00:00";
        QTest::newRow("over an hour over") << qint64(-3'725'000) << "-1:02:05";
        QTest::newRow("a day") << qint64(86'400'000) << "24:00:00";
    }
    void aCountdownReads()
    {
        QFETCH(qint64, ms);
        QTEST(formatReading(ms, true), "text");
    }

    void aCountUpReads_data()
    {
        QTest::addColumn<qint64>("ms");
        QTest::addColumn<QString>("text");
        QTest::newRow("start") << qint64(0) << "0:00";
        QTest::newRow("almost a second") << qint64(999) << "0:00";
        QTest::newRow("a second") << qint64(1000) << "0:01";
        QTest::newRow("just under an hour") << qint64(3'599'999) << "59:59";
        QTest::newRow("past an hour") << qint64(3'661'000) << "1:01:01";
        // The Mac's clock went back past the start.
        QTest::newRow("before the start") << qint64(-5000) << "0:00";
    }
    void aCountUpReads()
    {
        QFETCH(qint64, ms);
        QTEST(formatReading(ms, false), "text");
    }

    void aRunningTimerFollowsTheClock()
    {
        const QDateTime now = at("2026-12-20T10:00:00");
        const LiveStageTimer down = startStageTimer(countdown(300), now);
        QCOMPARE(down.text(now), "5:00");
        QCOMPARE(down.text(now.addSecs(61)), "3:59");
        QCOMPARE(down.text(now.addSecs(300)), "0:00");
        QCOMPARE(down.text(now.addSecs(330)), "-0:30");   // it keeps going
        QCOMPARE(down.text(now.addSecs(61).toUTC()), "3:59");

        const LiveStageTimer up = startStageTimer(countUp(), now);
        QCOMPARE(up.text(now), "0:00");
        QCOMPARE(up.text(now.addSecs(3700)), "1:01:40");

        QVERIFY(LiveStageTimer().isNull());
        QCOMPARE(LiveStageTimer().text(now), "");
    }

    void aPausedTimerKeepsItsReadingAndGoesOnFromIt()
    {
        const QDateTime now = at("2026-12-20T10:00:00"), later = now.addSecs(3660);
        for (const StageTimer &timer : {countdown(300), countUp()}) {
            const LiveStageTimer paused = startStageTimer(timer, now).paused(now.addSecs(100));
            const QString reading = timer.kind == StageTimer::Kind::CountUp ? "1:40" : "3:20";
            QVERIFY(paused.isPaused());
            QCOMPARE(paused.text(later), reading);
            QCOMPARE(paused.paused(later), paused);
            const LiveStageTimer resumed = paused.resumed(later);
            QVERIFY(!resumed.isPaused());
            QCOMPARE(resumed.text(later), reading);
            QCOMPARE(resumed.text(later.addSecs(20)), timer.kind == StageTimer::Kind::CountUp ? "2:00" : "3:00");
            QCOMPARE(resumed.resumed(later.addSecs(20)), resumed);
        }
        // This works past zero too.
        const LiveStageTimer over = startStageTimer(countdown(60), now).paused(now.addSecs(75));
        QCOMPARE(over.text(later), "-0:15");
        QCOMPARE(over.resumed(later).text(later.addSecs(5)), "-0:20");
        // A timer that counts to a time of day has a fixed end.
        const LiveStageTimer service = startStageTimer(until(10, 30), now);
        QVERIFY(!service.canPause());
        QCOMPARE(service.paused(now), service);
    }

    void untilPicksItsDayWhenItStarts_data()
    {
        QTest::addColumn<QDateTime>("now");
        QTest::addColumn<QTime>("time");
        QTest::addColumn<QString>("text");
        QTest::newRow("ahead") << at("2026-12-20T09:56:40") << QTime(10, 0) << "3:20";
        QTest::newRow("2 minutes ago") << at("2026-12-20T10:02:00") << QTime(10, 0) << "-2:00";
        QTest::newRow("59 minutes ago") << at("2026-12-20T10:59:00") << QTime(10, 0) << "-59:00";
        QTest::newRow("61 minutes ago") << at("2026-12-20T11:01:00") << QTime(10, 0) << "22:59:00";
        QTest::newRow("after midnight") << at("2026-12-31T23:50:00") << QTime(0, 0) << "10:00";
        QTest::newRow("midnight, just past") << at("2027-01-01T00:02:00") << QTime(0, 0) << "-2:00";
        QTest::newRow("before midnight, just past") << at("2027-01-01T00:02:00") << QTime(23, 50) << "-12:00";
        // The clocks go forward at 2:00 on March 8, and back at 2:00 on November 1.
        QTest::newRow("across spring forward") << at("2026-03-08T01:30:00") << QTime(3, 30) << "1:00:00";
        QTest::newRow("the night before spring forward") << at("2026-03-07T22:00:00") << QTime(9, 0) << "10:00:00";
        QTest::newRow("across fall back") << at("2026-11-01T00:30:00") << QTime(3, 0) << "3:30:00";
        QTest::newRow("the night before fall back") << at("2026-10-31T22:00:00") << QTime(9, 0) << "12:00:00";
    }
    void untilPicksItsDayWhenItStarts()
    {
        QFETCH(QDateTime, now);
        QFETCH(QTime, time);
        QTEST(startStageTimer(until(time.hour(), time.minute()), now).text(now), "text");
    }

    void theListReadsBackAsSaved()
    {
        const QList<StageTimer> list{countdown(90), until(22, 5), countUp()};
        const SavedList<StageTimer> read = savedListFromJson(savedStageTimers(), savedListToJson(savedStageTimers(), list));
        QCOMPARE(read.items, list);
        QVERIFY(read.warnings.isEmpty());
        QVERIFY(read.skipped.isEmpty());
    }

    // An entry this version can't use is kept as stored, not read as another kind of timer.
    void badEntriesAreSkippedAndKept_data()
    {
        QTest::addColumn<QString>("fields");
        QTest::newRow("unknown kind") << R"("name":"A","kind":"sunset")";
        QTest::newRow("no kind") << R"("name":"A","seconds":60)";
        QTest::newRow("no name") << R"("kind":"count_up")";
        QTest::newRow("blank name") << R"("name":"  ","kind":"count_up")";
        QTest::newRow("long name") << QStringLiteral(R"("name":"%1","kind":"count_up")").arg(QString(61, 'x'));
        QTest::newRow("no duration") << R"("name":"A","kind":"countdown")";
        QTest::newRow("zero") << R"("name":"A","kind":"countdown","seconds":0)";
        QTest::newRow("over a day") << R"("name":"A","kind":"countdown","seconds":86401)";
        QTest::newRow("text duration") << R"("name":"A","kind":"countdown","seconds":"60")";
        QTest::newRow("no time") << R"("name":"A","kind":"until")";
        QTest::newRow("bad time") << R"("name":"A","kind":"until","until":"25:00")";
    }
    void badEntriesAreSkippedAndKept()
    {
        QFETCH(QString, fields);
        const QString json = QStringLiteral(R"([{"id":"%1",%2}])").arg(QUuid::createUuid().toString(QUuid::WithoutBraces), fields);
        const SavedList<StageTimer> read = savedListFromJson(savedStageTimers(), json);
        QVERIFY(read.items.isEmpty());
        QCOMPARE(read.warnings.size(), 1);
        QCOMPARE(QJsonDocument::fromJson(savedListToJson(savedStageTimers(), read.items, read.skipped).toUtf8()),
                 QJsonDocument::fromJson(json.toUtf8()));
    }

    void fieldsThisVersionDoesntKnowAreKept()
    {
        QString problem;
        std::optional<StageTimer> t = stageTimerFromJson(
            QJsonObject{{"id", QUuid::createUuid().toString()}, {"name", " Sermon "}, {"kind", "countdown"},
                        {"seconds", 60}, {"color", "#ff0000"}}, &problem);
        QVERIFY2(t, qPrintable(problem));
        QCOMPARE(t->name, "Sermon");
        t->kind = StageTimer::Kind::Until;
        t->until = QTime(10, 30);
        const QJsonObject o = stageTimerToJson(*t);
        QCOMPARE(o["color"].toString(), "#ff0000");
        QCOMPARE(o["kind"].toString(), "until");
        QCOMPARE(o["until"].toString(), "10:30");
    }

    void aNameIsNoPartOfTheTiming()
    {
        StageTimer a = countdown(300), b = a;
        b.name = "Talk";
        QVERIFY(a.sameTiming(b));
        b.seconds = 301;
        QVERIFY(!a.sameTiming(b));
        b = a;
        b.kind = StageTimer::Kind::CountUp;
        QVERIFY(!a.sameTiming(b));
        a = until(9, 0);
        b = a;
        b.until = QTime(9, 1);
        QVERIFY(!a.sameTiming(b));
    }

    // The timer that's up now. The test sets the clock.

    void startingATimerReplacesTheOneThatIsUp()
    {
        const StageTimer sermon = countdown(300), worship = countUp();
        Running r({sermon, worship});
        QCOMPARE(r.text(), "");
        QVERIFY(!r.state.start(QUuid::createUuid()));
        QVERIFY(r.state.start(sermon.id));
        QCOMPARE(r.text(), "5:00");
        QCOMPARE(r.state.name(), "Sermon");
        r.now = r.now.addSecs(30);
        QVERIFY(!r.state.start(sermon.id));   // a second click
        QCOMPARE(r.text(), "4:30");
        QVERIFY(r.state.start(worship.id));
        QCOMPARE(r.text(), "0:00");
        QCOMPARE(r.state.timerId(), worship.id.toString(QUuid::WithoutBraces));
        QCOMPARE(r.changed.size(), 2);
        QVERIFY(r.state.clear());
        QCOMPARE(r.text(), "");
        QCOMPARE(r.state.timerId(), "");
        QVERIFY(!r.state.clear());
        QCOMPARE(r.changed.size(), 3);
    }

    void pauseResumeAndRestart()
    {
        const StageTimer sermon = countdown(300), service = until(10, 30);
        Running r({sermon, service});
        QVERIFY(!r.state.isCounting());
        QVERIFY(!r.state.pause());
        QVERIFY(!r.state.resume());
        QVERIFY(!r.state.restart());
        r.state.start(sermon.id);
        QVERIFY(!r.state.resume());
        r.now = r.now.addSecs(60);
        QVERIFY(r.state.pause());
        QVERIFY(r.state.isPaused());
        QVERIFY(!r.state.pause());
        r.now = r.now.addSecs(60);
        QCOMPARE(r.text(), "4:00");
        QVERIFY(!r.state.isCounting());
        QVERIFY(r.state.resume());
        QVERIFY(r.state.isCounting());
        r.now = r.now.addSecs(1);
        QCOMPARE(r.text(), "3:59");
        r.state.pause();
        QVERIFY(r.state.restart());
        QVERIFY(!r.state.isPaused());
        QCOMPARE(r.text(), "5:00");

        r.state.start(service.id);
        QVERIFY(!r.state.canPause());
        QVERIFY(!r.state.pause());
        // Restarting it more than an hour late would jump to tomorrow, and there is no way back.
        r.now = at("2026-12-20T11:35:00");
        QCOMPARE(r.text(), "-1:05:00");
        r.changed.clear();
        QVERIFY(!r.state.restart());
        QCOMPARE(r.text(), "-1:05:00");
        QCOMPARE(r.changed.size(), 0);
    }

    // The saved list changes for reasons other than an edit, such as another library opening.
    void onlyAnEditChangesTheTimerThatIsUp()
    {
        StageTimer sermon = countdown(300);
        Running r({sermon, countUp()});
        r.state.start(sermon.id);
        r.now = r.now.addSecs(60);
        r.changed.clear();
        r.state.setSaved({});
        StageTimer other = countdown(10);
        r.state.applyEdit(other, true);
        QCOMPARE(r.changed.size(), 0);
        QCOMPARE(r.text(), "4:00");

        sermon.name = "Talk";
        sermon.seconds = 60;   // another library's duration, which the operator didn't change
        r.state.applyEdit(sermon, false);
        QCOMPARE(r.state.name(), "Talk");
        QCOMPARE(r.text(), "4:00");
        sermon.seconds = 600;
        r.state.applyEdit(sermon, true);
        QCOMPARE(r.text(), "10:00");
        QCOMPARE(r.changed.size(), 2);
        // The operator can still restart a timer that was deleted from the list.
        r.now = r.now.addSecs(5);
        QVERIFY(r.state.restart());
        QCOMPARE(r.text(), "10:00");
    }

    void aNewDurationStartsAPausedTimerCounting()
    {
        StageTimer sermon = countdown(300);
        Running r({sermon});
        r.state.start(sermon.id);
        r.state.pause();
        sermon.name = "Talk";
        r.state.applyEdit(sermon, false);
        QVERIFY(r.state.isPaused());   // a new name leaves it paused
        sermon.seconds = 600;
        r.state.applyEdit(sermon, true);
        QVERIFY(!r.state.isPaused());
        r.now = r.now.addSecs(10);
        QCOMPARE(r.text(), "9:50");
    }

    void aRestoredTimerCountedOnMeanwhile()
    {
        Running r({});
        const LiveStageTimer sermon = startStageTimer(countdown(300), r.now);
        QVERIFY(!r.state.restore({}));
        r.now = r.now.addSecs(310);
        QVERIFY(r.state.restore(sermon));
        QCOMPARE(r.text(), "-0:10");
        QVERIFY(r.state.restore(sermon.paused(sermon.mark.addSecs(-20))));
        QCOMPARE(r.text(), "0:20");

        r.state.clear();
        LiveStageTimer bad = sermon;
        bad.mark = {};
        QVERIFY(!r.state.restore(bad));
        bad.mark = r.now.addDays(1).addSecs(1).toUTC();
        QVERIFY(!r.state.restore(bad));
        bad.mark = r.now.addDays(-1).addSecs(-1).toUTC();
        QVERIFY(!r.state.restore(bad));
        bad = sermon;
        bad.pausedMs = std::numeric_limits<qint64>::max();
        QVERIFY(!r.state.restore(bad));
        bad.pausedMs = std::numeric_limits<qint64>::min();
        QVERIFY(!r.state.restore(bad));
        QVERIFY(r.state.live().isNull());
    }
};

QTEST_GUILESS_MAIN(StageTimerTest)
#include "tst_stagetimer.moc"
