#include "live/slideadvance.h"

#include <QtTest>

using namespace visualis;
using Then = SlideAdvance::Then;

// The rule for a slide timer's next step (#377). tst_slidetimer tests when the step happens.
class SlideAdvanceTest : public QObject
{
    Q_OBJECT

private slots:
    void theNextStepFollowsTheSlideAndTheSetting_data()
    {
        QTest::addColumn<Then>("then");
        QTest::addColumn<int>("index");
        QTest::addColumn<int>("count");
        QTest::addColumn<bool>("anotherItem");   // Next has another item to go to after the last slide
        QTest::addColumn<SlideStep>("step");

        QTest::newRow("a middle slide, stay") << Then::Stay << 1 << 3 << true << SlideStep::NextSlide;
        QTest::newRow("a middle slide, start over") << Then::StartOver << 1 << 3 << true << SlideStep::NextSlide;
        QTest::newRow("a middle slide, next item") << Then::NextItem << 1 << 3 << true << SlideStep::NextSlide;
        QTest::newRow("the last slide, stay") << Then::Stay << 2 << 3 << true << SlideStep::Stay;
        QTest::newRow("the last slide, start over") << Then::StartOver << 2 << 3 << true << SlideStep::StartOver;
        QTest::newRow("the last slide, next item") << Then::NextItem << 2 << 3 << true << SlideStep::NextItem;
        // Taking the same slide live again would repeat its transition.
        QTest::newRow("one slide, start over") << Then::StartOver << 0 << 1 << true << SlideStep::Stay;
        QTest::newRow("one slide, next item") << Then::NextItem << 0 << 1 << true << SlideStep::NextItem;
        // The same for an item that isn't in the service being run.
        QTest::newRow("the end of the service") << Then::NextItem << 2 << 3 << false << SlideStep::Stay;
        QTest::newRow("the end of the service, start over") << Then::StartOver << 2 << 3 << false << SlideStep::StartOver;
        QTest::newRow("no slide showing") << Then::StartOver << -1 << 3 << true << SlideStep::Stay;
        QTest::newRow("no slides") << Then::NextItem << -1 << 0 << true << SlideStep::Stay;
    }

    void theNextStepFollowsTheSlideAndTheSetting()
    {
        QFETCH(Then, then);
        QFETCH(int, index);
        QFETCH(int, count);
        QFETCH(bool, anotherItem);
        QTEST(slideStepAfter({10, then}, index, count, anotherItem), "step");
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
            << 150 << Then::StartOver << "Each slide stays for 2 minutes 30 seconds, then it starts over";
        QTest::newRow("an hour") << 3600 << Then::StartOver << "Each slide stays for 60 minutes, then it starts over";
    }

    void theSettingReadsAsASentence()
    {
        QFETCH(int, seconds);
        QFETCH(Then, then);
        QTEST(advanceText({seconds, then}), "text");
    }
};

QTEST_GUILESS_MAIN(SlideAdvanceTest)
#include "tst_slideadvance.moc"
