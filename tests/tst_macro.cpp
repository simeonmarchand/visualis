#include "live/commands.h"
#include "live/liveitem.h"
#include "live/livestate.h"
#include "live/macro.h"
#include "template/overrides.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

using namespace visualis;

namespace {

QString text(const QUuid &id)
{
    return id.toString(QUuid::WithoutBraces);
}

// Three slides: "one", "two", "three".
LiveItem threeSlides()
{
    Song s;
    s.title = "Three";
    s.groups = {Group{QUuid::createUuid(), "Verse 1", "", {"one", "two", "three"}}};
    s.arrangements = {Arrangement{QUuid::createUuid(), "Default", {s.groups[0].id}, {}}};
    return liveSong(s, {}, templateSet({}), {});
}

Prop words(const QString &name)
{
    return Prop{.id = QUuid::createUuid(), .name = name, .text = name};
}

Macro macro(const QList<MacroStep> &steps)
{
    return Macro{.id = QUuid::createUuid(), .name = "Sermon", .steps = steps};
}

// Runs `macro` as a key or a cue does. If `ran` is given, it receives each step's result.
bool run(LiveState &live, const Macro &macro, QList<StepRun> *ran = nullptr)
{
    live.setMacros({macro});
    return runCommand(live, "run_macro", text(macro.id), ran);
}

QList<bool> results(const QList<StepRun> &ran)
{
    QList<bool> did;
    for (const StepRun &r : ran)
        did << r.did;
    return did;
}

std::optional<Macro> read(const char *json, QString *problem)
{
    return macroFromJson(QJsonDocument::fromJson(json).object(), problem);
}

} // namespace

class TestMacro : public QObject
{
    Q_OBJECT

private slots:
    void aPropIsPutUpAndTakenOff()
    {
        LiveState live;
        const Prop prop = words("Giving");
        live.props()->setSaved({prop});
        QVERIFY(!runCommand(live, "hide_prop", text(prop.id)));
        QVERIFY(runCommand(live, "show_prop", text(prop.id)));
        QCOMPARE(live.props()->upIds(), QStringList{text(prop.id)});
        QVERIFY2(!runCommand(live, "show_prop", text(prop.id)), "it's up already");
        QCOMPARE(live.props()->upIds(), QStringList{text(prop.id)});
        QVERIFY(runCommand(live, "hide_prop", text(prop.id)));
        QCOMPARE(live.props()->count(), 0);
        QVERIFY(!runCommand(live, "show_prop", text(QUuid::createUuid())));
        QVERIFY(!runCommand(live, "show_prop"));
    }

    void theCoversAreSetNotFlipped()
    {
        LiveState live;
        live.show(threeSlides());
        QVERIFY(!runCommand(live, "uncover"));
        QVERIFY(runCommand(live, "show_black"));
        QVERIFY(!runCommand(live, "show_black"));
        QCOMPARE(live.cover(), LiveState::Cover::Black);
        QVERIFY2(!runCommand(live, "show_logo"), "no logo is set");
        QCOMPARE(live.cover(), LiveState::Cover::Black);

        live.setLogo(QUuid::createUuid());
        QVERIFY(runCommand(live, "show_logo"));
        QVERIFY(!runCommand(live, "show_logo"));
        QCOMPARE(live.cover(), LiveState::Cover::Logo);
        QVERIFY(runCommand(live, "show_black"));
        QCOMPARE(live.cover(), LiveState::Cover::Black);
        QVERIFY(runCommand(live, "uncover"));
        QCOMPARE(live.cover(), LiveState::Cover::None);
    }

    void aBackgroundIsSetByIdOrColor()
    {
        LiveState live;
        const QUuid asset = QUuid::createUuid(), missing = QUuid::createUuid();
        live.setMediaCheck([missing](const QUuid &id) {
            MediaCheck c;
            c.status = id == missing ? MediaStatus::Missing : MediaStatus::Ok;
            return c;
        });
        QVERIFY(runCommand(live, "set_background", "#102030"));
        QCOMPARE(live.background().background, BackgroundRef::solid("#102030"));
        QVERIFY(runCommand(live, "set_background", text(asset)));
        QCOMPARE(live.background().background.mediaAsset(), asset);
        QVERIFY2(!runCommand(live, "set_background", text(asset)), "it's the background already");
        live.clearBackground();
        QVERIFY2(runCommand(live, "set_background", text(asset)), "it shows the cleared one again");
        QVERIFY(!live.backgroundCleared());
        QVERIFY(!runCommand(live, "set_background", text(missing)));
        QVERIFY(!runCommand(live, "set_background", "blue-ish"));
        QVERIFY2(!runCommand(live, "set_background"), "clear_background empties the layer");
        QVERIFY(!runCommand(live, "set_background", ""));
        QCOMPARE(live.background().background.mediaAsset(), asset);
    }

    void aStageLayoutIsChosenByTheApp()
    {
        LiveState live;
        const QUuid layout = QUuid::createUuid();
        QVERIFY2(!runCommand(live, "set_stage_layout", text(layout)), "without the app there are no layouts");
        QUuid chosen;
        live.setChooseStageLayout([&](const QUuid &id) {
            chosen = id;
            return id == layout;
        });
        QVERIFY(runCommand(live, "set_stage_layout", text(layout)));
        QCOMPARE(chosen, layout);
        QVERIFY(!runCommand(live, "set_stage_layout", text(QUuid::createUuid())));
        chosen = QUuid();   // {} is ambiguous on Windows, where a GUID converts too
        QVERIFY(!runCommand(live, "set_stage_layout", "x"));
        QVERIFY(chosen.isNull());
    }

    void theStepsRunInOrder()
    {
        LiveState live;
        live.show(threeSlides());
        QVERIFY(run(live, macro({{"set_background", "#112233"}, {"goto_slide", 2}, {"set_background", "#445566"}})));
        QCOMPARE(live.slideIndex(), 2);
        QCOMPARE(live.background().background, BackgroundRef::solid("#445566"));
        // Taking a slide live uncovers the screen, so the position of the cover's step matters.
        QVERIFY(run(live, macro({{"show_black"}, {"goto_slide", 0}})));
        QCOMPARE(live.cover(), LiveState::Cover::None);
        QVERIFY(run(live, macro({{"goto_slide", 1}, {"show_black"}})));
        QCOMPARE(live.cover(), LiveState::Cover::Black);
    }

    void aStepWithNothingToDoStopsNothing()
    {
        LiveState live;
        live.show(threeSlides(), 2);
        QList<StepRun> ran;
        QVERIFY(run(live, macro({{"show_black"}, {"next_slide"}, {"set_background", "#112233"}}), &ran));
        QCOMPARE(results(ran), (QList<bool>{true, false, true}));
        QCOMPARE(ran[2].step.command, "set_background");
        QCOMPARE(live.background().background, BackgroundRef::solid("#112233"));
    }

    void aMacroWithNothingToDoSaysSo()
    {
        LiveState live;
        QList<StepRun> ran;
        QVERIFY(!run(live, macro({{"next_slide"}, {"uncover"}}), &ran));
        QCOMPARE(results(ran), (QList<bool>{false, false}));
        QVERIFY(!runCommand(live, "run_macro", text(QUuid::createUuid())));
        QVERIFY(!runCommand(live, "run_macro"));
    }

    void runningItTwiceGivesTheSameAsOnce()
    {
        LiveState live;
        const Prop prop = words("Giving");
        live.props()->setSaved({prop});
        live.show(threeSlides());
        const Macro m = macro({{"goto_slide", 1}, {"set_background", "#112233"}, {"show_prop", text(prop.id)}, {"show_black"}});
        QVERIFY(run(live, m));
        const auto state = [&live] {
            return std::tuple(live.slideIndex(), live.background().background, live.props()->upIds(), live.cover(),
                              live.textCleared());
        };
        const auto once = state();
        run(live, m);
        QCOMPARE(state(), once);
        QCOMPARE(live.cover(), LiveState::Cover::Black);
    }

    // The outputs start a transition at each changed(), so a second one would show a state between two steps.
    void theScreenHearsOfAllStepsAtOnce()
    {
        LiveState live;
        live.show(threeSlides());
        QList<std::tuple<int, BackgroundRef, LiveState::Cover>> seen;
        QStringList order;
        connect(&live, &LiveState::changed, this, [&] {
            seen << std::tuple(live.slideIndex(), live.background().background, live.cover());
            order << "changed";
        });
        connect(&live, &LiveState::slideWentLive, this, [&] { order << "slideWentLive"; });
        QVERIFY(run(live, macro({{"next_slide"}, {"set_background", "#112233"}, {"next_slide"}, {"show_black"}})));
        QCOMPARE(seen.size(), 1);
        QCOMPARE(seen[0], std::tuple(2, BackgroundRef::solid("#112233"), LiveState::Cover::Black));
        QCOMPARE(order, (QStringList{"changed", "slideWentLive"}));

        order.clear();
        QVERIFY(!run(live, macro({{"next_slide"}})));
        QCOMPARE(order, QStringList());
        QVERIFY(runCommand(live, "uncover"));
        QCOMPARE(order, QStringList{"changed"});
    }

    void aMacroNeverRunsAMacro()
    {
        LiveState live;
        live.show(threeSlides());
        Macro inner = macro({{"goto_slide", 2}});
        Macro outer = macro({{"run_macro", text(inner.id)}, {"show_black"}});
        outer.steps << MacroStep{"run_macro", text(outer.id)};
        live.setMacros({inner, outer});
        QList<StepRun> ran;
        QVERIFY(runCommand(live, "run_macro", text(outer.id), &ran));
        QCOMPARE(results(ran), (QList<bool>{false, true, false}));
        QCOMPARE(live.slideIndex(), 0);
    }

    void aToggleCantBeAStep()
    {
        for (const char *toggle : {"toggle_prop", "black", "logo", "fade_background", "play_pause_background",
                                   "play_pause_slides", "mute_background", "pause_stage_timer", "run_macro",
                                   "goto_song_slide", "launch_rockets"})
            QVERIFY2(!canBeStep(toggle), toggle);
        for (const char *step : {"next_slide", "prev_slide", "goto_slide", "goto_group", "goto_item", "set_background",
                                 "set_stage_layout", "show_prop", "hide_prop", "clear_props", "show_black", "show_logo",
                                 "uncover", "clear_all", "start_stage_timer", "show_stage_message", "next_background"})
            QVERIFY2(canBeStep(step), step);
        LiveState live;
        QList<StepRun> ran;
        QVERIFY(!run(live, macro({{"black"}}), &ran));   // from a library edited by hand
        QCOMPARE(live.cover(), LiveState::Cover::None);
    }

    void whatAMacroNeeds()
    {
        const MacroStep step{"next_slide"};
        QCOMPARE(macroProblem(macro({step})), "");
        QCOMPARE(macroProblem(macro(QList<MacroStep>(20, step))), "");
        QCOMPARE(macroProblem(macro({})), "it needs 1 to 20 steps");
        QCOMPARE(macroProblem(macro(QList<MacroStep>(21, step))), "it needs 1 to 20 steps");
        Macro nameless = macro({step});
        nameless.name = "  ";
        QCOMPARE(macroProblem(nameless), "it needs a name, up to 100 characters");
        QCOMPARE(macroProblem(macro({step, {"show_prop"}})), "step 2: Show Prop needs a prop");
        QCOMPARE(macroProblem(macro({MacroStep{}})), "step 1: choose a command");
        QCOMPARE(macroProblem(macro({{"set_background", "blue-ish"}})), "step 1: Set Background needs a background");
    }

    // argumentInfo's table has every kind once, so each name maps back to its kind.
    void everyCommandsArgumentIsDescribed()
    {
        for (const QString &command : commandNames()) {
            const CommandArgument kind = commandArgument(command);
            QCOMPARE(argumentInfo(kind).kind, kind);
            QCOMPARE(commandArgumentFromName(argumentInfo(kind).name), kind);
        }
        QCOMPARE(commandArgumentFromName("nonsense"), CommandArgument::None);
    }

    void aMacroReadsBackAsSaved()
    {
        Macro m = macro({{"goto_slide", 2}, {"set_background", "#112233"}, {"next_slide"}, {"goto_item", QVariantList{1, 2}}});
        m.extra = {{"color", "red"}};
        QString problem;
        QCOMPARE(macroFromJson(macroToJson(m), &problem), m);
        QCOMPARE(problem, "");
    }

    // The library keeps a step from a newer version, and the steps around it still run.
    void aStepThisVersionDoesntKnowIsKept()
    {
        const char *json = R"({"id":"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a10","name":"Sermon","steps":[
            {"command":"show_black"},{"command":"play_sound","argument":"bell","volume":3},{"command":"show_prop"}]})";
        QString problem;
        const std::optional<Macro> m = read(json, &problem);
        QVERIFY(m);
        QCOMPARE(m->steps.size(), 3);
        QCOMPARE(macroToJson(*m), QJsonDocument::fromJson(json).object());
        QCOMPARE(macroProblem(*m), "step 3: Show Prop needs a prop");   // the unknown step doesn't stop an edit
        QCOMPARE(stepText(m->steps[1]), "A step from a newer version");
        LiveState live;
        QList<StepRun> ran;
        QVERIFY(run(live, *m, &ran));
        QCOMPARE(results(ran), (QList<bool>{true, false, false}));
    }

    void aDamagedMacroIsRefused_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::addColumn<QString>("why");
        QTest::newRow("no id") << QByteArray(R"({"name":"A","steps":[{"command":"uncover"}]})") << "it has no id";
        const QByteArray id = R"("id":"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a10")";
        QTest::newRow("no name") << "{" + id + R"(,"steps":[{"command":"uncover"}]})" << "it needs a name, up to 100 characters";
        QTest::newRow("no steps") << "{" + id + R"(,"name":"A"})" << "it needs 1 to 20 steps";
        QTest::newRow("not a step") << "{" + id + R"(,"name":"A","steps":["uncover"]})" << "step 1 can't be read";
    }

    void aDamagedMacroIsRefused()
    {
        QFETCH(QByteArray, json);
        QFETCH(QString, why);
        QString problem;
        QVERIFY(!read(json.constData(), &problem));
        QCOMPARE(problem, why);
    }
};

QTEST_GUILESS_MAIN(TestMacro)
#include "tst_macro.moc"
