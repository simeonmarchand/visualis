#include "live/commands.h"
#include "live/livestate.h"
#include "live/macro.h"
#include "slidedecks.h"
#include "song/slidelist.h"

#include <QSignalSpy>
#include <QtTest>

#include <functional>

using namespace visualis;
using namespace visualis::testdecks;

namespace {

using Act = std::function<void(LiveState &)>;

const QString kByMacro = QStringLiteral("#112233");

Macro macro(const QList<MacroStep> &steps)
{
    return Macro{.id = QUuid::createUuid(), .name = "Sermon Start", .steps = steps};
}

QString text(const QUuid &id)
{
    return id.toString(QUuid::WithoutBraces);
}

// Makes slide `slide` of `item` run `macro`.
void choose(LiveItem &item, int slide, const Macro &macro)
{
    const SongSlide &s = item.slides[slide].slide;
    overrides::setSlideMacro(item.source->overrides, slideKey(s.groupId, s.indexInGroup),
                             overrides::NamedRef{macro.id, macro.name});
}

} // namespace

// Tests when a slide of a service item runs its macro (#604), and which changes the outputs get.
class SlideMacroTest : public QObject
{
    Q_OBJECT

private slots:
    void aSlideTakenLiveRunsItsMacro_data()
    {
        QTest::addColumn<int>("fromSlide");   // of the first item, or -1 for nothing live
        QTest::addColumn<int>("item");        // where the slide with the macro is
        QTest::addColumn<int>("slide");
        QTest::addColumn<Act>("take");

        QTest::newRow("a click") << 0 << 0 << 1 << Act([](LiveState &live) { live.goToSlide(1); });
        QTest::newRow("a click in another item") << 0 << 1 << 1 << Act([](LiveState &live) { live.goToItem(1, 1); });
        QTest::newRow("Next") << 0 << 0 << 1 << Act([](LiveState &live) { runCommand(live, "next_slide"); });
        QTest::newRow("Next into another item") << 2 << 1 << 0 << Act([](LiveState &live) { live.next(); });
        QTest::newRow("Next that starts the service") << -1 << 0 << 0 << Act([](LiveState &live) { live.next(); });
        QTest::newRow("Previous") << 2 << 0 << 1 << Act([](LiveState &live) { runCommand(live, "prev_slide"); });
        QTest::newRow("Go to Item") << 0 << 1 << 0 << Act([](LiveState &live) { runCommand(live, "goto_item", 1); });
        QTest::newRow("Go to Slide") << 0 << 0 << 2 << Act([](LiveState &live) { runCommand(live, "goto_slide", 2); });
        QTest::newRow("the slide timer's step") << 0 << 0 << 1 << Act([](LiveState &live) {
            live.takeAutoStep(SlideAdvance::Then::Stay);
        });
        QTest::newRow("the slide timer starting over") << 2 << 0 << 0 << Act([](LiveState &live) {
            live.takeAutoStep(SlideAdvance::Then::StartOver);
        });
        QTest::newRow("a macro the operator ran") << 0 << 0 << 1 << Act([](LiveState &live) {
            runMacro(live, macro({{"next_slide"}}));
        });
        QTest::newRow("another service's item") << 0 << 1 << 0 << Act([](LiveState &live) {
            live.goToServiceItem(QUuid::createUuid(), live.serviceItems(), {}, 1);
        });
    }

    void aSlideTakenLiveRunsItsMacro()
    {
        QFETCH(int, fromSlide);
        QFETCH(int, item);
        QFETCH(int, slide);
        QFETCH(Act, take);
        const Macro sermon = macro({{"set_background", kByMacro}, {"show_black"}});
        QList<LiveItem> items{textDeck(3), textDeck(2)};
        // The macro's background comes after the slide's own background.
        items[item].slides[slide].background = color("#445566");
        choose(items[item], slide, sermon);
        LiveState live;
        live.setMacros({sermon});
        live.setService(QUuid::createUuid(), items);
        if (fromSlide >= 0)
            QVERIFY(live.goToItem(0, fromSlide));

        // The outputs start a transition at each changed(), so the slide and its macro must be one change.
        QStringList heard;
        connect(&live, &LiveState::changed, this, [&] {
            heard << QStringLiteral("changed %1 %2 %3 %4").arg(live.itemIndex()).arg(live.slideIndex())
                         .arg(live.backgroundId()).arg(live.cover() == LiveState::Cover::Black ? "black" : "open");
        });
        connect(&live, &LiveState::slideWentLive, this, [&] { heard << "slideWentLive"; });
        QSignalSpy ran(&live, &LiveState::slideMacroRan);
        take(live);
        QCOMPARE(heard, (QStringList{QStringLiteral("changed %1 %2 %3 black").arg(item).arg(slide).arg(kByMacro),
                                     "slideWentLive"}));
        QCOMPARE(ran.size(), 1);
        QCOMPARE(ran[0].first(2), (QVariantList{text(sermon.id), true}));
    }

    // Slide 2 of 3 is live. Its macro has run, or was chosen after the slide went live.
    void onlyTakingASlideLiveRunsItsMacro_data()
    {
        QTest::addColumn<Act>("act");
        QTest::newRow("a click on the live slide") << Act([](LiveState &live) { live.goToSlide(1); });
        QTest::newRow("a click on it in the grid") << Act([](LiveState &live) { live.goToItem(0, 1); });
        QTest::newRow("cleared text brought back") << Act([](LiveState &live) {
            live.clearText();
            live.goToSlide(1);
        });
        QTest::newRow("the slide after Clear All") << Act([](LiveState &live) {
            live.clearAll();
            live.goToItem(0, 1);
        });
        QTest::newRow("the slide under black") << Act([](LiveState &live) {
            live.goToBlack();
            live.goToSlide(1);
        });
        QTest::newRow("the macro is chosen for it") << Act([](LiveState &live) {
            const LiveItem item = live.item();
            ServiceItem without = *item.source;
            without.overrides.remove("macros");
            live.updateRunSettings(without);
            live.updateRunSettings(*item.source);
            live.goToSlide(1);
        });
        QTest::newRow("an edit") << Act([](LiveState &live) { live.update(live.item()); });
        QTest::newRow("an edit of the service") << Act([](LiveState &live) {
            live.setService(live.serviceId(), live.serviceItems());
        });
        QTest::newRow("a reload") << Act([](LiveState &live) {
            live.reloadService(live.serviceId(), live.serviceItems(), {});
        });
        QTest::newRow("a click after a reload put a slide before it") << Act([](LiveState &live) {
            QList<LiveItem> items = live.serviceItems();
            LiveSlide first = items[0].slides[0];
            first.slide.groupId = QUuid::createUuid();
            items[0].slides.prepend(first);
            live.reloadService(live.serviceId(), items, {});
            live.goToItem(0, 2);
        });
        QTest::newRow("crash recovery") << Act([](LiveState &live) {
            const LiveItem item = live.item();
            live.restore(item, 0, false, {}, live.serviceId());
            live.restore(item, 1, false, {}, live.serviceId());
            live.goToSlide(1);
        });
        QTest::newRow("a library song") << Act([](LiveState &live) {
            LiveItem song = live.item();
            song.source.reset();
            live.show(song, 1);
            live.goToSlide(0);
            live.goToSlide(1);
        });
    }

    void onlyTakingASlideLiveRunsItsMacro()
    {
        QFETCH(Act, act);
        const Macro sermon = macro({{"set_background", kByMacro}});
        LiveItem item = textDeck(3);
        choose(item, 1, sermon);
        LiveState live;
        live.setMacros({sermon});
        live.setService(QUuid::createUuid(), {item});
        QVERIFY(live.goToItem(0, 1));
        QCOMPARE(live.backgroundId(), kByMacro);
        QVERIFY(live.pickBackground({}));
        QSignalSpy ran(&live, &LiveState::slideMacroRan);
        act(live);
        QCOMPARE(ran.size(), 0);
        QCOMPARE(live.backgroundId(), QString());
    }

    // A repeated section's slides share a key, so they share the macro. Going from one repeat to another is still
    // going to another slide.
    void everyRepeatOfASectionRunsIt_data()
    {
        QTest::addColumn<Act>("take");
        QTest::newRow("a click in the grid") << Act([](LiveState &live) { live.goToItem(0, 2); });
        QTest::newRow("a click") << Act([](LiveState &live) { live.goToSlide(2); });
        QTest::newRow("Go to Group") << Act([](LiveState &live) { runCommand(live, "goto_group", "C"); });
        QTest::newRow("a slide's hot key") << Act([](LiveState &live) {
            const SongSlide &chorus = live.slides()[0].slide;
            live.goToSongSlide({live.song().id, chorus.groupId, chorus.indexInGroup});
        });
    }

    void everyRepeatOfASectionRunsIt()
    {
        QFETCH(Act, take);
        Song song{.id = QUuid::createUuid(), .title = "Song 1"};
        song.groups = {Group{QUuid::createUuid(), "Verse 1", "", {"Line one"}},
                       Group{QUuid::createUuid(), "Chorus", "", {"Line two"}}};
        const QUuid verse = song.groups[0].id, chorus = song.groups[1].id;
        song.arrangements = {Arrangement{QUuid::createUuid(), "Default", {chorus, verse, chorus}, {}}};
        const ServiceItem inService{.id = QUuid::createUuid(), .kind = ServiceItem::Kind::Song, .title = song.title, .ref = song.id};
        LiveItem item = liveItem(inService, song, templateSet({}), {});
        QCOMPARE(item.slides.size(), 3);
        const Macro sermon = macro({{"show_black"}});
        choose(item, 0, sermon);
        LiveState live;
        live.setMacros({sermon});
        live.setService(QUuid::createUuid(), {item});
        QVERIFY(live.goToItem(0));
        QSignalSpy ran(&live, &LiveState::slideMacroRan);
        take(live);
        QCOMPARE(live.slideIndex(), 2);
        QCOMPARE(ran.size(), 1);
        QCOMPARE(live.cover(), LiveState::Cover::Black);
    }

    void itRunsEachTimeTheSlideComesBack()
    {
        const Macro sermon = macro({{"set_background", kByMacro}});
        QList<LiveItem> items{textDeck(2), textDeck(1)};
        choose(items[0], 0, sermon);
        LiveState live;
        live.setMacros({sermon});
        live.setService(QUuid::createUuid(), items);
        QSignalSpy ran(&live, &LiveState::slideMacroRan);
        QVERIFY(live.goToItem(0));
        QCOMPARE(ran.size(), 1);
        QVERIFY(live.next());
        QVERIFY(live.previous());
        QCOMPARE(ran.size(), 2);
        QVERIFY(live.goToItem(1));
        QVERIFY(live.goToItem(0));
        QCOMPARE(ran.size(), 3);
        QCOMPARE(ran[2].first(2), (QVariantList{text(sermon.id), false}));   // the background is up already
    }

    void aMacroThatsGoneDoesNothing()
    {
        LiveItem item = textDeck(2);
        choose(item, 1, macro({{"show_black"}}));
        LiveState live;
        live.setMacros({macro({{"show_black"}})});   // another one
        live.setService(QUuid::createUuid(), {item});
        QVERIFY(live.goToItem(0));
        QSignalSpy changed(&live, &LiveState::changed);
        QSignalSpy wentLive(&live, &LiveState::slideWentLive);
        QSignalSpy ran(&live, &LiveState::slideMacroRan);
        QVERIFY(live.next());
        QCOMPARE(live.slideIndex(), 1);
        QCOMPARE(live.cover(), LiveState::Cover::None);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(wentLive.size(), 1);
        QCOMPARE(ran.size(), 0);
    }

    // When a slide's macro takes another slide live, that slide doesn't run its own macro. Otherwise two slides
    // could run each other's macros forever.
    void aSlidesMacroNeverStartsAnotherSlides()
    {
        const Macro forth = macro({{"goto_slide", 2}, {"set_background", kByMacro}});
        const Macro back = macro({{"goto_slide", 1}, {"show_black"}});
        LiveItem item = textDeck(3);
        choose(item, 1, forth);
        choose(item, 2, back);
        LiveState live;
        live.setMacros({forth, back});
        live.setService(QUuid::createUuid(), {item});
        QVERIFY(live.goToItem(0));
        QSignalSpy changed(&live, &LiveState::changed);
        QSignalSpy wentLive(&live, &LiveState::slideWentLive);
        QSignalSpy ran(&live, &LiveState::slideMacroRan);
        QVERIFY(live.next());
        QCOMPARE(live.slideIndex(), 2);
        QCOMPARE(live.backgroundId(), kByMacro);
        QCOMPARE(live.cover(), LiveState::Cover::None);
        QCOMPARE(ran.size(), 1);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(wentLive.size(), 1);

        // The next slide that the operator takes live runs its macro again.
        QVERIFY(live.previous());
        QCOMPARE(ran.size(), 2);
        QCOMPARE(ran[1][0], text(forth.id));
    }

    void aMacroTheOperatorRunsStartsEachSlidesMacroOnce()
    {
        const Macro one = macro({{"set_background", "#445566"}, {"show_black"}});
        const Macro two = macro({{"set_background", kByMacro}});
        LiveItem item = textDeck(3);
        choose(item, 1, one);
        choose(item, 2, two);
        LiveState live;
        const Macro outer = macro({{"goto_slide", 1}, {"goto_slide", 2}, {"goto_slide", 2}, {"clear_text"}});
        live.setMacros({one, two, outer});
        live.setService(QUuid::createUuid(), {item});
        QVERIFY(live.goToItem(0));
        QSignalSpy changed(&live, &LiveState::changed);
        QSignalSpy ran(&live, &LiveState::slideMacroRan);
        QVERIFY(runCommand(live, "run_macro", text(outer.id)));
        QCOMPARE(ran.size(), 2);
        QCOMPARE(ran[0][0], text(one.id));
        QCOMPARE(ran[1][0], text(two.id));
        QCOMPARE(live.backgroundId(), kByMacro);
        QCOMPARE(live.cover(), LiveState::Cover::None);   // slide 3 took the black off again
        QVERIFY(live.textCleared());
        QCOMPARE(changed.size(), 1);
    }

    // The slide timer compares these two to find what was cleared after the slide went live.
    void aStepCountsAsAfterTheSlide()
    {
        const Macro quiet = macro({{"clear_text"}});
        LiveItem item = textDeck(2);
        choose(item, 1, quiet);
        LiveState live;
        live.setMacros({quiet});
        live.setService(QUuid::createUuid(), {item});
        QVERIFY(live.goToItem(0));
        live.clearText();
        QVERIFY(live.next());
        QVERIFY(live.textCleared());
        QCOMPARE(live.history().text, live.historyAtSlide().text + 1);
    }

    // The operator may have picked None. A slide timer's step doesn't replace None with the service's default, and
    // neither does a slide that the step's macro takes live.
    void anAutomaticStepsMacroLeavesAnEmptyBackgroundEmpty()
    {
        const Macro skip = macro({{"next_slide"}});
        LiveItem item = textDeck(4);
        choose(item, 1, skip);
        LiveState live;
        live.setMacros({skip});
        live.setService(QUuid::createUuid(), {item}, *parseBackground("#445566"));
        QVERIFY(live.goToItem(0));
        QVERIFY(live.pickBackground({}));
        QVERIFY(live.takeAutoStep(SlideAdvance::Then::Stay));
        QCOMPARE(live.slideIndex(), 2);
        QCOMPARE(live.backgroundId(), QString());
        QVERIFY(live.next());
        QCOMPARE(live.backgroundId(), QStringLiteral("#445566"));
    }
};

QTEST_GUILESS_MAIN(SlideMacroTest)
#include "tst_slidemacro.moc"
