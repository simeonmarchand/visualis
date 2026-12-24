#include "live/countdown.h"

#include <QSignalSpy>
#include <QtTest>

// Tests a countdown on a clock that doesn't count sleep (#377).
class CountdownTest : public QObject
{
    Q_OBJECT

private slots:
    void itCountsDownOnItsClock()
    {
        qint64 now = 500;
        Countdown countdown;
        countdown.setClock([&] { return now; });
        QVERIFY(!countdown.running());
        QVERIFY(!countdown.isOver());
        countdown.start(10'000);
        now += 3000;
        QCOMPARE(countdown.left(), 7000);
        countdown.start(10'000);
        QCOMPARE(countdown.left(), 10'000);
        now += 25'000;
        QCOMPARE(countdown.left(), 0);
        QVERIFY(countdown.isOver());
        countdown.stop();
        QVERIFY(!countdown.running());
        QVERIFY(!countdown.isOver());
    }

    void itSaysOnceWhenTheTimeIsOver()
    {
        Countdown countdown;
        QSignalSpy over(&countdown, &Countdown::over);
        countdown.start(20);
        QTRY_COMPARE(over.count(), 1);
        QTest::qWait(60);
        QCOMPARE(over.count(), 1);
    }

    // The timer fired, but the clock says there is time left. This happens after the computer slept.
    void anEarlyTimerWaitsForTheClock()
    {
        qint64 now = 0;
        Countdown countdown;
        countdown.setClock([&] { return now; });
        QSignalSpy over(&countdown, &Countdown::over);
        countdown.start(20);
        QTest::qWait(80);
        QCOMPARE(over.count(), 0);
        now = 20;
        QTRY_COMPARE(over.count(), 1);
    }

    void itTicksForEachNewSecond()
    {
        qint64 now = 0;
        Countdown countdown;
        countdown.setClock([&] { return now; });
        QSignalSpy ticked(&countdown, &Countdown::ticked);
        countdown.start(2010);   // 10 ms to the next second
        now = 10;
        QTRY_COMPARE(ticked.count(), 1);
        countdown.stop();
        QTest::qWait(60);
        QCOMPARE(ticked.count(), 1);
    }
};

QTEST_GUILESS_MAIN(CountdownTest)
#include "tst_countdown.moc"
