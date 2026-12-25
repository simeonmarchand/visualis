#include "live/livestate.h"
#include "slidedecks.h"

#include <QSignalSpy>
#include <QtTest>

using namespace visualis;
using namespace visualis::testdecks;
using Then = SlideAdvance::Then;
using Kind = LiveState::AutoStep::Kind;

// Tests a slide timer's setting as the operator reads it, and the step LiveState takes for it (#377).
// tst_slidetimer tests when the step happens.
class SlideAdvanceTest : public QObject
{
    Q_OBJECT

private slots:
    void theStepFollowsTheSlideAndTheSetting_data()
    {
        QTest::addColumn<Then>("then");
        QTest::addColumn<int>("count");
        QTest::addColumn<int>("index");
        QTest::addColumn<bool>("anotherItem");   // after this one in the service
        QTest::addColumn<Kind>("kind");
        QTest::addColumn<int>("slideAfter");

        QTest::newRow("a middle slide, stay") << Then::Stay << 3 << 1 << true << Kind::NextSlide << 2;
        QTest::newRow("a middle slide, start over") << Then::StartOver << 3 << 1 << true << Kind::NextSlide << 2;
        QTest::newRow("a middle slide, next item") << Then::NextItem << 3 << 1 << true << Kind::NextSlide << 2;
        QTest::newRow("the last slide, stay") << Then::Stay << 3 << 2 << true << Kind::Stay << 2;
        QTest::newRow("the last slide, start over") << Then::StartOver << 3 << 2 << true << Kind::StartOver << 0;
        QTest::newRow("the last slide, next item") << Then::NextItem << 3 << 2 << true << Kind::NextItem << 0;
        // Taking the same slide live again would repeat its transition.
        QTest::newRow("one slide, start over") << Then::StartOver << 1 << 0 << true << Kind::Stay << 0;
        QTest::newRow("one slide, next item") << Then::NextItem << 1 << 0 << true << Kind::NextItem << 0;
        QTest::newRow("the end of the service") << Then::NextItem << 3 << 2 << false << Kind::Stay << 2;
        QTest::newRow("the end, start over") << Then::StartOver << 3 << 2 << false << Kind::StartOver << 0;
    }

    void theStepFollowsTheSlideAndTheSetting()
    {
        QFETCH(Then, then);
        QFETCH(int, count);
        QFETCH(int, index);
        QFETCH(bool, anotherItem);
        QFETCH(Kind, kind);
        LiveState live;
        QList<LiveItem> items{textDeck(count)};
        if (anotherItem)
            items << textDeck(2);
        live.setService(QUuid::createUuid(), items);
        QCOMPARE(live.autoStep(then).kind, Kind::Stay);   // nothing is live, and a timer never starts a service
        QVERIFY(!live.takeAutoStep(then));
        QVERIFY(live.goToItem(0, index));
        QSignalSpy wentLive(&live, &LiveState::slideWentLive);
        QCOMPARE(live.autoStep(then).kind, kind);
        QCOMPARE(live.takeAutoStep(then), kind != Kind::Stay);
        QCOMPARE(wentLive.count(), kind == Kind::Stay ? 0 : 1);
        QTEST(live.slideIndex(), "slideAfter");
        QCOMPARE(live.itemIndex(), kind == Kind::NextItem ? 1 : 0);
    }

    void anItemOutsideTheServiceHasNoNextItem()
    {
        LiveState live;
        live.setService(QUuid::createUuid(), {textDeck(2)});
        QVERIFY(live.show(textDeck(2), 1));
        QCOMPARE(live.autoStep(Then::NextItem).kind, Kind::Stay);
        QCOMPARE(live.autoStep(Then::StartOver).kind, Kind::StartOver);
    }

    // A slide the operator takes live fills an empty background with the service's default. A step doesn't,
    // because the operator may have picked None since then.
    void aStepLeavesAnEmptyBackgroundEmpty_data()
    {
        QTest::addColumn<Then>("then");
        QTest::addColumn<int>("index");
        QTest::addColumn<Kind>("kind");
        QTest::newRow("next slide") << Then::Stay << 0 << Kind::NextSlide;
        QTest::newRow("start over") << Then::StartOver << 1 << Kind::StartOver;
        QTest::newRow("next item") << Then::NextItem << 1 << Kind::NextItem;
    }

    void aStepLeavesAnEmptyBackgroundEmpty()
    {
        QFETCH(Then, then);
        QFETCH(int, index);
        QFETCH(Kind, kind);
        const QString byDefault = QStringLiteral("#112233");
        LiveState live;
        live.setService(QUuid::createUuid(), {textDeck(2), textDeck(2)}, *parseBackground(byDefault));
        QVERIFY(live.goToItem(0, index));
        QCOMPARE(live.backgroundId(), byDefault);
        QVERIFY(live.pickBackground({}));   // None
        QCOMPARE(live.autoStep(then).kind, kind);
        QVERIFY(live.takeAutoStep(then));
        QCOMPARE(live.backgroundId(), QString());
        QVERIFY(live.next());   // the operator's own Next still fills it
        QCOMPARE(live.backgroundId(), byDefault);
    }

    void aStepTakesTheSlidesOwnBackground()
    {
        LiveItem deck = textDeck(2);
        deck.slides[1].background = color("#445566");
        LiveState live;
        live.setService(QUuid::createUuid(), {deck}, *parseBackground("#112233"));
        QVERIFY(live.goToItem(0));
        QVERIFY(live.takeAutoStep(Then::Stay));
        QCOMPARE(live.backgroundId(), QStringLiteral("#445566"));
    }

    // autoStep() says which cleared layers the step would show again, and takeAutoStep() shows them.
    void aStepRevealsWhatItsSlideCarries_data()
    {
        QTest::addColumn<LiveItem>("after");
        QTest::addColumn<LiveState::Layers>("reveals");
        QTest::newRow("text") << textDeck(1) << LiveState::Layers{.text = true};
        QTest::newRow("a background") << mediaDeck(1) << LiveState::Layers{.background = true};
        QTest::newRow("a lower third") << lowerThirdDeck(1) << LiveState::Layers{.lowerThird = true};
        LiveItem both = textDeck(1);
        both.slides[0].background = color("#445566");
        QTest::newRow("text and a background") << both << LiveState::Layers{.text = true, .background = true};
    }

    void aStepRevealsWhatItsSlideCarries()
    {
        QFETCH(LiveItem, after);
        QFETCH(LiveState::Layers, reveals);
        LiveState live;
        live.setService(QUuid::createUuid(), {textDeck(1), after}, *parseBackground("#112233"));
        QVERIFY(live.goToItem(0));
        QCOMPARE(live.autoStep(Then::NextItem).reveals, LiveState::Layers{});   // nothing is cleared
        live.clearAll();
        const LiveState::Layers cleared = live.clearedLayers();
        QCOMPARE(cleared, (LiveState::Layers{true, true, true}));
        QCOMPARE(live.autoStep(Then::NextItem).reveals, reveals);
        QVERIFY(live.takeAutoStep(Then::NextItem));
        QCOMPARE(live.clearedLayers(),
                 (LiveState::Layers{!reveals.text, !reveals.background, !reveals.lowerThird}));
    }

    // Every view that follows the live slide hears about the step and that it is automatic together.
    void aStepSaysItIsAutomaticWhileItIsAnnounced()
    {
        LiveState live;
        live.setService(QUuid::createUuid(), {textDeck(2), textDeck(2)});
        QStringList heard;
        const auto hear = [&](const char *what) {
            heard << QStringLiteral("%1 %2 %3").arg(QLatin1String(what)).arg(live.slideIndex()).arg(live.inAutoStep());
        };
        connect(&live, &LiveState::changed, this, [&] { hear("changed"); });
        connect(&live, &LiveState::slideWentLive, this, [&] { hear("live"); });
        QVERIFY(live.goToItem(0));
        QVERIFY(live.takeAutoStep(Then::Stay));
        QVERIFY(!live.inAutoStep());
        QVERIFY(live.takeAutoStep(Then::NextItem));
        QVERIFY(live.next());
        QCOMPARE(heard, (QStringList{"changed 0 0", "live 0 0", "changed 1 1", "live 1 1", "changed 0 1", "live 0 1",
                                     "changed 1 0", "live 1 0"}));
    }

    void theSettingReadsAsASentence_data()
    {
        QTest::addColumn<int>("seconds");
        QTest::addColumn<Then>("then");
        QTest::addColumn<QString>("text");
        QTest::newRow("start over") << 10 << Then::StartOver << "Each slide stays for 10 seconds, then it starts over";
        QTest::newRow("next item") << 1 << Then::NextItem << "Each slide stays for 1 second, then the next item starts";
        QTest::newRow("stay") << 60 << Then::Stay << "Each slide stays for 1 minute, and the last one stays up";
        QTest::newRow("minutes and seconds")
            << 150 << Then::StartOver << "Each slide stays for 2 min 30 s, then it starts over";
        QTest::newRow("an hour") << 3600 << Then::StartOver << "Each slide stays for 60 minutes, then it starts over";
    }

    void theSettingReadsAsASentence()
    {
        QFETCH(int, seconds);
        QFETCH(Then, then);
        QTEST(advanceText({seconds, then}), "text");
    }

    // #602
    void theSettingSaysThatSomeSlidesHaveTheirOwnTime()
    {
        QCOMPARE(advanceText({10, Then::StartOver}, true),
                 QStringLiteral("Slides stay for 10 seconds, some have their own time, then it starts over"));
        QCOMPARE(advanceText({10, Then::Stay}, true),
                 QStringLiteral("Slides stay for 10 seconds, some have their own time, and the last one stays up"));
    }
};

QTEST_GUILESS_MAIN(SlideAdvanceTest)
#include "tst_slideadvance.moc"
