#include "input/inputmappings.h"
#include "library/templatelibrary.h"
#include "live/commanditems.h"
#include "live/commandsqml.h"
#include "live/macros.h"
#include "live/props.h"
#include "live/savedliststore.h"
#include "live/stagemessages.h"
#include "operatorharness.h"
#include "output/stagelayout.h"
#include "unreadabletable.h"

#include <QQmlContext>
#include <QQmlProperty>

using namespace visualis;

// Tests for the saved macros in the app (#428). They cover the list the library stores, the items deleted from it, the
// names of the saved items, running a macro, the rail and the dialog. Set VISUALIS_SNAPSHOT_DIR to save PNGs.
class MacrosTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(initHarness());
        m_macros = singleton<Macros>("Macros");
        m_items = singleton<CommandItems>("CommandItems");
        m_props = singleton<Props>("Props");
        m_commands = singleton<Commands>("Commands");
        QVERIFY(m_macros && m_items && m_props && m_commands);
    }
    void cleanup() { m_engine.reset(); }

    void editsAreSavedInTheLibrary()
    {
        QVERIFY(add("Sermon", {step("show_black"), step("goto_slide", 2)}));
        QCOMPARE(m_macros->macros()[0].name, "Sermon");
        QCOMPARE(m_macros->macros()[0].steps, (QList<MacroStep>{{"show_black"}, {"goto_slide", 2}}));
        QVERIFY(m_macros->edit(id(0), "Sermon Start", {step("uncover")}));
        QCOMPARE(m_macros->macros()[0].name, "Sermon Start");
        QCOMPARE(m_macros->macros()[0].steps, (QList<MacroStep>{{"uncover"}}));
        QCOMPARE(loadSavedList(*m_songs->library(), savedMacros()).items, m_macros->macros());

        QVERIFY(!add("", {step("uncover")}));
        QVERIFY2(m_macros->report().contains("name"), qPrintable(m_macros->report()));
        QVERIFY(!add("Empty", {}));
        QVERIFY(!add("No prop", {step("show_prop")}));
        QVERIFY2(m_macros->report().contains("Show Prop needs a prop"), qPrintable(m_macros->report()));
        QCOMPARE(m_macros->rowCount(), 1);
    }

    // The dialog returns every step as the model gave it, so an edit never loses a step from a newer version.
    void anEditKeepsAStepFromANewerVersion()
    {
        const Macro newer{.id = QUuid::createUuid(), .name = "Sermon",
                          .steps = {{"play_sound", "bell", {{"volume", 3}}}, {"uncover"}}};
        QVERIFY(m_songs->library()->setSetting(kMacrosSetting, savedListToJson(savedMacros(), {newer})).ok());
        QVERIFY(m_macros->move(newer.id.toString(), -1));   // reads the list again
        const QVariantMap fields = m_macros->fields(newer.id.toString());
        QVERIFY(m_macros->edit(newer.id.toString(), "Renamed", fields["steps"].toList()));
        QCOMPARE(m_macros->macros()[0].steps, newer.steps);
    }

    void theSavedItemsAreListedByKind()
    {
        QVERIFY(m_props->add({{"name", "Giving"}, {"text", "Text GIVE"}}));
        QVERIFY(add("Sermon", {step("uncover")}));
        QCOMPARE(m_items->items("prop"), (QVariantList{QVariantMap{{"id", propId()}, {"name", "Giving"}}}));
        QCOMPARE(m_items->items("macro"), (QVariantList{QVariantMap{{"id", id(0)}, {"name", "Sermon"}}}));
        QCOMPARE(m_items->items("stage_layout").first().toMap()["name"], "Default");
        QCOMPARE(m_items->items("slide"), QVariantList());
        QCOMPARE(m_items->text("show_prop", propId()), "Show Prop (Giving)");
        QCOMPARE(m_items->text("goto_slide", 2), "Go to Slide 3");
        QCOMPARE(m_items->text("set_background", "#112233"), "Set Background (#112233)");
        const QString asset = importStill("Sunrise.png");
        QCOMPARE(m_items->text("set_background", asset), "Set Background (Sunrise)");
    }

    void aMacroSaysWhatIsGone()
    {
        QVERIFY(m_props->add({{"name", "Giving"}, {"text", "Text GIVE"}}));
        QVERIFY(add("Sermon", {step("show_prop", propId()), step("show_black")}));
        QCOMPARE(m_items->firstBrokenStep(id(0)), "");
        const int before = m_items->revision();
        QVERIFY(m_props->remove(propId()));
        QVERIFY(m_items->revision() > before);
        QCOMPARE(m_items->firstBrokenStep(id(0)), "Show Prop: a prop that's no longer in the library");
        QVERIFY(m_commands->run("run_macro", id(0)));   // the other step still runs
        QCOMPARE(m_live->cover(), LiveState::Cover::Black);
    }

    // Only a library edited by hand has a step without its argument.
    void aMacroSaysWhichStepIsIncomplete()
    {
        const Macro macro{.id = QUuid::createUuid(), .name = "Sermon", .steps = {{"show_black"}, {"goto_slide"}}};
        QVERIFY(m_songs->library()->setSetting(kMacrosSetting, savedListToJson(savedMacros(), {macro})).ok());
        QVERIFY(m_macros->move(macro.id.toString(), -1));   // reads the list again
        QCOMPARE(m_items->firstBrokenStep(macro.id.toString()), "Go to Slide needs a slide number.");
    }

    void aMacroSetsTheStageLayout()
    {
        auto *layout = singleton<StageLayout>("StageLayout");
        Template wide;
        wide.name = "Wide";
        wide.kind = TemplateKind::Stage;
        wide.regions = {TextRegion{"current", "Current", {}, {}}};
        QVERIFY(singleton<TemplateLibrary>("TemplateLibrary")->save(wide).ok);
        const QString other = wide.id.toString(QUuid::WithoutBraces);
        QCOMPARE(m_items->text("set_stage_layout", other), "Set Stage Layout (Wide)");
        QVERIFY(m_commands->run("set_stage_layout", other));
        QCOMPARE(layout->drawnId(), other);
        QVERIFY(!m_commands->run("set_stage_layout", other));
        QVERIFY(!m_commands->run("set_stage_layout", QUuid::createUuid().toString()));
        QCOMPARE(layout->drawnId(), other);
        layout->choose({});
    }

    void theLogNamesTheMacroAndEachStep()
    {
        QVERIFY(m_props->add({{"name", "Giving"}, {"text", "Text GIVE"}}));
        QVERIFY(add("Sermon", {step("show_prop", propId()), step("next_slide")}));
        QCOMPARE(logged("run_macro", id(0)), (QStringList{"Run Macro (Sermon) (run_macro " + id(0) + ")",
                                     "  1. Show Prop (Giving) (show_prop " + propId() + ")",
                                     "  2. Next Slide (next_slide) (nothing to do)"}));
    }

    void theLogNamesTheMacroASlideRan()
    {
        QVERIFY(add("Sermon", {step("show_black"), step("uncover"), step("uncover")}));
        const QString sunday = deckSongAndText();
        const QString key = m_services->slidesFor(0)[1].toMap()["itemSlideKey"].toString();
        QVERIFY(m_services->setSlideMacro(sunday, itemField(0, "id"), {key}, id(0), "Sermon"));
        QCOMPARE(logged([&] { m_services->goLive(0, 1); }),
                 (QStringList{"A slide: Run Macro (Sermon) (run_macro " + id(0) + ")",
                              "  1. Show Black (show_black)", "  2. Remove Black or Logo (uncover)",
                              "  3. Remove Black or Logo (uncover) (nothing to do)"}));
    }

    // Its name is its text, which can name a person, so the log file gets only the id (#355).
    void theLogLeavesOutAStageMessagesText()
    {
        auto *messages = singleton<StageMessages>("StageMessages");
        QVERIFY(messages->add("Parent of Sam to room 4", 0));
        const QString message = messages->data(messages->index(0), StageMessages::IdRole).toString();
        QVERIFY(add("Call", {step("show_stage_message", message)}));
        QCOMPARE(logged("run_macro", id(0)), (QStringList{"Run Macro (Call) (run_macro " + id(0) + ")",
                                                         "  1. Show Stage Message (show_stage_message " + message + ")"}));
        QCOMPARE(m_items->text("show_stage_message", message), "Show Stage Message (Parent of Sam to room 4)");
    }

    void settingsPicksTheFirstSavedItem()
    {
        auto *mappings = singleton<InputMappings>("InputMappings");
        const int row = mappings->addKeyRow();
        QVERIFY(row >= 0);
        QVERIFY(!mappings->setRow(row, {{"command", "run_macro"}}));
        QCOMPARE(mappings->report(), "Save a macro first, in the right rail.");
        QVERIFY(add("Sermon", {step("uncover")}));
        QVERIFY(add("Giving", {step("show_black")}));
        QVERIFY(mappings->setRow(row, {{"command", "run_macro"}, {"key", "F5"}}));
        const auto argument = [&] { return mappings->data(mappings->index(row), InputMappings::ArgumentRole); };
        QCOMPARE(argument(), id(0));
        QVERIFY(mappings->setRow(row, {{"argument", id(1)}}));
        QCOMPARE(argument(), id(1));
        QVERIFY(mappings->runs("run_macro", id(1)).toBool());
        QCOMPARE(mappings->runs("run_macro", id(0)), QVariant(false));
        QVERIFY(mappings->runs("run_macro", "{" + id(1).toUpper() + "}").toBool());   // the same id, written another way
        // Deleting the macro keeps the row, and the row shows that the macro is deleted.
        QVERIFY(m_macros->remove(id(1)));
        QCOMPARE(m_items->text("run_macro", argument()), "Run Macro (a macro that's no longer in the library)");
        QVERIFY(mappings->setRow(row, {{"command", "set_background"}}));
        QCOMPARE(argument(), "#000000");
        QVERIFY(mappings->setRow(row, {{"command", "set_stage_layout"}}));
        QCOMPARE(argument(), m_items->items("stage_layout").first().toMap()["id"]);
        for (const QVariant &c : mappings->commands())
            QCOMPARE(c.toMap()["settable"].toBool(), c.toMap()["name"] != "goto_song_slide");
        QVERIFY(mappings->setRow(row, {{"command", "run_macro"}}));
        for (const QVariant &r : mappings->keyRows()) {
            if (r.toMap()["command"] == "run_macro")
                QVERIFY2(!r.toMap()["repeats"].toBool(), "a held key runs it once");
        }
    }

    void aClickRunsTheMacroOnce()
    {
        QVERIFY(add("Sermon", {step("next_slide"), step("set_background", "#112233")}));
        QQuickWindow *window = railWindow();
        const int before = m_live->slideIndex();
        QQuickItem *row = item(window, "macro0");
        const QPoint at = centre(row);
        QTest::mouseClick(window, Qt::LeftButton, {}, at);
        QTest::mouseClick(window, Qt::LeftButton, {}, at);
        QCOMPARE(m_live->slideIndex(), before + 1);
        QCOMPARE(item(window, "macroResult0")->property("text").toString(), "Ran");
        QTest::keyClick(window, Qt::Key_Right);   // the slides still have the keys
        QCOMPARE(m_live->slideIndex(), before + 2);
        QTRY_VERIFY(!shown(window, "macroResult0"));
    }

    void theDialogMakesAMacro()
    {
        QVERIFY(m_props->add({{"name", "Giving"}, {"text", "Text GIVE"}}));
        QVERIFY(m_props->add({{"name", "Welcome"}, {"text", "Hi"}}));
        QQuickWindow *window = railWindow();
        saveSnapshot(window, "rail-300-none");
        setRailWidth(window, 250);
        saveSnapshot(window, "rail-250-none");
        setRailWidth(window, 300);
        click(window, "addMacro");
        QTRY_VERIFY(item(window, "macroName")->hasActiveFocus());
        QVERIFY(!item(window, "macroSave")->isEnabled());
        saveSnapshot(window, "dialog-empty");
        item(window, "macroName")->setProperty("text", "Sermon");
        const QStringList commands{"show_prop", "set_background", "goto_slide", "uncover", "show_black"};
        for (int i = 0; i < commands.size(); ++i) {
            click(window, "macroAddStep");
            QTRY_VERIFY(findItem(window->contentItem(), "macroCommand" + QString::number(i)));
            QVERIFY(!item(window, "macroSave")->isEnabled());
            QVERIFY(choose(item(window, "macroCommand" + QString::number(i)), "name", commands[i]));
        }
        // Changing to another command of the same kind keeps the prop.
        QVERIFY(choose(item(window, "macroItem0"), "name", "Welcome"));
        QVERIFY(choose(item(window, "macroCommand0"), "name", "hide_prop"));
        QCOMPARE(item(window, "macroItem0")->property("displayText").toString(), "Welcome");
        QVERIFY(choose(item(window, "macroCommand0"), "name", "show_prop"));
        QVERIFY(choose(item(window, "macroItem0"), "name", "Giving"));
        QTRY_VERIFY(item(window, "macroSave")->isEnabled());
        saveSnapshot(window, "dialog-five");
        const int slide = m_live->slideIndex();
        click(window, "macroStepUp4");
        click(window, "macroStepDown0");
        click(window, "macroStepRemove4");   // uncover, which the first move put last
        QCOMPARE(m_live->slideIndex(), slide);
        QCOMPARE(m_live->props()->count(), 0);
        click(window, "macroSave");
        QTRY_COMPARE(m_macros->rowCount(), 1);
        QCOMPARE(m_macros->macros()[0].steps, (QList<MacroStep>{{"set_background", "#000000"}, {"show_prop", propId()},
                                                                {"goto_slide", 0}, {"show_black"}}));
    }

    // On a Mac a click on a button leaves the focus in the field, so the dialog takes what was typed itself.
    void savingTakesWhatIsStillBeingTyped()
    {
        QVERIFY(add("Jump", {step("goto_slide", 0), step("goto_group", "A"), step("show_black")}));
        QQuickWindow *window = railWindow();
        QVERIFY(pickFromRowMenu(window, "macro", 1, 0, "macroEdit"));
        QTRY_VERIFY(shown(window, "macroSave"));
        const auto type = [window](QQuickItem *field, const char *keys) {
            click(window, field);
            QTRY_VERIFY(field->hasActiveFocus());
            QMetaObject::invokeMethod(field, "selectAll");
            for (const char *key = keys; *key; ++key)
                QTest::keyClick(window, *key);
        };
        const auto number = [window](int row) { return findItem(item(window, "macroArgument" + QString::number(row)), "valueInput"); };
        // Past the limit: the operator sees what would be saved first.
        type(number(0), "5000");
        click(window, "macroSave");
        QVERIFY(dialogOpen(window));
        QVERIFY2(item(window, "macroProblem")->property("text").toString().contains("5000"),
                 qPrintable(item(window, "macroProblem")->property("text").toString()));
        QCOMPARE(number(0)->property("text").toString(), "999");

        type(number(0), "7");
        click(window, "macroStepDown0");   // the typed number goes with its step
        type(item(window, "macroGroupKey0"), "c");
        click(window, "macroSave");
        QTRY_VERIFY(!dialogOpen(window));
        QCOMPARE(m_macros->macros()[0].steps, (QList<MacroStep>{{"goto_group", "C"}, {"goto_slide", 6}, {"show_black"}}));
    }

    // At 20 steps the list scrolls, and the buttons stay in the window.
    void twentyStepsFitTheSmallestWindow()
    {
        QVERIFY(add("Long", QVariantList(20, step("show_black"))));
        QQuickWindow *window = railWindow();
        window->resize(window->minimumSize());
        QVERIFY(pickFromRowMenu(window, "macro", 1, 0, "macroEdit"));
        QTRY_VERIFY(shown(window, "macroSave"));
        QVERIFY(!item(window, "macroAddStep")->isEnabled());
        const QQuickItem *save = item(window, "macroSave");
        const QRectF at = save->mapRectToScene(QRectF(0, 0, save->width(), save->height()));
        QVERIFY(QRectF(0, 0, window->width(), window->height()).contains(at));
        saveSnapshot(window, "dialog-twenty");
    }

    void deletingAsksOnlyWhenAKeyRunsIt()
    {
        QVERIFY(add("Sermon", {step("show_black")}));
        QVERIFY(add("Giving", {step("uncover")}));
        QVERIFY(add("Gone", {step("show_prop", QUuid::createUuid().toString(QUuid::WithoutBraces))}));
        auto *mappings = singleton<InputMappings>("InputMappings");
        const int row = mappings->addKeyRow();
        QVERIFY(mappings->setRow(row, {{"command", "run_macro"}, {"key", "F5"}}));
        QQuickWindow *window = railWindow();
        QVERIFY(item(window, "macroNote2")->property("text").toString().contains("no longer in the library"));
        saveSnapshot(window, "rail-300-three");
        setRailWidth(window, 250);
        const QQuickItem *more = item(window, "macroMore2"), *macroRow = item(window, "macro2");
        QVERIFY(more->mapToItem(macroRow, QPointF(more->width(), 0)).x() <= macroRow->width());
        saveSnapshot(window, "rail-250-three");
        QVERIFY(pickFromRowMenu(window, "macro", 3, 1, "macroDelete"));
        QTRY_COMPARE(m_macros->rowCount(), 2);
        QVERIFY(pickFromRowMenu(window, "macro", 2, 0, "macroDelete"));
        QTRY_VERIFY(dialogOpen(window));
        QCOMPARE(m_macros->rowCount(), 2);
        QTest::keyClick(window, Qt::Key_F5);   // the service goes on under the question
        QCOMPARE(m_live->cover(), LiveState::Cover::Black);
        QMetaObject::invokeMethod(window->findChild<QObject *>("macroDeleteDialog"), "accept");
        QTRY_COMPARE(m_macros->rowCount(), 1);
        QVERIFY2(mappings->runs("run_macro", mappings->data(mappings->index(row), InputMappings::ArgumentRole).toString()).toBool(),
                 "the mapping row stays");
    }

    // #610. When the mappings couldn't be read, the dialog must not imply that nothing runs the macro.
    // Delete still works.
    void deletingAsksWhenTheMappingsCantBeRead()
    {
        QVERIFY(add("Sermon", {step("show_black")}));
        QVERIFY(m_songs->library()->setSetting("input_mappings", "{oops").ok());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("mapping profiles couldn't be read"));
        singleton<InputMappings>("InputMappings")->reload();
        QQuickWindow *window = railWindow();
        QVERIFY(pickFromRowMenu(window, "macro", 1, 0, "macroDelete"));
        QTRY_VERIFY(dialogOpen(window));
        QCOMPARE(m_macros->rowCount(), 1);
        QObject *dialog = window->findChild<QObject *>("macroDeleteDialog");
        const auto *text = dialog->property("contentItem").value<QQuickItem *>();
        QVERIFY(text->property("text").toString().contains("couldn't check"));
        QMetaObject::invokeMethod(dialog, "accept");
        QTRY_COMPARE(m_macros->rowCount(), 0);
    }

    // A slide in a service can run a macro when it goes live (#604). tst_slidemacro tests when it runs.
    void theSlideMenuChoosesAMacro()
    {
        QVERIFY(add("Sermon Start", {step("set_background", "#112233"), step("show_black")}));
        QVERIFY(add("Giving", {step("uncover")}));
        deckSongAndText();
        QQuickWindow *window = activeOperatorWindow();
        click(window, "serviceViewGrid");
        auto *menu = window->findChild<QObject *>("slideItemMenu");
        auto *submenu = menuEntry(window, "slideItemMenu", "itemSlideMacro");
        QVERIFY(menu && submenu);
        rightClick(window, serviceTile(window, 0, 1));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(submenu->property("offered").toBool() && submenu->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(submenu, "open"));
        QTRY_VERIFY(submenu->property("opened").toBool());
        QVERIFY(popupItem(submenu, "slideMacroNone")->property("chosen").toBool());
        saveSnapshot(window, "slide-menu");
        click(window, popupItem(submenu, "slideMacro_" + id(0)));
        QTRY_COMPARE(slideMacro(0, 1), id(0));
        QTRY_VERIFY(!menu->property("visible").toBool());

        const auto badge = [&](int slide, const QString &row = QStringLiteral("serviceTile")) {
            return findItem(serviceTile(window, 0, slide, row), "slideMacroBadge");
        };
        QTRY_VERIFY(badge(1)->property("active").toBool());
        QCOMPARE(badge(1)->property("message").toString(), "Macro: Sermon Start");
        QVERIFY(!badge(0)->property("active").toBool());
        saveSnapshot(window, "grid");
        for (const char *view : {"List", "Text"}) {
            click(window, QStringLiteral("serviceView%1").arg(QLatin1String(view)));
            QTRY_VERIFY(badge(1, QStringLiteral("service%1Row").arg(QLatin1String(view)))->property("active").toBool());
            saveSnapshot(window, QString::fromLatin1(view).toLower());
        }
        click(window, "serviceViewGrid");

        // Taking the slide live runs the macro, and the macro's row in the rail shows the run.
        QVERIFY(m_services->goLive(0, 0));
        QVERIFY(!shown(window, "macroResult0"));
        QVERIFY(m_services->goLive(0, 1));
        QCOMPARE(m_live->cover(), LiveState::Cover::Black);
        QCOMPARE(item(window, "macroResult0")->property("text").toString(), "Ran");
        QVERIFY(!shown(window, "macroResult1"));

        // The menu and the icon still show a deleted macro's name.
        QVERIFY(m_macros->remove(id(0)));
        QTRY_COMPARE(badge(1)->property("message").toString(), "Macro: Sermon Start (missing)");
        rightClick(window, serviceTile(window, 0, 1));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(submenu, "open"));
        QTRY_VERIFY(submenu->property("opened").toBool());
        saveSnapshot(window, "slide-menu-missing");
        click(window, popupItem(submenu, "slideMacroNone"));
        QTRY_COMPARE(slideMacro(0, 1), QString());
        QTRY_VERIFY(!badge(1)->property("active").toBool());
    }

    // The menu changes the item that was right-clicked, so every selected slide must be in that item.
    void selectedSlidesOfOneItemGetOneMacro()
    {
        QVERIFY(add("Sermon Start", {step("show_black")}));
        QVERIFY(add("Giving", {step("uncover")}));
        QQuickWindow *window = serviceOperatorWindow();   // Song 1, Song 2, Offering, Song 3, Song 4
        click(window, "serviceViewGrid");
        const QString key = m_services->slidesFor(0)[0].toMap()["itemSlideKey"].toString();
        QVERIFY(m_services->setSlideMacro(m_services->openId(), itemField(0, "id"), {key}, id(0), "Sermon Start"));
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        auto *submenu = window->findChild<QObject *>("showSlideMenuMacro");
        const auto select = [&](int itemIndex, int slide) {
            QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier, centre(serviceTile(window, itemIndex, slide)));
            return QTest::qWaitFor([&] { return serviceTile(window, itemIndex, slide)->property("inSelection").toBool(); });
        };
        QVERIFY(select(0, 0) && select(0, 2));
        rightClick(window, serviceTile(window, 0, 2));
        QTRY_VERIFY(menu->property("opened").toBool());
        QCOMPARE(submenu->property("title").toString(), "Run Macro (mixed)");
        QVERIFY(QMetaObject::invokeMethod(submenu, "open"));
        QTRY_VERIFY(submenu->property("opened").toBool());
        click(window, popupItem(submenu, "slideMacro_" + id(1)));
        QTRY_COMPARE(slideMacro(0, 2), id(1));
        QCOMPARE(slideMacro(0, 0), id(1));
        QCOMPARE(slideMacro(0, 1), QString());
        QTRY_VERIFY(!menu->property("visible").toBool());

        QVERIFY(select(1, 0));
        rightClick(window, serviceTile(window, 0, 2));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(submenu->property("offered").toBool() && !submenu->property("enabled").toBool());
    }

    void deletingAsksWhenASlideRunsIt()
    {
        QVERIFY(add("Sermon Start", {step("show_black")}));
        const QString sunday = deckSongAndText();
        const QString key = m_services->slidesFor(0)[1].toMap()["itemSlideKey"].toString();
        QVERIFY(m_services->setSlideMacro(sunday, itemField(0, "id"), {key}, id(0), "Sermon Start"));
        QCOMPARE(m_macros->usedBy(id(0)), QVariant(QStringList{"Sunday"}));
        QQuickWindow *window = activeOperatorWindow();
        window->resize(1500, 1800);
        QTest::qWait(0);
        QVERIFY(pickFromRowMenu(window, "macro", 1, 0, "macroDelete"));
        QTRY_VERIFY(dialogOpen(window));
        QCOMPARE(m_macros->rowCount(), 1);
        QObject *dialog = window->findChild<QObject *>("macroDeleteDialog");
        const auto text = [&] { return dialog->property("contentItem").value<QQuickItem *>()->property("text").toString(); };
        QCOMPARE(text(), "It's used by Sunday. Slides still go live, and nothing runs in its place.");
        saveSnapshot(window, "delete");
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTRY_VERIFY(!dialogOpen(window));

        // A failed read must not look as if no slide runs the macro.
        UnreadableTable services(m_songs->library()->database(), "service_item");
        QVERIFY(services.hide());
        QVERIFY(!m_macros->usedBy(id(0)).isValid());
        QVERIFY(pickFromRowMenu(window, "macro", 1, 0, "macroDelete"));
        QTRY_VERIFY(dialogOpen(window));
        QVERIFY2(text().contains("couldn't check"), qPrintable(text()));
        QVERIFY(services.restore());
        QMetaObject::invokeMethod(dialog, "accept");
        QTRY_COMPARE(m_macros->rowCount(), 0);
    }

    // Settings > Mappings and the dialog use the same field for a command's argument.
    void aMappingRowPicksTheMacro()
    {
        QVERIFY(add("Sermon", {step("uncover")}));
        QVERIFY(add("Giving", {step("show_black")}));
        QQuickWindow *window = railWindow();
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        auto *mappings = singleton<InputMappings>("InputMappings");
        const int row = mappings->addKeyRow();
        const QString r = QString::number(row);
        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "Mappings")));
        QQuickItem *pane = findItem(settings->contentItem(), "mappingsPane");
        QTRY_VERIFY(pane->isVisible());
        QTRY_VERIFY(findItem(pane, "mappingCommand" + r));
        QVERIFY(choose(findItem(pane, "mappingCommand" + r), "name", "run_macro"));
        QCOMPARE(mappings->activeProfile().mappings[row].argument, id(0));
        QQuickItem *which = findItem(pane, "mappingItem" + r);
        QTRY_COMPARE(which->property("displayText").toString(), "Sermon");
        QVERIFY(choose(which, "name", "Giving"));
        QCOMPARE(mappings->activeProfile().mappings[row].argument, id(1));
        settings->resize(settings->width(), 1000);   // tall enough to show the new row
        QTRY_VERIFY(which->mapToScene(QPointF(0, which->height())).y() < 900);
        saveSnapshot(settings, "mappings-run-macro");
        QVERIFY(m_macros->remove(id(1)));
        QTRY_COMPARE(which->property("displayText").toString(), "A macro that's no longer in the library");
        saveSnapshot(settings, "mappings-macro-gone");
        settings->close();
    }

private:
    // Picks the choice whose `role` is `value` in a combo box, as the operator does from its list.
    static bool choose(QQuickItem *combo, const char *role, const QString &value)
    {
        QVariant choicesValue = combo->property("choices").isValid() ? combo->property("choices") : combo->property("model");
        if (choicesValue.canConvert<QJSValue>())
            choicesValue = choicesValue.value<QJSValue>().toVariant();
        const QVariantList choices = choicesValue.toList();
        for (int i = 0; i < choices.size(); ++i) {
            if (choices[i].toMap()[role].toString() == value)
                return QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, i));
        }
        return false;
    }
    QQuickWindow *railWindow()
    {
        QQuickWindow *window = liveOperatorWindow();
        window->resize(1500, 1800);
        QTest::qWait(0);
        return window;
    }
    static void setRailWidth(QQuickWindow *window, double width)
    {
        QQuickItem *rail = item(window, "addMacro");
        while (rail && !QByteArray(rail->metaObject()->className()).startsWith("RightRail"))
            rail = rail->parentItem();
        QVERIFY(rail);
        QVERIFY(QQmlProperty(rail, "SplitView.preferredWidth", qmlContext(rail)).write(width));
        QTRY_COMPARE(rail->width(), width);
    }
    static void saveSnapshot(QQuickWindow *window, const QString &name)
    {
        const QString dir = qEnvironmentVariable("VISUALIS_SNAPSHOT_DIR");
        if (!dir.isEmpty()) {
            QTest::qWait(300);   // dialogs fade in
            window->grabWindow().save(dir + '/' + name + ".png");
        }
    }

    static inline QStringList *logLines = nullptr;

    // Runs the command and returns what the app log says about it.
    QStringList logged(const QString &command, const QVariant &argument)
    {
        return logged([&] { m_commands->run(command, argument); });
    }
    // Runs `act` and returns what the app log says about its commands.
    static QStringList logged(const std::function<void()> &act)
    {
        QStringList lines;
        logLines = &lines;
        const QtMessageHandler before = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &c, const QString &line) {
            if (logLines && c.category == QLatin1StringView("visualis.commands"))
                *logLines << line;
        });
        act();
        QCoreApplication::sendPostedEvents();   // a slide's macro is logged after the outputs hear of the slide
        qInstallMessageHandler(before);
        logLines = nullptr;
        return lines;
    }

    template <typename T>
    T *singleton(const char *name) const { return m_engine->singletonInstance<T *>("Visualis.Ui", name); }
    static QVariantMap step(const QString &command, const QVariant &argument = {})
    {
        return {{"command", command}, {"argument", argument}};
    }
    // Returns the id of the macro that the slide runs, or "".
    QString slideMacro(int itemIndex, int slide) const
    {
        return m_services->slidesFor(itemIndex)[slide].toMap()["macro"].toMap()["id"].toString();
    }
    bool add(const QString &name, const QVariantList &steps) { return m_macros->add(name, steps); }
    QString id(int row) const { return m_macros->macros()[row].id.toString(QUuid::WithoutBraces); }
    QString propId() const { return m_props->props()[0].id.toString(QUuid::WithoutBraces); }

    Macros *m_macros = nullptr;
    CommandItems *m_items = nullptr;
    Props *m_props = nullptr;
    Commands *m_commands = nullptr;
};

QTEST_MAIN(MacrosTest)
#include "tst_macros.moc"
