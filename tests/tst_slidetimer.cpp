#include "live/commands.h"
#include "live/livestate.h"
#include "live/slidetimer.h"
#include "slidedecks.h"

#include <QSignalSpy>
#include <QtTest>

#include <memory>

using namespace visualis;
using namespace visualis::testdecks;
using Then = SlideAdvance::Then;

namespace {

constexpr SlideAdvance kStay{10, Then::Stay};
constexpr SlideAdvance kLoop{10, Then::StartOver};
constexpr SlideAdvance kOn{10, Then::NextItem};

} // namespace

// Tests how a slide timer runs (#377), on a real LiveState with the test's own clock. tst_slideadvance
// tests which step comes next, and what it shows.
class SlideTimerTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_now = 1000;
        m_patternUp = false;
        m_live = std::make_unique<LiveState>();
        start();
    }

    void eachSlideStaysForItsFullTime()
    {
        open({textDeck(3, kStay)});
        QVERIFY(m_live->goToItem(0));
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:10"));
        pass(9999);
        QCOMPARE(m_live->slideIndex(), 0);
        pass(1);
        QCOMPARE(m_live->slideIndex(), 1);
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:10"));
        pass(10'000);
        QCOMPARE(m_live->slideIndex(), 2);
        // Then the last slide stays on screen.
        QVERIFY(!m_timer->active());
        QCOMPARE(m_timer->text(), QString());
        QVERIFY(!m_timer->toggle());
        pass(60'000);
        QCOMPARE(m_live->slideIndex(), 2);
    }

    void anItemWithNoSlideTimerNeverMoves()
    {
        open({textDeck(3, std::nullopt), textDeck(3, kLoop)});
        QSignalSpy changed(m_timer.get(), &SlideTimer::changed);
        QVERIFY(m_live->goToItem(0));
        pass(kMaxAdvanceSeconds * 2000LL);
        QCOMPARE(m_live->slideIndex(), 0);
        QVERIFY(!m_timer->active());
        QVERIFY(!m_timer->toggle());
        QCOMPARE(changed.count(), 0);
        QVERIFY(m_live->show(liveItemFromLibrary(), 0));
        pass(60'000);
        QCOMPARE(m_live->slideIndex(), 0);
    }

    void itStartsOverAfterTheLastSlide()
    {
        open({textDeck(2, kLoop), textDeck(1, std::nullopt)});
        QVERIFY(m_live->goToItem(0, 1));
        QCOMPARE(m_timer->text(), QStringLiteral("Starts over in 0:10"));
        pass(10'000);
        QCOMPARE(m_live->itemIndex(), 0);
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:10"));
    }

    void startOverWithOneSlideDoesNothing()
    {
        open({textDeck(1, kLoop)});
        QVERIFY(m_live->goToItem(0));
        QSignalSpy wentLive(m_live.get(), &LiveState::slideWentLive);
        QVERIFY(!m_timer->active());
        pass(60'000);
        QCOMPARE(wentLive.count(), 0);
    }

    // The next item moves on only if it has its own timer. A header has no slides, so Next skips it.
    void twoItemsHandOverToEachOther()
    {
        open({textDeck(2, kOn), textDeck(0, std::nullopt), textDeck(1, SlideAdvance{5, Then::NextItem}),
              textDeck(2, std::nullopt)});
        QVERIFY(m_live->goToItem(0, 1));
        QCOMPARE(m_timer->text(), QStringLiteral("Next item in 0:10"));
        pass(10'000);
        QCOMPARE(m_live->itemIndex(), 2);
        QCOMPARE(m_timer->text(), QStringLiteral("Next item in 0:05"));
        pass(5000);
        QCOMPARE(m_live->itemIndex(), 3);
        QVERIFY(!m_timer->active());
        pass(60'000);
        QCOMPARE(m_live->itemIndex(), 3);
        QCOMPARE(m_live->slideIndex(), 0);
    }

    void nextItemStaysAtTheEndOfTheService()
    {
        open({textDeck(2, kOn)});
        QVERIFY(m_live->goToItem(0, 1));
        QVERIFY(!m_timer->active());
        pass(60'000);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // Any slide the operator takes live gets its full time, even one taken live 10 ms before the step.
    void theOperatorsSlideGetsItsFullTime()
    {
        open({textDeck(4, kStay)});
        QVERIFY(m_live->goToItem(0));
        pass(9990);
        QVERIFY(m_live->next());
        pass(10);
        QCOMPARE(m_live->slideIndex(), 1);
        pass(9980);
        QCOMPARE(m_live->slideIndex(), 1);
        QVERIFY(m_live->goToSlide(1));   // the same slide again
        pass(9999);
        QCOMPARE(m_live->slideIndex(), 1);
        pass(1);
        QCOMPARE(m_live->slideIndex(), 2);
    }

    // A step would uncover the screen, so it waits (decision 4). Then the slide gets its full time.
    void itWaitsWhileTheOperatorHidesSomething_data()
    {
        QTest::addColumn<std::function<void()>>("hide");
        QTest::addColumn<std::function<void()>>("showAgain");
        const auto black = [this] { m_live->goToBlack(); };
        QTest::newRow("black") << std::function<void()>(black) << std::function<void()>(black);
        const auto logo = [this] {
            m_live->setLogo(QUuid::createUuid());
            m_live->goToLogo();
        };
        QTest::newRow("logo") << std::function<void()>(logo) << std::function<void()>([this] { m_live->goToLogo(); });
        QTest::newRow("background") << std::function<void()>([this] { m_live->clearBackground(); })
                                    << std::function<void()>([this] { m_live->showBackground(); });
        QTest::newRow("faded background") << std::function<void()>([this] { m_live->fadeBackground(); })
                                          << std::function<void()>([this] { m_live->fadeBackground(); });
        QTest::newRow("test pattern") << std::function<void()>([this] { setPatternUp(true); })
                                      << std::function<void()>([this] { setPatternUp(false); });
    }

    void itWaitsWhileTheOperatorHidesSomething()
    {
        QFETCH(std::function<void()>, hide);
        QFETCH(std::function<void()>, showAgain);
        open({textDeck(3, kStay)});
        QVERIFY(m_live->setBackground(*parseBackground("#112233"), {}));
        QVERIFY(m_live->goToItem(0));
        pass(9000);
        hide();
        QCOMPARE(m_timer->text(), QStringLiteral("Waiting"));
        QVERIFY(m_timer->active());
        QVERIFY(!m_timer->paused());
        pass(60'000);
        QCOMPARE(m_live->slideIndex(), 0);
        showAgain();
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:10"));
        pass(9999);
        QCOMPARE(m_live->slideIndex(), 0);
        pass(1);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // Only a slide shows cleared text and a cleared lower third again.
    void itWaitsWhileTheTextOrTheLowerThirdIsCleared_data()
    {
        QTest::addColumn<bool>("lowerThird");
        QTest::addColumn<bool>("all");
        QTest::newRow("text") << false << false;
        QTest::newRow("lower third") << true << false;
        QTest::newRow("all, text") << false << true;
        QTest::newRow("all, lower third") << true << true;
    }

    void itWaitsWhileTheTextOrTheLowerThirdIsCleared()
    {
        QFETCH(bool, lowerThird);
        QFETCH(bool, all);
        open({lowerThird ? lowerThirdDeck(3, kStay) : textDeck(3, kStay)});
        QVERIFY(m_live->goToItem(0));
        if (all)
            m_live->clearAll();
        else if (lowerThird)
            m_live->clearLowerThird();
        else
            m_live->clearText();
        QCOMPARE(m_timer->text(), QStringLiteral("Waiting"));
        pass(60'000);
        QCOMPARE(m_live->slideIndex(), 0);
        QVERIFY(lowerThird ? m_live->lowerThirdCleared() : m_live->textCleared());
        QVERIFY(m_live->next());
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:10"));
        pass(10'000);
        QCOMPARE(m_live->slideIndex(), 2);
    }

    // A prop (#376) isn't part of the slide, so taking one off doesn't count as a clear to wait for.
    void aPropNeitherHoldsItUpNorStartsIt()
    {
        const Prop hello{.id = QUuid::createUuid(), .name = "Hello", .text = "Hello"};
        m_live->props()->setSaved({hello});
        open({textDeck(3, kStay)});
        QVERIFY(m_live->goToItem(0));
        m_live->props()->toggle(hello.id);
        m_live->props()->clear();
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:10"));
        m_live->clearText();
        m_live->props()->toggle(hello.id);
        QCOMPARE(m_timer->text(), QStringLiteral("Waiting"));
    }

    // Clear All also clears a lower third that isn't there, and only a lower-third slide shows that layer
    // again. An announcement deck taken live after that still runs, and the layers stay cleared.
    void aLayerClearedBeforeTheSlideWentLiveDoesntHoldItUp()
    {
        open({textDeck(3, kLoop)});
        m_live->clearAll();
        QVERIFY(m_live->goToItem(0));
        QVERIFY(m_live->backgroundCleared());
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:10"));
        for (const int slide : {1, 2, 0}) {
            pass(10'000);
            QCOMPARE(m_live->slideIndex(), slide);
        }
        QVERIFY(m_live->backgroundCleared());
        QVERIFY(m_live->lowerThirdCleared());

        // After the layer is shown and cleared again, it does.
        m_live->showBackground();
        m_live->clearBackground();
        QCOMPARE(m_timer->text(), QStringLiteral("Waiting"));
    }

    // A macro (#428) sends one signal at its end. The timer treats the order of its steps as if the commands
    // ran one by one.
    void aMacrosStepsMeanTheSameAsTheCommands_data()
    {
        QTest::addColumn<QList<MacroStep>>("steps");
        QTest::addColumn<QString>("text");
        const QString runs = QStringLiteral("Next slide in 0:10"), waits = QStringLiteral("Waiting");
        QTest::newRow("cleared after the slide") << QList<MacroStep>{{"goto_item", 0}, {"clear_background"}} << waits;
        QTest::newRow("cleared before the slide") << QList<MacroStep>{{"clear_background"}, {"goto_item", 0}} << runs;
        QTest::newRow("shown and cleared again")
            << QList<MacroStep>{{"clear_background"}, {"goto_item", 0}, {"show_background"}, {"clear_background"}} << waits;
        QTest::newRow("cleared, then the next slide")
            << QList<MacroStep>{{"goto_item", 0}, {"clear_background"}, {"next_slide"}} << runs;
        QTest::newRow("everything cleared last") << QList<MacroStep>{{"goto_item", 0}, {"clear_all"}} << waits;
    }

    void aMacrosStepsMeanTheSameAsTheCommands()
    {
        QFETCH(QList<MacroStep>, steps);
        QFETCH(QString, text);
        for (const bool asMacro : {false, true}) {
            init();   // a new live state
            open({textDeck(3, kLoop)});
            if (asMacro) {
                runMacro(*m_live, Macro{.id = QUuid::createUuid(), .name = "Loop", .steps = steps});
            } else {
                for (const MacroStep &step : steps)
                    runCommand(*m_live, step.command, step.argument);
            }
            QVERIFY2(m_timer->text() == text, qPrintable(QStringLiteral("%1: %2").arg(asMacro ? "macro" : "one by one", m_timer->text())));
        }
    }

    // A new own time (#602) and a clear can arrive in one update. The slide waits, then gets its full new time.
    void aNewOwnTimeAndAClearInOneUpdate()
    {
        LiveItem item = textDeck(3, kStay);
        open({item});
        QVERIFY(m_live->setBackground(*parseBackground("#112233"), {}));
        QVERIFY(m_live->goToItem(0));
        pass(6000);
        {
            const LiveState::Batch batch(*m_live);
            setOwn(item, 0, 20);
            m_live->updateRunSettings(*item.source);
            m_live->clearBackground();
        }
        QCOMPARE(m_timer->text(), QStringLiteral("Waiting"));
        pass(60'000);
        QCOMPARE(m_live->slideIndex(), 0);
        m_live->showBackground();
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:20"));

        // A macro that clears and then goes to a slide starts that slide's own time.
        setOwn(item, 1, 5);
        m_live->updateRunSettings(*item.source);
        runMacro(*m_live, Macro{.id = QUuid::createUuid(), .name = "On", .steps = {{"clear_background"}, {"next_slide"}}});
        QCOMPARE(m_live->slideIndex(), 1);
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:05"));
    }

    // The timer's own step runs the next slide's macro (#604). If that macro clears something, it counts as cleared
    // after the slide went live, so the timer waits until the slide shows again.
    void aSlidesMacroRunsAtTheTimersStep()
    {
        const Macro quiet{.id = QUuid::createUuid(), .name = "Quiet", .steps = {{"clear_text"}}};
        LiveItem item = textDeck(3, kStay);
        overrides::setSlideMacro(item.source->overrides, keyOf(item, 1), overrides::NamedRef{quiet.id, quiet.name});
        m_live->setMacros({quiet});
        open({item});
        QVERIFY(m_live->goToItem(0));
        pass(10'000);
        QCOMPARE(m_live->slideIndex(), 1);
        QVERIFY(m_live->textCleared());
        QCOMPARE(m_timer->text(), QStringLiteral("Waiting"));
        pass(60'000);
        QCOMPARE(m_live->slideIndex(), 1);
        QVERIFY(m_live->goToSlide(1));   // shows the text again and doesn't run the macro
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:10"));
    }

    // Leaving the item ends its pause, even when the macro comes back to it.
    void aMacroThatLeavesAPausedItemStartsItAgain()
    {
        open({textDeck(2, kLoop), textDeck(1, std::nullopt)});
        QVERIFY(m_live->goToItem(0));
        QVERIFY(m_timer->toggle());
        QCOMPARE(m_timer->text(), QStringLiteral("Paused"));
        runMacro(*m_live, Macro{.id = QUuid::createUuid(), .name = "Same Item", .steps = {{"next_slide"}, {"goto_item", 0}}});
        QCOMPARE(m_timer->text(), QStringLiteral("Paused"));
        runMacro(*m_live, Macro{.id = QUuid::createUuid(), .name = "Away", .steps = {{"goto_item", 1}, {"goto_item", 0}}});
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:10"));
    }

    // The timer waits for a layer that the step would show again, whenever the operator cleared it.
    void aStepNeverBringsAClearedLayerBack_data()
    {
        QTest::addColumn<LiveItem>("item");
        QTest::addColumn<LiveItem>("after");
        LiveItem mixed = textDeck(2, kStay);
        mixed.slides[1].background = color("#445566");
        QTest::newRow("a background in the item") << mixed << textDeck(1, std::nullopt);
        QTest::newRow("a lower third in the next item") << textDeck(1, kOn) << lowerThirdDeck(1, std::nullopt);
        QTest::newRow("a background in the next item") << textDeck(1, kOn) << mediaDeck(1, std::nullopt);
        LiveItem noBackground = mediaDeck(1, kOn);
        noBackground.slides[0].background.reset();
        QTest::newRow("text in the next item") << noBackground << textDeck(1, std::nullopt);
    }

    void aStepNeverBringsAClearedLayerBack()
    {
        QFETCH(LiveItem, item);
        QFETCH(LiveItem, after);
        open({item, after});
        m_live->clearAll();
        QVERIFY(m_live->goToItem(0));
        QCOMPARE(m_timer->text(), QStringLiteral("Waiting"));
        pass(60'000);
        QCOMPARE(m_live->itemIndex(), 0);
        QCOMPARE(m_live->slideIndex(), 0);
    }

    void startingOverNeverBringsAClearedBackgroundBack()
    {
        LiveItem loop = textDeck(2, kLoop);
        loop.slides[0].background = color("#445566");
        open({loop});
        QVERIFY(m_live->goToItem(0));
        m_live->clearBackground();
        QVERIFY(m_live->goToSlide(1));
        QVERIFY(m_live->backgroundCleared());
        QCOMPARE(m_timer->text(), QStringLiteral("Waiting"));
        pass(60'000);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // The operator picks None while the loop runs. The service's default doesn't return by itself.
    void noneStaysNoneWhileItRuns()
    {
        m_live->setService(m_service, {textDeck(2, kLoop)}, *parseBackground("#112233"));
        QVERIFY(m_live->goToItem(0));
        QCOMPARE(m_live->backgroundId(), QStringLiteral("#112233"));
        QVERIFY(m_live->pickBackground({}));
        for (const int slide : {1, 0, 1}) {
            pass(10'000);
            QCOMPARE(m_live->slideIndex(), slide);
            QCOMPARE(m_live->backgroundId(), QString());
        }
    }

    // If the service got a default after Clear All, no step shows that default either.
    void startingOverNeverBringsTheDefaultBackgroundOn_data()
    {
        QTest::addColumn<bool>("lowerThirdLast");   // a lower third doesn't take the default
        QTest::newRow("a default set later") << false;
        QTest::newRow("from a lower third to text") << true;
    }

    void startingOverNeverBringsTheDefaultBackgroundOn()
    {
        QFETCH(bool, lowerThirdLast);
        const BackgroundRef byDefault = *parseBackground("#112233");
        LiveItem loop = textDeck(2, kLoop);
        if (lowerThirdLast)
            makeLowerThird(loop.slides[1]);
        m_live->setService(m_service, {loop}, lowerThirdLast ? byDefault : BackgroundRef());
        m_live->clearBackground();
        QVERIFY(m_live->goToItem(0, 1));
        m_live->setService(m_service, {loop}, byDefault);
        QCOMPARE(m_timer->text(), QStringLiteral("Starts over in 0:10"));
        pass(10'000);
        QCOMPARE(m_live->slideIndex(), 0);
        QVERIFY(m_live->backgroundCleared());
        QCOMPARE(m_live->backgroundId(), QString());
    }

    void onePressStopsItAndAnotherGivesTheSlideItsFullTime()
    {
        open({textDeck(3, kStay)});
        QVERIFY(m_live->goToItem(0));
        pass(9000);
        QVERIFY(m_timer->toggle());
        QVERIFY(m_timer->paused());
        QCOMPARE(m_timer->text(), QStringLiteral("Paused"));
        pass(60'000);
        QCOMPARE(m_live->slideIndex(), 0);
        m_live->goToBlack();
        QCOMPARE(m_timer->text(), QStringLiteral("Paused"));
        m_live->goToBlack();
        QVERIFY(m_timer->toggle());
        QVERIFY(!m_timer->paused());
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:10"));
        pass(10'000);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // Next and Previous inside the item leave the timer paused. A slide of another item ends the pause.
    void aPauseLastsForTheItem()
    {
        open({textDeck(4, kStay), textDeck(2, kStay)});
        QVERIFY(m_live->goToItem(0));
        QVERIFY(m_timer->toggle());
        QVERIFY(m_live->next());
        QVERIFY(m_live->next());
        QVERIFY(m_live->previous());
        QVERIFY(m_timer->paused());
        pass(60'000);
        QCOMPARE(m_live->slideIndex(), 1);
        QVERIFY(m_live->goToItem(1));
        QVERIFY(!m_timer->paused());
        pass(10'000);
        QCOMPARE(m_live->slideIndex(), 1);
        QVERIFY(m_live->goToItem(0));
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:10"));
    }

    void afterACrashTheItemComesBackPaused()
    {
        const LiveItem item = textDeck(4, kStay);
        QVERIFY(m_live->restore(item, 1, false, {}, m_service));
        start();   // the app creates it after the recovery
        open({item});
        QVERIFY(m_timer->active());
        QVERIFY(m_timer->paused());
        QCOMPARE(m_timer->text(), QStringLiteral("Paused"));
        pass(60'000);
        QCOMPARE(m_live->slideIndex(), 1);
        QVERIFY(m_timer->toggle());
        pass(9999);
        QCOMPARE(m_live->slideIndex(), 1);
        pass(1);
        QCOMPARE(m_live->slideIndex(), 2);
    }

    void aSlideTakenLiveAfterACrashStartsIt()
    {
        const LiveItem item = textDeck(4, kStay);
        QVERIFY(m_live->restore(item, 1, false, {}, m_service));
        QVERIFY(m_timer->paused());
        QVERIFY(m_live->next());
        QVERIFY(!m_timer->paused());
        pass(10'000);
        QCOMPARE(m_live->slideIndex(), 3);
    }

    // The app was busy, or the timer fired late.
    void aLateTimerStepsOnce()
    {
        open({textDeck(5, kStay)});
        QVERIFY(m_live->goToItem(0));
        QSignalSpy wentLive(m_live.get(), &LiveState::slideWentLive);
        pass(35'000);
        m_timer->stepIfDue();
        QCOMPARE(m_live->slideIndex(), 1);
        QCOMPARE(wentLive.count(), 1);
        pass(9999);
        QCOMPARE(m_live->slideIndex(), 1);
        pass(1);
        QCOMPARE(m_live->slideIndex(), 2);
    }

    void aNewSettingAppliesAtOnceAndGivesTheFullTime()
    {
        LiveItem item = textDeck(3, std::nullopt);
        open({item});
        QVERIFY(m_live->goToItem(0));
        pass(60'000);
        QSignalSpy wentLive(m_live.get(), &LiveState::slideWentLive);
        const auto set = [&](const std::optional<SlideAdvance> &advance) {
            overrides::setSlideAdvance(item.source->overrides, advance);
            m_live->updateRunSettings(*item.source);
        };
        set(kStay);   // turned on for the item that's live
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:10"));
        pass(9000);
        set(SlideAdvance{20, Then::Stay});
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:20"));
        pass(19'000);
        set(SlideAdvance{20, Then::StartOver});
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:20"));
        set(std::nullopt);
        QVERIFY(!m_timer->active());
        pass(60'000);
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(wentLive.count(), 0);

        // A pause continues when the timer gets a new time, and ends when the paused timer is removed.
        set(kStay);
        QVERIFY(m_timer->toggle());
        set(kLoop);
        QVERIFY(m_timer->paused());
        set(std::nullopt);
        set(kLoop);
        QVERIFY(!m_timer->paused());
    }

    // One slide can stay longer or shorter than the item's others (#602).
    void aSlideStaysForItsOwnTime()
    {
        LiveItem loop = textDeck(3, kLoop);
        setOwn(loop, 0, 20);
        setOwn(loop, 2, 4);
        open({loop});
        QVERIFY(m_live->goToItem(0));
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:20"));
        pass(19'999);
        QCOMPARE(m_live->slideIndex(), 0);
        pass(1);
        QCOMPARE(m_live->slideIndex(), 1);
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:10"));
        pass(10'000);
        QCOMPARE(m_live->slideIndex(), 2);
        QCOMPARE(m_timer->text(), QStringLiteral("Starts over in 0:04"));
        pass(4000);
        QCOMPARE(m_live->slideIndex(), 0);
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:20"));
    }

    void theLastSlidesOwnTimeLeadsToTheNextItem()
    {
        LiveItem first = textDeck(1, kOn);
        setOwn(first, 0, 20);
        LiveItem second = textDeck(2, kStay);
        setOwn(second, 0, 3);
        open({first, second});
        QVERIFY(m_live->goToItem(0));
        QCOMPARE(m_timer->text(), QStringLiteral("Next item in 0:20"));
        pass(20'000);
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:03"));
    }

    // An item without a timer never advances, even if a slide has its own time.
    void anOwnTimeWithNoSlideTimerDoesNothing()
    {
        LiveItem item = textDeck(2, std::nullopt);
        item.source->overrides["advance"] = QJsonObject{{"slides", QJsonObject{{keyOf(item, 0), 5}}}};
        open({item});
        QVERIFY(m_live->goToItem(0));
        QVERIFY(!m_timer->active());
        pass(60'000);
        QCOMPARE(m_live->slideIndex(), 0);
    }

    // A song's group that comes twice in the arrangement has one time.
    void aRepeatedGroupsSlideHasTheSameOwnTimeEachTime()
    {
        LiveItem song = textDeck(3, kStay);
        song.slides << song.slides[0] << textDeck(1).slides[0];
        setOwn(song, 0, 20);
        open({song});
        QVERIFY(m_live->goToItem(0));
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:20"));
        QVERIFY(m_live->goToSlide(3));
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:20"));
        QVERIFY(m_live->goToSlide(2));
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:10"));
    }

    void anOwnTimeStartsAgainInFullAfterAPauseOrAClear()
    {
        LiveItem item = textDeck(2, kStay);
        setOwn(item, 0, 20);
        open({item});
        QVERIFY(m_live->setBackground(*parseBackground("#112233"), {}));
        QVERIFY(m_live->goToItem(0));
        pass(15'000);
        QVERIFY(m_timer->toggle());
        QCOMPARE(m_timer->text(), QStringLiteral("Paused"));
        pass(60'000);
        QVERIFY(m_timer->toggle());
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:20"));
        pass(15'000);
        m_live->goToBlack();
        QCOMPARE(m_timer->text(), QStringLiteral("Waiting"));
        pass(60'000);
        m_live->goToBlack();
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:20"));
        m_live->clearBackground();
        QCOMPARE(m_timer->text(), QStringLiteral("Waiting"));
        pass(60'000);
        QCOMPARE(m_live->slideIndex(), 0);
        m_live->showBackground();
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:20"));
        pass(20'000);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // Changing the live slide's own time restarts its countdown. Changing another slide's time doesn't.
    void aNewOwnTimeRestartsOnlyTheLiveSlide()
    {
        LiveItem item = textDeck(3, kStay);
        open({item});
        QVERIFY(m_live->goToItem(0));
        const auto set = [&](int slide, std::optional<int> seconds) {
            setOwn(item, slide, seconds);
            m_live->updateRunSettings(*item.source);
        };
        pass(6000);
        set(1, 30);
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:04"));
        set(1, std::nullopt);
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:04"));
        set(0, 20);
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:20"));
        pass(6000);
        set(0, 20);   // the same time again
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:14"));
        set(0, std::nullopt);
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:10"));

        QVERIFY(m_timer->toggle());
        set(0, 20);
        QCOMPARE(m_timer->text(), QStringLiteral("Paused"));
    }

    void anEditThatKeepsTheSlideKeepsItsTime()
    {
        LiveItem item = textDeck(3, kStay);
        open({item});
        QVERIFY(m_live->goToItem(0));
        pass(6000);
        item.slides[0].content->regions["main"].text = QStringLiteral("Edited");
        item.slides[2].content->regions["main"].text = QStringLiteral("Edited too");
        QVERIFY(m_live->update(item));
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:04"));
        LiveItem heldBack = item;   // its song is gone, so the copy on screen stays
        heldBack.slides.clear();
        QVERIFY(m_live->update(heldBack));
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:04"));
        pass(4000);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    void anEditThatReplacesTheSlideGivesTheNewOneItsFullTime()
    {
        LiveItem item = textDeck(4, kStay);
        open({item});
        QVERIFY(m_live->goToItem(0, 1));
        pass(6000);
        item.slides.removeAt(1);
        QVERIFY(m_live->update(item));
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:10"));
    }

    void anItemCutToOneSlideStopsStartingOver()
    {
        LiveItem item = textDeck(2, kLoop);
        open({item});
        QVERIFY(m_live->goToItem(0));
        QVERIFY(m_timer->active());
        item.slides.removeLast();
        QVERIFY(m_live->update(item));
        QVERIFY(!m_timer->active());
        pass(60'000);
        QCOMPARE(m_live->slideCount(), 1);
    }

    // The live item's slides still show, and Next still moves through them. The timer does the same.
    void anItemRemovedOrLeftBehindFinishesAndStays_data()
    {
        QTest::addColumn<bool>("anotherService");
        QTest::newRow("removed from the service") << false;
        QTest::newRow("another service opened") << true;
    }

    void anItemRemovedOrLeftBehindFinishesAndStays()
    {
        QFETCH(bool, anotherService);
        const LiveItem after = textDeck(2, std::nullopt);
        open({textDeck(2, kOn), after});
        QVERIFY(m_live->goToItem(0));
        pass(6000);
        if (anotherService)
            m_service = QUuid::createUuid();
        open({after});
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:04"));
        pass(4000);
        QCOMPARE(m_live->slideIndex(), 1);
        QVERIFY(!m_timer->active());
        pass(60'000);
        QCOMPARE(m_live->itemIndex(), -1);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // A run that has ended stays ended. If an edit gives the last slide somewhere to go, that waits for the
    // operator.
    void anEditNeverStartsARunThatHasEnded_data()
    {
        QTest::addColumn<QList<LiveItem>>("before");
        QTest::addColumn<QList<LiveItem>>("after");
        const LiveItem on = textDeck(2, kOn), other = textDeck(2);
        QTest::newRow("an item added after the last one") << QList{on} << QList{on, other};
        QTest::newRow("a reorder puts an item after it") << QList{other, on} << QList{on, other};
        LiveItem stay = textDeck(3, kStay), shorter = stay;
        shorter.slides.removeLast();
        QTest::newRow("a slide added after the last one") << QList{shorter} << QList{stay};
        LiveItem loop = textDeck(2, kLoop), single = loop;
        single.slides.removeLast();
        QTest::newRow("a second slide to start over with") << QList{single} << QList{loop};
    }

    void anEditNeverStartsARunThatHasEnded()
    {
        QFETCH(QList<LiveItem>, before);
        QFETCH(QList<LiveItem>, after);
        open(before);
        const int item = int(before.size()) - 1, last = int(before[item].slides.size()) - 1;
        QVERIFY(m_live->goToItem(item, last));
        QVERIFY(!m_timer->active());
        const QUuid id = m_live->itemId();
        open(after);
        QVERIFY(m_timer->active());
        QVERIFY(m_timer->paused());
        QCOMPARE(m_timer->text(), QStringLiteral("Paused"));
        pass(60'000);
        QCOMPARE(m_live->itemId(), id);
        QCOMPARE(m_live->slideIndex(), last);

        QVERIFY(m_timer->toggle());
        QVERIFY(!m_timer->paused());
        pass(10'000);
        QVERIFY(m_live->itemId() != id || m_live->slideIndex() != last);
    }

    // An edit can also remove the ended slide and leave a slide with its own time (#602) live. That isn't a new
    // setting, but a change to the item's timer in the same edit is.
    void anEditThatReplacesTheEndedSlideStartsOnlyWithANewSetting()
    {
        LiveItem before = textDeck(3, kStay);
        setOwn(before, 1, 20);
        LiveItem after = before;
        after.slides[2] = textDeck(1).slides[0];   // of another group, so the slide before it goes live
        for (const bool newSetting : {false, true}) {
            open({before});
            QVERIFY(m_live->goToItem(0, 2));
            QVERIFY(!m_timer->active());
            if (newSetting)
                overrides::setSlideAdvance(after.source->overrides, SlideAdvance{8, Then::Stay});
            open({after});
            QCOMPARE(m_live->slideIndex(), 1);
            QCOMPARE(m_timer->text(), newSetting ? QStringLiteral("Next slide in 0:20") : QStringLiteral("Paused"));
        }
    }

    void otherEditsAfterTheEndMoveNothing()
    {
        LiveItem item = textDeck(2, kOn);
        open({item});
        QVERIFY(m_live->goToItem(0, 1));
        item.source->title = item.song.title = QStringLiteral("Renamed");
        open({item});
        item.tmpl.name = QStringLiteral("Another template");
        QVERIFY(m_live->update(item));
        QVERIFY(!m_timer->active());
        pass(60'000);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // Previous from the last slide, or a new setting, starts it again.
    void theOperatorStartsARunThatHasEnded()
    {
        LiveItem item = textDeck(2, kStay);
        open({item});
        QVERIFY(m_live->goToItem(0, 1));
        QVERIFY(!m_timer->active());
        QVERIFY(m_live->previous());
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:10"));
        pass(10'000);
        QCOMPARE(m_live->slideIndex(), 1);
        QVERIFY(!m_timer->active());
        overrides::setSlideAdvance(item.source->overrides, kLoop);
        m_live->updateRunSettings(*item.source);
        QCOMPARE(m_timer->text(), QStringLiteral("Starts over in 0:10"));
    }

    // The countdown rounds up, and notifies the views only when the text changes.
    void theCountdownReadsAsTheOperatorSeesIt()
    {
        open({textDeck(2, SlideAdvance{90, Then::Stay})});
        QVERIFY(m_live->goToItem(0));
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 1:30"));
        QSignalSpy changed(m_timer.get(), &SlideTimer::changed);
        m_timer->update();
        QCOMPARE(changed.count(), 0);
        pass(1);
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 1:30"));
        pass(83'000);
        QCOMPARE(m_timer->text(), QStringLiteral("Next slide in 0:07"));
    }

    // Every other test uses the test's clock. This one shows that the timers run by themselves.
    void itMovesOnWithNobodyCallingIt()
    {
        start(awakeMs);
        open({textDeck(2, SlideAdvance{1, Then::Stay})});
        QVERIFY(m_live->goToItem(0));
        QTRY_COMPARE(m_live->slideIndex(), 1);
        QVERIFY(!m_timer->active());
    }

private:
    void start(std::function<qint64()> clock = {})
    {
        m_timer = std::make_unique<SlideTimer>(m_live.get(), [this] { return m_patternUp; });
        m_timer->setClock(clock ? std::move(clock) : [this] { return m_now; });
    }
    void open(const QList<LiveItem> &items) { m_live->setService(m_service, items); }
    // Time passes, and then the timer fires if it is due.
    void pass(qint64 ms)
    {
        m_now += ms;
        m_timer->stepIfDue();
    }
    static QString keyOf(const LiveItem &item, int slide)
    {
        const SongSlide &s = item.slides[slide].slide;
        return slideKey(s.groupId, s.indexInGroup);
    }
    static void setOwn(LiveItem &item, int slide, std::optional<int> seconds)
    {
        overrides::setOwnSlideSeconds(item.source->overrides, keyOf(item, slide), seconds);
    }
    void setPatternUp(bool up)
    {
        m_patternUp = up;
        m_timer->update();
    }
    static LiveItem liveItemFromLibrary()
    {
        LiveItem item = textDeck(2, std::nullopt);
        item.source.reset();
        return item;
    }

    qint64 m_now = 0;
    bool m_patternUp = false;
    QUuid m_service = QUuid::createUuid();
    std::unique_ptr<LiveState> m_live;
    std::unique_ptr<SlideTimer> m_timer;
};

QTEST_GUILESS_MAIN(SlideTimerTest)
#include "tst_slidetimer.moc"
