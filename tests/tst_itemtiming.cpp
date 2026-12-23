#include "live/itemtiming.h"

#include "template/overrides.h"

#include <QJsonObject>
#include <QTest>
#include <QTimeZone>

using namespace visualis;

namespace {

ServiceItem imported(const QJsonObject &snapshot)
{
    ServiceItem it{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Song, .title = "Joy to the World"};
    it.importSnapshot = snapshot;
    return it;
}

ServiceItem lasting(int seconds) { return imported({{"lengthSeconds", seconds}}); }

// An ItemClock and the times to give it, in seconds from 10:00.
struct Running {
    void enter(const ServiceItem &item, int atSeconds) { clock.enter(item, at(atSeconds)); }
    QString text(int atSeconds) const { return clock.running().text(at(atSeconds)); }
    static QDateTime at(int seconds) { return QDateTime(QDate(2026, 12, 20), QTime(10, 0), QTimeZone::UTC).addSecs(seconds); }

    ItemClock clock;
};

} // namespace

// How long the live service item has run against its planned length (#562).
class ItemTimingTest : public QObject
{
    Q_OBJECT

private slots:
    void theOperatorsLengthWinsOverPlanningCenters()
    {
        ServiceItem it = imported({{"lengthSeconds", 300}});
        QCOMPARE(plannedSeconds(it), 300);
        overrides::setOwnPlannedSeconds(it.overrides, 240);
        QCOMPARE(plannedSeconds(it), 240);
        overrides::setOwnPlannedSeconds(it.overrides, std::nullopt);
        QCOMPARE(plannedSeconds(it), 300);
    }

    void anItemWithoutAUsableLengthHasNone()
    {
        QCOMPARE(plannedSeconds(imported({})), 0);
        for (const QJsonValue &bad : {QJsonValue(0), QJsonValue(-60), QJsonValue("300"), QJsonValue(86401)})
            QCOMPARE(plannedSeconds(imported({{"lengthSeconds", bad}})), 0);
        // The arrangement's length is the recording's, not the item's planned length.
        QCOMPARE(plannedSeconds(imported({{"lengthSeconds", 0}, {"arrangement", QJsonObject{{"lengthSeconds", 454}}}})), 0);
        // If the operator's value can't be read, Planning Center's length applies.
        ServiceItem it = imported({{"lengthSeconds", 300}});
        it.overrides = {{"plannedSeconds", "x"}};
        QCOMPARE(plannedSeconds(it), 300);
    }

    void quicklyBackCarriesOnAndTheRealNextStartsOver()
    {
        const ServiceItem a = lasting(300), b = lasting(60);
        Running r;
        r.enter(a, 0);
        r.enter(b, 100);   // an accidental Next
        r.enter(a, 105);
        QCOMPARE(r.text(110), QStringLiteral("1:50 / 5:00"));
        r.enter(b, 130);   // the real one
        QCOMPARE(r.text(130), QStringLiteral("0:00 / 1:00"));
        QCOMPARE(r.text(140), QStringLiteral("0:10 / 1:00"));
    }

    void backOverTwoItemsCarriesTheFirstOn()
    {
        const ServiceItem a = lasting(300), b = lasting(60), c = lasting(90);
        Running r;
        r.enter(a, 0);
        r.enter(b, 100);
        r.enter(c, 110);
        r.enter(b, 115);
        QCOMPARE(r.text(120), QStringLiteral("0:20 / 1:00"));
        r.enter(a, 120);
        QCOMPARE(r.text(125), QStringLiteral("2:05 / 5:00"));
        r.enter(b, 125);
        QCOMPARE(r.text(125), QStringLiteral("0:00 / 1:00"));
    }

    void aJumpBackOverAnItemStartsThatItemOver()
    {
        const ServiceItem a = lasting(300), b = lasting(60), c = lasting(90);
        Running r;
        r.enter(a, 0);
        r.enter(b, 100);
        r.enter(c, 110);
        r.enter(a, 115);   // straight back, not through B
        QCOMPARE(r.text(120), QStringLiteral("2:00 / 5:00"));
        r.enter(b, 125);
        QCOMPARE(r.text(125), QStringLiteral("0:00 / 1:00"));
    }

    void backWithinAMinuteCarriesOnAndLaterStartsOver()
    {
        const ServiceItem a = lasting(300), b = lasting(60);
        Running soon;
        soon.enter(a, 0);
        soon.enter(b, 100);
        soon.enter(a, 159);
        QCOMPARE(soon.text(160), QStringLiteral("2:40 / 5:00"));

        Running late;
        late.enter(a, 0);
        late.enter(b, 100);
        late.enter(a, 160);
        QCOMPARE(late.text(161), QStringLiteral("0:01 / 5:00"));
    }

    // The one-minute limit applies to each item separately. The operator left B a moment ago, but
    // left A over a minute ago. A starts over, so B isn't gone back over and keeps its time.
    void theMinuteCountsFromWhenThatItemWasLeft()
    {
        const ServiceItem a = lasting(300), b = lasting(600), c = lasting(90);
        Running r;
        r.enter(a, 0);
        r.enter(b, 100);
        r.enter(c, 200);
        r.enter(b, 210);
        QCOMPARE(r.text(210), QStringLiteral("1:50 / 10:00"));
        r.enter(a, 215);
        QCOMPARE(r.text(215), QStringLiteral("0:00 / 5:00"));
        r.enter(b, 225);
        QCOMPARE(r.text(225), QStringLiteral("2:05 / 10:00"));
    }

    void theSameItemAgainKeepsItsStartAndTakesItsNewLength()
    {
        ServiceItem a = lasting(300);
        Running r;
        r.enter(a, 0);
        overrides::setOwnPlannedSeconds(a.overrides, 240);
        r.enter(a, 90);
        QCOMPARE(r.text(100), QStringLiteral("1:40 / 4:00"));
        a.overrides = {};
        a.importSnapshot = {};
        r.clock.updatePlanned(a);
        QCOMPARE(r.text(100), QStringLiteral("1:40"));
        r.clock.updatePlanned(lasting(60));   // another item's length
        QCOMPARE(r.text(100), QStringLiteral("1:40"));
    }

    void anItemPickedUpAgainTakesItsNewLength()
    {
        ServiceItem a = lasting(300);
        Running r;
        r.enter(a, 0);
        r.enter(lasting(60), 10);
        overrides::setOwnPlannedSeconds(a.overrides, 240);
        r.enter(a, 20);
        QCOMPARE(r.text(30), QStringLiteral("0:30 / 4:00"));
    }

    void theTextReadsElapsedThenPlanned()
    {
        Running none;
        QVERIFY(none.clock.running().isNull());
        QCOMPARE(none.text(0), QString());
        none.clock.updatePlanned(lasting(300));   // nothing is running, so there's nothing to set
        QCOMPARE(none.text(0), QString());

        Running r;
        r.enter(lasting(300), 0);
        QCOMPARE(r.clock.running().text(Running::at(190).addMSecs(999)), QStringLiteral("3:10 / 5:00"));   // rounds down
        QCOMPARE(r.text(312), QStringLiteral("5:12 / 5:00"));   // over
        QCOMPARE(r.text(3723), QStringLiteral("1:02:03 / 5:00"));
        QCOMPARE(r.text(-30), QStringLiteral("0:00 / 5:00"));   // the Mac's clock was set back

        Running unplanned;
        unplanned.enter(imported({}), 0);
        QCOMPARE(unplanned.text(190), QStringLiteral("3:10"));
    }

    void onlyATimingFromTheLastDayCanBeRestored()
    {
        Running r;
        r.enter(lasting(300), 0);
        const LiveItemTiming t = r.clock.running();
        constexpr int kDay = 24 * 60 * 60;
        QVERIFY(t.canRestore(Running::at(0)));
        QVERIFY(t.canRestore(Running::at(kDay)));
        QVERIFY(!t.canRestore(Running::at(kDay + 1)));
        QVERIFY(!t.canRestore(Running::at(-1)));
        QVERIFY(!LiveItemTiming{}.canRestore(Running::at(0)));
        LiveItemTiming noStart = t;
        noStart.startedAt = {};
        QVERIFY(!noStart.canRestore(Running::at(0)));
    }
};

QTEST_GUILESS_MAIN(ItemTimingTest)
#include "tst_itemtiming.moc"
