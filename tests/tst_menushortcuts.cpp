#include "library/showselection.h"
#include "library/songeditor.h"
#include "library/templatelibrary.h"
#include "templateharness.h"

#include <QSqlQuery>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Tests the keys of the File and Edit menus in the operator window (#558). tst_slidepick tests which
// slide a pick names.
class MenuShortcutsTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // #558. The File menu's keys open their dialogs from any mode. They do nothing while a dialog is
    // open or Settings is in front. The menu items still work from Settings, as Import always has.
    void theFileMenusKeysOpenTheirDialogs()
    {
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
        struct Item { const char *action; const char *dialog; Qt::Key key; Qt::KeyboardModifiers mods; };
        const Qt::KeyboardModifiers cmd = Qt::ControlModifier;
        const Item items[] = {
            {"newServiceAction", "serviceNameDialog", Qt::Key_N, cmd},
            {"newSongAction", "libraryPasteDialog", Qt::Key_N, cmd | Qt::ShiftModifier},
            {"importPowerPointAction", "converterDialog", Qt::Key_I, cmd},
            {"importFromPlanningCenterAction", "signInFirstDialog", Qt::Key_I, cmd | Qt::ShiftModifier},
        };
        const auto dialogOf = [&](const Item &i) { return window->findChild<QObject *>(i.dialog); };
        const auto isOpen = [&](const Item &i) { return dialogOf(i)->property("visible").toBool(); };
        const auto close = [&](const Item &i) {
            return QMetaObject::invokeMethod(dialogOf(i), "close")
                   && QTest::qWaitFor([&] { return !isOpen(i); });
        };
        for (const QString mode : {"show", "theme"}) {   // Theme mode hides the sidebar
            QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, mode)));
            for (const Item &i : items) {
                QVERIFY2(dialogOf(i) && !isOpen(i), i.dialog);
                QTest::keyClick(window, i.key, i.mods);
                QTRY_VERIFY2(dialogOf(i)->property("opened").toBool(), i.dialog);
                for (const Item &other : items) {
                    QTest::keyClick(window, other.key, other.mods);
                    QCOMPARE(isOpen(other), other.dialog == i.dialog);
                }
                QVERIFY(close(i));
            }
        }

        QVERIFY(QMetaObject::invokeMethod(settings, "bringToFront", Q_ARG(QString, "")));
        QVERIFY(QTest::qWaitForWindowActive(settings));
        for (const Item &i : items) {
            QTest::keyClick(settings, i.key, i.mods);
            QVERIFY2(!isOpen(i), i.dialog);
        }
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("newSongAction"), "trigger"));
        QTRY_VERIFY(isOpen(items[1]));
    }

    // #432. ⌘P prints the open service.
    void printsKeyOpensTheDialog()
    {
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QVERIFY(m_engine->singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList")->createService("Sunday"));
        QTest::keyClick(window, Qt::Key_P, Qt::ControlModifier);
        QTRY_VERIFY(window->findChild<QObject *>("printDialog")->property("opened").toBool());
    }

    // #423. The Live menu's items and keys step the background through its playlist. The keys are off
    // whenever the mapped live keys are off.
    void theLiveMenuStepsTheBackground()
    {
        const QString cross = importImage("Cross"), dove = importImage("Dove"), lamb = importImage("Lamb");
        const QString loops = playlists()->add("Loops", {cross, dove, lamb});
        QQuickWindow *window = liveOperatorWindow();
        auto *next = window->findChild<QObject *>("nextBackgroundAction");
        auto *previous = window->findChild<QObject *>("previousBackgroundAction");
        QVERIFY(next && previous);
        QVERIFY(m_live->pickBackground(cross));
        QVERIFY(!next->property("enabled").toBool() && !previous->property("enabled").toBool());
        QVERIFY(m_live->pickBackground(cross, loops));
        QTRY_VERIFY(next->property("enabled").toBool() && previous->property("enabled").toBool());

        QVERIFY(QMetaObject::invokeMethod(next, "trigger"));
        QCOMPARE(m_live->backgroundId(), dove);
        QVERIFY(QMetaObject::invokeMethod(previous, "trigger"));
        QCOMPARE(m_live->backgroundId(), cross);
        QTest::keyClick(window, Qt::Key_Left, Qt::ControlModifier);
        QCOMPARE(m_live->backgroundId(), lamb);
        QTest::keyClick(window, Qt::Key_Right, Qt::ControlModifier);
        QCOMPARE(m_live->backgroundId(), cross);
        QCOMPARE(m_live->slideIndex(), 0);   // plain arrows step the slides

        // In a text field, the keys move the cursor.
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(window->property("editingText").toBool());
        QObject *field = window->activeFocusItem();
        for (const Qt::Key key : {Qt::Key_A, Qt::Key_B})
            QTest::keyClick(window, key);
        QCOMPARE(field->property("cursorPosition").toInt(), 2);
        QTest::keyClick(window, Qt::Key_Left, Qt::ControlModifier);
        QVERIFY(field->property("cursorPosition").toInt() < 2);
        QTest::keyClick(window, Qt::Key_Right, Qt::ControlModifier);
        QCOMPARE(m_live->backgroundId(), cross);

        // Only Show mode drives the output.
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "theme")));
        QTRY_VERIFY(!window->property("liveKeysEnabled").toBool());
        QTest::keyClick(window, Qt::Key_Right, Qt::ControlModifier);
        QCOMPARE(m_live->backgroundId(), cross);
    }

    // #558. Edit mode hides the sidebar, so a song made there opens in Edit.
    void aNewSongMadeInEditOpensThere()
    {
        QVERIFY(m_songs->createFromPaste("Before", "Verse 1\nZero\n"));
        const QString before = m_songs->selectedId();
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QVERIFY(QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, before)));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        QCOMPARE(session(window)->songId(), before);

        QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier | Qt::ShiftModifier);
        auto *dialog = window->findChild<QObject *>("libraryPasteDialog");
        QTRY_VERIFY(dialog->property("opened").toBool());
        dialog->findChild<QObject *>("pasteTitle")->setProperty("text", "Fresh");
        dialog->findChild<QObject *>("pasteLyrics")->setProperty("text", "Verse 1\nOne\n");
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(session(window)->title(), QStringLiteral("Fresh"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("edit"));
    }

    // #558. In Edit, the keys act on the clicked slide while it's the only one selected. Paste and
    // Duplicate select the new slide, so repeated copies stay in order. Cut leaves nothing picked, as
    // Delete does (#557).
    void theSlideKeysActOnTheSlideClickedInEdit()
    {
        QQuickWindow *window = editSong("Verse 1\nOne\n\nTwo\n\nThree\n");
        SongEditor *editor = session(window);
        const auto slides = [&] { return texts(editor); };
        const QStringList all{"One", "Two", "Three"};
        QCOMPARE(slides(), all);
        for (const Qt::Key key : {Qt::Key_D, Qt::Key_C, Qt::Key_X})
            press(window, key);   // the slide open in the editor wasn't clicked
        QCOMPARE(slides(), all);
        QVERIFY(!editor->hasCopiedSlide());

        QVERIFY(clickSlide(window, 1));
        press(window, Qt::Key_C);
        press(window, Qt::Key_V);
        QCOMPARE(slides(), (QStringList{"One", "Two", "Two", "Three"}));
        QTRY_VERIFY(slideShown(window, 2));
        press(window, Qt::Key_V);
        QCOMPARE(slides(), (QStringList{"One", "Two", "Two", "Two", "Three"}));
        QCOMPARE(editor->selectedKeys(), QStringList{slideKey(editor, 3)});
        press(window, Qt::Key_Z);
        press(window, Qt::Key_Z);
        QCOMPARE(slides(), all);
        press(window, Qt::Key_V);   // an undo can put another slide in the picked one's place
        QCOMPARE(slides(), all);

        QVERIFY(clickSlide(window, 0));
        press(window, Qt::Key_X);
        QCOMPARE(slides(), (QStringList{"Two", "Three"}));
        press(window, Qt::Key_X);
        QCOMPARE(slides(), (QStringList{"Two", "Three"}));
        QVERIFY(clickSlide(window, 1));
        press(window, Qt::Key_V);
        QCOMPARE(slides(), (QStringList{"Two", "Three", "One"}));

        // With several slides selected, the keys have no single slide to act on.
        QVERIFY(clickSlide(window, 0));
        QVERIFY(clickSlide(window, 1, Qt::ShiftModifier));
        QCOMPARE(editor->selectedKeys().size(), 2);
        for (const char *action : {"cutAction", "copyAction", "pasteAction", "duplicateAction"})
            QVERIFY2(!allows(window, action), action);
    }

    // Repeating Duplicate still works when the new slides are past the end of the visible strip.
    void duplicateFollowsTheNewSlideDownTheStrip()
    {
        QStringList stanzas;
        for (int i = 0; i < 12; ++i)
            stanzas << QStringLiteral("Slide %1").arg(i);
        QQuickWindow *window = editSong("Verse 1\n" + stanzas.join("\n\n"));
        SongEditor *editor = session(window);
        QVERIFY(clickSlide(window, 2));
        for (int i = 1; i <= 8; ++i) {
            press(window, Qt::Key_D);
            QCOMPARE(texts(editor).count("Slide 2"), i + 1);
            QTRY_VERIFY(slideShown(window, 2 + i));
        }
    }

    // #558. No key changes the slide on air. In Edit, Cut is disabled if removing the slide would change
    // it. Paste and Duplicate are disabled if adding the new slide would. The stage display's next slide
    // can still change, as it does for Delete.
    void theSlideKeysLeaveTheSlideOnAirAlone()
    {
        QQuickWindow *window = editSong("Verse 1\nOne\n\nTwo\n\nThree\n");
        SongEditor *editor = session(window);
        QVERIFY(editor->copySlide(slideKey(editor, 2)));
        QVERIFY(m_songs->goLive(1));
        const auto allowed = [&](int slide) {
            QStringList on;
            if (!clickSlide(window, slide))
                return QStringList{"no slide"};
            for (const char *action : {"cutAction", "copyAction", "pasteAction", "duplicateAction"}) {
                if (allows(window, action))
                    on << action;
            }
            return on;
        };
        QCOMPARE(allowed(0), QStringList{"copyAction"});
        QCOMPARE(allowed(1), (QStringList{"copyAction", "pasteAction", "duplicateAction"}));
        QCOMPARE(allowed(2), (QStringList{"cutAction", "copyAction", "pasteAction", "duplicateAction"}));
        QVERIFY(clickSlide(window, 1));
        press(window, Qt::Key_X);
        // The strip checks again, in case what's on air changed after the menu item was enabled.
        for (const char *command : {"cut", "paste", "duplicate"}) {
            QVERIFY(QMetaObject::invokeMethod(item(window, "editView"), "runOnSlide", Q_ARG(QString, command),
                                              Q_ARG(QString, slideKey(editor, 0))));
        }
        QCOMPARE(texts(editor), (QStringList{"One", "Two", "Three"}));
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // #558. While the operator types, the text keys act on the text, even if a slide was picked before.
    void theTextKeysActOnTheTextWhileTyping()
    {
        QQuickWindow *window = editSong("Verse 1\nOne\n\nTwo\n");
        SongEditor *editor = session(window);
        QVERIFY(clickSlide(window, 0));
        press(window, Qt::Key_F);
        for (const char ch : QByteArray("abc"))
            QTest::keyClick(window, ch);
        QQuickItem *field = window->activeFocusItem();
        QVERIFY(field);
        QCOMPARE(field->property("text").toString(), QStringLiteral("abc"));
        press(window, Qt::Key_D);
        press(window, Qt::Key_A);
        press(window, Qt::Key_X);
        QCOMPARE(field->property("text").toString(), QString());
        press(window, Qt::Key_V);
        press(window, Qt::Key_V);
        QCOMPARE(field->property("text").toString(), QStringLiteral("abcabc"));
        QCOMPARE(texts(editor), (QStringList{"One", "Two"}));
        QCOMPARE(editor->selectedKeys().size(), 1);
        QVERIFY(!editor->hasCopiedSlide());
    }

    // #558. Select All selects the song's slides in Edit. Afterwards, no key acts on just one of them.
    void selectAllSelectsTheSlidesInEdit()
    {
        QQuickWindow *window = editSong("Verse 1\nOne\n\nTwo\n\nThree\n");
        SongEditor *editor = session(window);
        QVERIFY(clickSlide(window, 1));
        press(window, Qt::Key_A);
        QCOMPARE(editor->selectedKeys().size(), 3);
        press(window, Qt::Key_X);
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(texts(editor).size(), 3);
    }

    // #567. Select All in Show selects slides and doesn't change the output. No key acts on the selection
    // or on what was picked before it. Esc clears the output and keeps the selection.
    void selectAllInShowLeavesTheOutputAndTheKeysAlone()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *selection = window->findChild<ShowSelection *>();
        QVERIFY(selection);
        click(window, serviceTile(window, 0, 1));
        QTRY_COMPARE(m_live->slideIndex(), 1);
        QVERIFY(pickTile(window, 3, 0));
        press(window, Qt::Key_C);   // so there is a slide to paste
        QVERIFY(session(window)->hasCopiedSlide());
        QVERIFY(pickRow(window, 1));   // the sidebar's item is what Delete would remove
        const qsizetype items = m_services->items().size();
        const QVariantList before = m_services->slidesFor(1);

        QSignalSpy live(m_live, &LiveState::changed);
        press(window, Qt::Key_A);
        QCOMPARE(selection->count(), 3);
        for (const char *action : {"cutAction", "copyAction", "pasteAction", "duplicateAction"})
            QVERIFY2(!allows(window, action), action);
        for (Qt::Key key : {Qt::Key_X, Qt::Key_C, Qt::Key_V, Qt::Key_D})
            press(window, key);
        QTest::keyClick(window, Qt::Key_Delete);
        QTest::keyClick(window, Qt::Key_Backspace);
        QTest::qWait(50);
        QVERIFY(!dialogOpen(window));
        QCOMPARE(m_services->items().size(), items);
        QCOMPARE(m_services->slidesFor(1).size(), before.size());
        QCOMPARE(live.count(), 0);
        QCOMPARE(m_live->slideIndex(), 1);
        QVERIFY(!m_live->textCleared());

        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(m_live->textCleared());
        QCOMPARE(selection->count(), 3);
    }

    // #567. While the operator types in Show, Select All selects the text, not the slides.
    void selectAllInShowSelectsTheTextBeingTyped()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *selection = window->findChild<ShowSelection *>();
        QQuickItem *search = item(window, "songSearch");
        search->forceActiveFocus();
        search->setProperty("text", "grace");
        press(window, Qt::Key_A);
        QCOMPARE(search->property("selectedText").toString(), QStringLiteral("grace"));
        QCOMPARE(selection->count(), 0);
    }

    // #558. In Show, the keys act on a tile that was picked without going live. They use the same checks
    // and Cut dialog as the tile's menu.
    void theSlideKeysActOnTheTilePickedInShow()
    {
        QQuickWindow *window = serviceOperatorWindow();
        auto *cutDialog = window->findChild<QObject *>("showSlideCutDialog");
        QVERIFY(cutDialog);
        const auto slides = [&](int itemIndex) {
            QStringList out;
            for (const QVariant &s : m_services->slidesFor(itemIndex))
                out << s.toMap().value("text").toString();
            return out;
        };
        const QStringList first = slides(0);
        const QStringList second = slides(1);
        click(window, serviceTile(window, 0, 0));   // goes live, so it isn't picked
        QTRY_COMPARE(m_live->slideIndex(), 0);
        QVERIFY(!allows(window, "copyAction"));
        QVERIFY(pickTile(window, 0, 0));
        QVERIFY(allows(window, "copyAction"));
        QVERIFY(!allows(window, "cutAction"));   // it's on air

        QVERIFY(pickTile(window, 1, 0));
        press(window, Qt::Key_C);
        press(window, Qt::Key_V);
        press(window, Qt::Key_D);
        QVERIFY(session(window)->flush());
        QTRY_COMPARE(slides(1).count(second[0]), 3 * second.count(second[0]));

        QVERIFY(pickTile(window, 1, 0));
        press(window, Qt::Key_X);
        QTRY_VERIFY(cutDialog->property("opened").toBool());
        QVERIFY2(cutDialog->property("message").toString().contains(second[0].section('\n', 0, 0)),
                 qPrintable(cutDialog->property("message").toString()));
        QVERIFY(QMetaObject::invokeMethod(cutDialog, "accept"));
        QVERIFY(session(window)->flush());
        QTRY_COMPARE(slides(1).count(second[0]), 2 * second.count(second[0]));
        QCOMPARE(slides(0), first);
        QCOMPARE(m_live->slideIndex(), 0);
    }

    // #558. In Theme, the key duplicates the selected template, even a built-in one.
    void duplicateDuplicatesTheSelectedTemplate()
    {
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(setMode(window, "theme"));
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        const qsizetype before = templates->entries().size();
        press(window, Qt::Key_D);
        QCOMPARE(templates->entries().size(), before + 1);
    }

    // #642. In Theme mode, the keys act on the box the user picked. The Edit menu's texts say so.
    void theKeysActOnTheBoxPickedInTheme()
    {
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(setMode(window, "theme"));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(editor);
        QVERIFY(!editor->create("Ours").isEmpty());
        editor->addRegion("fixed_text");
        const auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        const qsizetype library = templates->templates().size();
        const auto pick = [&](const QString &box) {
            window->grabWindow();
            click(window, "templateObject_" + box);
        };
        const QStringList box{"Cut Box", "Copy Box", "Paste Box", "Duplicate Box"};
        const QStringList noBox{"(Cut)", "(Copy)", "(Paste Box)", "Duplicate Template"};

        QCOMPARE(editor->regionId(), QStringLiteral("text"));   // selected, but the user didn't pick it
        QCOMPARE(editItems(window), noBox);
        pick("text");
        QCOMPARE(editItems(window), (QStringList{"Cut Box", "Copy Box", "(Paste Box)", "Duplicate Box"}));
        press(window, Qt::Key_D);
        press(window, Qt::Key_D);   // the copy counts as picked, so this isn't for the template
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text", "text2", "text3"}));
        press(window, Qt::Key_C);
        QCOMPARE(editItems(window), box);
        press(window, Qt::Key_V);
        QCOMPARE(regionIds(*editor).last(), QStringLiteral("text4"));
        press(window, Qt::Key_X);
        press(window, Qt::Key_X);   // the user didn't click the box selected next
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text", "text2", "text3"}));
        QCOMPARE(editItems(window), (QStringList{"(Cut Box)", "Copy Box", "Paste Box", "Duplicate Box"}));

        // The keys still apply to a picked box that can't be cut or duplicated, so they do nothing.
        pick("main");
        QCOMPARE(editItems(window), (QStringList{"(Cut Box)", "Copy Box", "Paste Box", "(Duplicate Box)"}));
        press(window, Qt::Key_X);
        press(window, Qt::Key_D);
        QCOMPARE(regionIds(*editor).size(), 4);
        QCOMPARE(templates->templates().size(), library);

        // While the user types, the keys act on the text.
        pick("text");
        item(window, "regionName")->forceActiveFocus();
        QVERIFY(!allows(window, "duplicateAction"));
        QCOMPARE(editItems(window).first(2), (QStringList{"Cut", "Copy"}));
        QVERIFY(editItems(window).value(2).contains("Paste") && !editItems(window).value(2).contains("Box"));
        pick("text");
        QCOMPARE(editItems(window), box);
        QVERIFY(setMode(window, "show"));
        QCOMPARE(editItems(window), (QStringList{"(Cut)", "(Copy)", "(Paste)", "(Duplicate)"}));
    }

    // #642. Cut and Delete act on a box only right after the user clicked, pasted or duplicated it (#553), since a slip
    // would lose it. Copy and Duplicate act on the box that looks selected.
    void copyAndDuplicateStillMeanTheBoxAfterATabChange()
    {
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(setMode(window, "theme"));
        auto *editor = window->findChild<TemplateEditor *>();
        editor->create("Ours");
        editor->addRegion("fixed_text");
        const auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        const qsizetype library = templates->templates().size();
        auto *theme = item(window, "themeView");
        const auto clickIn = [&](const QString &name) {
            window->grabWindow();
            click(window, findItem(theme, name));
        };
        const auto pickAndTurnAway = [&] {
            clickIn("templateObject_text");
            clickIn("sampleTextToggle");
        };
        const QStringList kept{"(Cut Box)", "Copy Box", "Paste Box", "Duplicate Box"};

        pickAndTurnAway();
        press(window, Qt::Key_C);
        QCOMPARE(editItems(window), kept);
        press(window, Qt::Key_X);
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));
        editor->setStyle(map("{'color': '#ffcc00'}"));
        findItem(theme, "templateObjectsList")->forceActiveFocus();   // as a combo box takes it
        QCOMPARE(editItems(window), kept);
        press(window, Qt::Key_D);
        QCOMPARE(regionIds(*editor).size(), 3);
        QCOMPARE(templates->templates().size(), library);

        // Undo takes the copy away and selects the original.
        press(window, Qt::Key_Z);
        QCOMPARE(editor->regionId(), QStringLiteral("text"));
        QCOMPARE(editItems(window), kept);
    }

    // #642. A click on a template, even the open one, or on the empty slide ends what the keys mean by the box.
    void aClickElsewhereEndsTheBoxsKeys()
    {
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(setMode(window, "theme"));
        auto *editor = window->findChild<TemplateEditor *>();
        const QString ours = editor->create("Ours");
        editor->addRegion("fixed_text");
        auto *theme = item(window, "themeView");
        const auto clickIn = [&](const QString &name) {
            window->grabWindow();
            click(window, findItem(theme, name));
        };
        const QStringList picked{"Cut Box", "Copy Box", "(Paste Box)", "Duplicate Box"};
        const QStringList none{"(Cut)", "(Copy)", "(Paste Box)", "Duplicate Template"};
        const auto pick = [&] {
            clickIn("templateObject_text");
            QCOMPARE(editItems(window), picked);
        };
        const auto removesNothing = [&] {
            QCOMPARE(editItems(window), none);
            press(window, Qt::Key_X);
            QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));
        };
        pick();
        clickIn("template_" + ours);
        removesNothing();
        pick();
        window->grabWindow();
        QTest::mouseClick(window, Qt::LeftButton, {}, findItem(theme, "editSlideArtboard")->mapToScene(QPointF(6, 6)).toPoint());
        removesNothing();
        QTest::keyClick(window, Qt::Key_Delete);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));
        pick();
        QVERIFY(setMode(window, "show"));
        QVERIFY(setMode(window, "theme"));
        removesNothing();
    }

    // #642. These select a box without a click on it, so Copy and Duplicate mean it, but not Cut and Delete.
    void workOnABoxInTheListIsForCopyAndDuplicate()
    {
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(setMode(window, "theme"));
        auto *editor = window->findChild<TemplateEditor *>();
        const QString ours = editor->create("Band", "stage");
        const QStringList boxes = regionIds(*editor);
        auto *theme = item(window, "themeView");
        const auto clickIn = [&](const QString &name) {
            window->grabWindow();
            click(window, findItem(theme, name));
        };
        const QStringList kept{"(Cut Box)", "Copy Box", "(Paste Box)", "Duplicate Box"};
        const QStringList none{"(Cut)", "(Copy)", "(Paste Box)", "Duplicate Template"};
        clickIn("templateObjectVisibility_" + boxes[1]);
        QCOMPARE(editor->regionId(), boxes[1]);
        QCOMPARE(editItems(window), kept);

        clickIn("stageTemplate_" + ours);
        QCOMPARE(editItems(window), none);
        window->grabWindow();
        const QPoint row = centre(findItem(theme, "templateObject_" + boxes[2]));
        QTest::mousePress(window, Qt::LeftButton, {}, row);
        for (int dy = 5; dy <= 30; dy += 5)
            QTest::mouseMove(window, row + QPoint(0, dy));
        QTest::mouseRelease(window, Qt::LeftButton, {}, row + QPoint(0, 30));
        QTRY_COMPARE(regionIds(*editor).indexOf(boxes[2]), 3);
        QCOMPARE(editItems(window), kept);

        clickIn("stageTemplate_" + ours);
        QCOMPARE(editItems(window), none);
        clickIn("moveBoxUp");
        QCOMPARE(editItems(window), kept);

        // Add Box in a template whose new box is text, which needs no menu.
        editor->create("Ours");
        QCOMPARE(editItems(window), none);
        clickIn("addBox");
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));
        QCOMPARE(editItems(window), kept);
    }

    // #642. Cut and Delete forget a box that's gone. Another box can get its id later, or an undo can bring it back.
    void cutLeavesABoxThatComesBack()
    {
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(setMode(window, "theme"));
        auto *editor = window->findChild<TemplateEditor *>();
        editor->create("Ours");
        editor->addRegion("fixed_text");
        const auto pick = [&](const QString &box) {
            window->grabWindow();
            click(window, "templateObject_" + box);
        };
        const auto removesNothing = [&] {
            const QStringList boxes = regionIds(*editor);
            QCOMPARE(editItems(window).first(2), (QStringList{"(Cut Box)", "Copy Box"}));
            press(window, Qt::Key_X);
            QTest::keyClick(window, Qt::Key_Delete);
            QCOMPARE(regionIds(*editor), boxes);
        };
        pick("text");
        press(window, Qt::Key_D);
        QCOMPARE(editor->regionId(), QStringLiteral("text2"));
        press(window, Qt::Key_Z);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));
        QCOMPARE(editor->addRegion("fixed_text"), QStringLiteral("text2"));
        removesNothing();

        pick("text2");
        press(window, Qt::Key_X);
        pick("text");
        press(window, Qt::Key_D);
        press(window, Qt::Key_Z);
        press(window, Qt::Key_Z);
        QCOMPARE(editor->regionId(), QStringLiteral("text2"));
        removesNothing();

        // The same when the clicked box stays and the undo only selects it again.
        pick("text");
        window->grabWindow();
        click(window, findItem(item(window, "themeView"), "addBox"));
        press(window, Qt::Key_Z);
        QCOMPARE(editor->regionId(), QStringLiteral("text"));
        removesNothing();

        // An undo and a redo of an edit to the clicked box leave it selected, so the keys still act on it.
        pick("text");
        editor->setStyle(map("{'color': '#ffcc00'}"));
        press(window, Qt::Key_Z);
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("redoAction"), "trigger"));
        QCOMPARE(editor->style().value("color").toString(), QStringLiteral("#ffcc00"));
        QCOMPARE(editItems(window).first(2), (QStringList{"Cut Box", "Copy Box"}));
    }

    // #642. When the library refuses to save, the editor goes back to what's stored and selects its first box. The user
    // didn't pick that box, so no key may remove it.
    void aRefusedSaveLeavesTheKeysNoBox()
    {
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(setMode(window, "theme"));
        auto *editor = window->findChild<TemplateEditor *>();
        QVERIFY(!editor->create("Band", "stage").isEmpty());
        const QStringList boxes = regionIds(*editor);
        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec("CREATE TRIGGER refuse BEFORE UPDATE ON template BEGIN SELECT RAISE(ABORT, 'refused'); END"));
        const auto duplicate = [&] {
            window->grabWindow();
            click(window, "templateObject_" + boxes[2]);
            press(window, Qt::Key_D);
        };
        // Tests a key pressed right after Duplicate, which saves the copy first, and a key pressed after a refused save.
        for (const bool saved : {false, true}) {
            for (const bool cut : {true, false}) {
                duplicate();
                if (saved) {
                    QVERIFY(!editor->flush() || regionIds(*editor) == boxes);
                    QCOMPARE(regionIds(*editor), boxes);
                    QCOMPARE(editItems(window).value(0), QStringLiteral("(Cut Box)"));
                }
                if (cut)
                    press(window, Qt::Key_X);
                else
                    QTest::keyClick(window, Qt::Key_Delete);
                QVERIFY2(regionIds(*editor) == boxes, qPrintable(regionIds(*editor).join(' ')));
            }
        }
    }

    // #642. Paste needs no picked box, so a box cut from one template can be pasted into the next one opened, or back
    // into the same one.
    void aCutBoxIsPastedIntoAnotherTemplateWithTheKeys()
    {
        QQuickWindow *window = liveOperatorWindow();
        QVERIFY(setMode(window, "theme"));
        auto *editor = window->findChild<TemplateEditor *>();
        const QString other = editor->create("Other");
        const QString ours = editor->create("Ours");
        editor->addRegion("fixed_text");
        editor->setFixedText("Welcome");
        const auto clickOn = [&](const QString &name) {
            window->grabWindow();
            click(window, name);
        };
        clickOn("templateObject_text");
        press(window, Qt::Key_X);
        QCOMPARE(regionIds(*editor), QStringList{"main"});
        press(window, Qt::Key_V);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));
        press(window, Qt::Key_X);   // the pasted box counts as picked

        clickOn("template_" + other);
        QTRY_COMPARE(editor->templateId(), other);
        press(window, Qt::Key_V);
        QCOMPARE(regionIds(*editor), (QStringList{"main", "text"}));
        QCOMPARE(editor->fixedText(), QStringLiteral("Welcome"));
        // The click on the template picked it for Delete (#557). Now Delete is for the pasted box.
        QTest::keyClick(window, Qt::Key_Delete);
        QVERIFY(!dialogOpen(window));
        QCOMPARE(regionIds(*editor), QStringList{"main"});

        // The box can't be pasted into a built-in template.
        clickOn("template_" + idText(builtInLyricsTemplateId()));
        QTRY_VERIFY(editor->builtIn());
        QCOMPARE(editItems(window).value(2), QStringLiteral("(Paste Box)"));
        press(window, Qt::Key_V);
        QCOMPARE(regionIds(*editor), QStringList{"main"});
        editor->select(ours);
        QCOMPARE(regionIds(*editor), QStringList{"main"});
    }

    // #558. In Edit and Show, the slide keys work on a slide that was scrolled out of view after the click.
    void theSlideKeysWorkOnASlideScrolledAway()
    {
        QStringList stanzas;
        for (int i = 0; i < 12; ++i)
            stanzas << QStringLiteral("Slide %1").arg(i);
        QQuickWindow *window = editSong("Verse 1\n" + stanzas.join("\n\n"));
        SongEditor *editor = session(window);
        QVERIFY(clickSlide(window, 0));
        QVERIFY(showSlide(window, 11));
        QTRY_VERIFY(!slideShown(window, 0));
        press(window, Qt::Key_C);
        press(window, Qt::Key_V);
        QCOMPARE(texts(editor).count("Slide 0"), 2);
        QTRY_VERIFY(slideShown(window, 1));   // the pasted slide
    }

    void theSlideKeysWorkOnATileScrolledAwayInShow()
    {
        QQuickWindow *window = serviceOperatorWindow();
        window->resize(900, 600);
        QVERIFY(pickTile(window, 0, 0));
        const qsizetype before = m_services->slidesFor(0).size();
        QQuickItem *grid = item(window, "serviceGrid");
        QVERIFY(QMetaObject::invokeMethod(grid, "positionViewAtEnd"));
        QTRY_VERIFY(!tileOnScreen(grid, 0));
        press(window, Qt::Key_C);
        press(window, Qt::Key_V);
        QVERIFY(session(window)->flush());
        QTRY_VERIFY(m_services->slidesFor(0).size() > before);
        QTRY_VERIFY(tileOnScreen(grid, 0));   // scrolled back, so the operator sees what the key did
    }

    // A left click picks a disabled slide without opening its song (#557). Copy opens the song, and the
    // slide stays picked for Paste. The slide also stays picked after a cancelled Cut.
    void aDisabledSlideClickedInShowStaysPickedAfterCopy()
    {
        makeSundayService();
        const QString songId = m_services->slidesFor(1).value(0).toMap().value("songId").toString();
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        SongEditor *editor = session(window);
        const QString key = m_services->slidesFor(1).value(0).toMap().value("slideKey").toString();
        QVERIFY(editor->selectSlidesOf(songId, {key}));
        editor->setSlideEnabled(false);
        QVERIFY(editor->flush());
        editor->setSongId(m_services->slidesFor(0).value(0).toMap().value("songId").toString());
        const auto count = [&] { return m_services->slidesFor(1).size(); };
        const qsizetype before = count();
        QTRY_COMPARE(m_services->slidesFor(1).value(0).toMap().value("liveIndex").toInt(), -1);

        auto *cutDialog = window->findChild<QObject *>("showSlideCutDialog");
        click(window, serviceTile(window, 1, 0));
        QVERIFY(editor->songId() != songId);
        press(window, Qt::Key_X);
        QTRY_VERIFY(cutDialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(cutDialog, "reject"));
        QTRY_VERIFY(!cutDialog->property("visible").toBool());
        editor->setSongId(m_services->slidesFor(0).value(0).toMap().value("songId").toString());

        click(window, serviceTile(window, 1, 0));
        press(window, Qt::Key_C);
        QVERIFY(allows(window, "pasteAction"));
        press(window, Qt::Key_V);
        QVERIFY(editor->flush());
        QTRY_VERIFY(count() > before);
    }

    // While the library is busy, Show still lists the stored song, where the new slide's key names the
    // slide after it. So nothing is picked until the operator clicks again.
    void aDuplicateTheLibraryHoldsPicksNothingInShow()
    {
        QVERIFY(m_songs->createFromPaste("Short", "Verse 1\nOne\n\nTwo\n"));
        const QString songId = m_songs->selectedId();
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(songId));
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QVERIFY(pickTile(window, 0, 0));
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            press(window, Qt::Key_D);
            QCOMPARE(texts(session(window)), (QStringList{"One", "One", "Two"}));   // held, to be saved later
            QCOMPARE(m_services->slidesFor(0).size(), 2);
            QVERIFY(!serviceTile(window, 0, 1)->property("isSelected").toBool());
            QVERIFY(!allows(window, "copyAction"));
        }
        QTRY_COMPARE(m_services->slidesFor(0).size(), 3);
    }

    // On macOS the menu bar isn't in the window, so its items can change what Show lists without a click.
    void aTileShowNoLongerListsIsNotPicked()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(pickTile(window, 0, 0));
        QVERIFY(allows(window, "copyAction"));
        QVERIFY(m_services->createService("Empty"));
        QTRY_VERIFY(!allows(window, "copyAction"));
    }

    // Show lists a repeated group's slides each time the group plays. Duplicate acts at the clicked place.
    void duplicateKeepsToTheRepeatClicked()
    {
        QStringList stanzas;
        for (int i = 0; i < 8; ++i)
            stanzas << QStringLiteral("Slide %1").arg(i);
        QQuickWindow *window = editSong("Chorus\nSing\n\nVerse 1\n" + stanzas.join("\n\n") + "\n\nChorus\n");
        QCOMPARE(texts(session(window)).size(), 10);
        QVERIFY(showSlide(window, 9));
        QVERIFY(clickSlide(window, 9));
        press(window, Qt::Key_D);
        QCOMPARE(texts(session(window)).count("Sing"), 4);
        QTRY_VERIFY(slideShown(window, 11));   // one more slide in the first Chorus too
        QVERIFY(!slideShown(window, 0));
    }

    // A right-click on the slide in its other place counts as that click (#570).
    void duplicateKeepsToTheRepeatRightClicked()
    {
        QStringList stanzas;
        for (int i = 0; i < 8; ++i)
            stanzas << QStringLiteral("Slide %1").arg(i);
        QQuickWindow *window = editSong("Chorus\nSing\n\nVerse 1\n" + stanzas.join("\n\n") + "\n\nChorus\n");
        QVERIFY(showSlide(window, 0));
        QVERIFY(clickSlide(window, 0));
        QVERIFY(showSlide(window, 9));
        auto *menu = item(window, "editView")->findChild<QObject *>("slideContextMenu");
        QTest::mouseClick(window, Qt::RightButton, {}, centreOf(*slideShown(window, 9)));
        QTRY_VERIFY(menu->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!menu->property("visible").toBool());
        press(window, Qt::Key_D);
        QCOMPARE(texts(session(window)).count("Sing"), 4);
        QTRY_VERIFY(slideShown(window, 11));
        QVERIFY(!slideShown(window, 0));
    }

    // The slide menu's Duplicate selects the new slide for the keys, as the Duplicate key does.
    void theKeyFollowsTheMenusDuplicate()
    {
        QQuickWindow *window = editSong("Verse 1\nOne\n\nTwo\n");
        QQuickItem *strip = findItem(item(window, "editView"), "slideStrip");
        auto *menu = strip->findChild<QObject *>("slideContextMenu");
        QTRY_VERIFY(slideShown(window, 0));
        QTest::mouseClick(window, Qt::RightButton, {}, centreOf(*slideShown(window, 0)));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(clickCentre(window, popupItem(menu, "duplicateSlideItem")));
        QTRY_VERIFY(!menu->property("visible").toBool());
        press(window, Qt::Key_D);
        QCOMPARE(texts(session(window)), (QStringList{"One", "One", "One", "Two"}));
    }

    // Theme and Edit hide the sidebar, so a new service opens in Show. If the service can't be saved, the
    // dialog stays open and says why.
    void aNewServiceOpensInShowOrSaysWhyNot()
    {
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QVERIFY(setMode(window, "theme"));
        auto *dialog = window->findChild<QObject *>("serviceNameDialog");
        press(window, Qt::Key_N);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QSqlQuery q(m_songs->library()->database());
        QVERIFY(q.exec("CREATE TRIGGER refuse BEFORE INSERT ON service BEGIN SELECT RAISE(ABORT, 'refused'); END"));
        dialog->findChild<QObject *>("nameField")->setProperty("text", "Easter");
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QVERIFY(m_services->openId().isEmpty());
        auto *problem = dialog->findChild<QObject *>("nameProblem");
        QVERIFY(problem);
        QTRY_VERIFY(dialog->property("opened").toBool() && problem->property("visible").toBool());
        QCOMPARE(problem->property("text").toString(), m_services->report());
        QCOMPARE(dialog->findChild<QObject *>("nameField")->property("text").toString(), QStringLiteral("Easter"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("theme"));

        QVERIFY(q.exec("DROP TRIGGER refuse"));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(m_services->openTitle(), QStringLiteral("Easter"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
    }

private:
    // Presses Command and a key.
    static void press(QQuickWindow *window, Qt::Key key) { QTest::keyClick(window, key, Qt::ControlModifier); }

    static bool allows(QQuickWindow *window, const char *action)
    {
        const auto *found = window->findChild<QObject *>(action);
        return found && found->property("enabled").toBool();
    }

    // The texts of Cut, Copy, Paste and Duplicate in the Edit menu, in parentheses when disabled.
    static QStringList editItems(QQuickWindow *window)
    {
        QStringList out;
        for (const char *action : {"cutAction", "copyAction", "pasteAction", "duplicateAction"}) {
            const QString text = window->findChild<QObject *>(action)->property("text").toString();
            out << (allows(window, action) ? text : u'(' + text + u')');
        }
        return out;
    }

    // Returns the active operator window in Edit mode, on a new song with these lyrics.
    QQuickWindow *editSong(const QString &lyrics)
    {
        if (!m_songs->createFromPaste("Short", lyrics))
            qFatal("no song");
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window))
            qFatal("the window isn't active");
        QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songs->selectedId()));
        QQuickItem *edit = item(window, "editView");
        if (!QTest::qWaitFor([&] {
                return edit->mapToScene(QPointF(0, 0)).x() <= 1 && edit->width() >= window->width() - 1;
            }))
            qFatal("edit view didn't settle to full width");
        return window;
    }

    static QStringList texts(const SongEditor *editor)
    {
        QStringList out;
        for (const QVariant &s : editor->previewSlides())
            out << s.toMap().value("text").toString();
        return out;
    }

    static QString slideKey(const SongEditor *editor, int index)
    {
        return editor->previewSlides().value(index).toMap().value("key").toString();
    }

    // Returns Edit's tile for a slide, if the strip shows it.
    static QQuickItem *slideShown(QQuickWindow *window, int index)
    {
        QQuickItem *list = findItem(item(window, "editView"), "editSlideList");
        QQuickItem *row = list ? placedItem(list, index) : nullptr;
        QQuickItem *tile = row ? findItem(row, QStringLiteral("previewTile%1").arg(index)) : nullptr;
        if (!tile || !tile->isVisible())
            return nullptr;
        const qreal centre = tile->mapToItem(list, QPointF(0, tile->height() / 2)).y();
        return centre > 0 && centre < list->height() ? tile : nullptr;
    }

    [[nodiscard]] static bool clickSlide(QQuickWindow *window, int index, Qt::KeyboardModifiers mods = {})
    {
        if (!QTest::qWaitFor([&] { return slideShown(window, index) != nullptr; }))
            return false;
        QTest::mouseClick(window, Qt::LeftButton, mods, centreOf(*slideShown(window, index)));
        return true;
    }

    // Scrolls Edit's strip until a slide is in view.
    [[nodiscard]] static bool showSlide(QQuickWindow *window, int index)
    {
        QQuickItem *list = findItem(item(window, "editView"), "editSlideList");
        return list && QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, index), Q_ARG(int, 4))   // Contain
               && QTest::qWaitFor([&] { return slideShown(window, index) != nullptr; });
    }

    // Right-clicks a tile in Show and closes the menu. This picks the slide without taking it live.
    [[nodiscard]] static bool pickTile(QQuickWindow *window, int itemIndex, int slide)
    {
        auto *menu = window->findChild<QObject *>("showSlideMenu");
        return menu && clickCentre(window, serviceTile(window, itemIndex, slide), Qt::RightButton)
               && QTest::qWaitFor([&] { return menu->property("opened").toBool(); })
               && QMetaObject::invokeMethod(menu, "close")
               && QTest::qWaitFor([&] { return !menu->property("visible").toBool(); });
    }

    // Whether the first row of an item's tiles is in view in Show's list.
    static bool tileOnScreen(QQuickItem *grid, int itemIndex)
    {
        const auto *model = qobject_cast<ServiceGridModel *>(grid->property("model").value<QObject *>());
        QQuickItem *row = placedItem(grid, model->rowOfTile(itemIndex, 0));
        if (!row)
            return false;
        const qreal top = row->mapToItem(grid, QPointF(0, 0)).y();
        return top + row->height() > 1 && top < grid->height() - 1;
    }

    static SongEditor *session(QQuickWindow *window)
    {
        return item(window, "editView")->property("session").value<SongEditor *>();
    }

    [[nodiscard]] static bool setMode(QQuickWindow *window, const QString &mode)
    {
        return QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, mode));
    }
};

QTEST_MAIN(MenuShortcutsTest)
#include "tst_menushortcuts.moc"
