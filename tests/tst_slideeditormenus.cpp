#include "menuhelpers.h"
#include "slideeditorshellharness.h"

#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Tests the right-click menus of SlideEditorShell (#571). These are the menus of a box, the slide, an inspector row and
// the text being edited on the canvas. tst_editormenus tests Theme's menus.
class SlideEditorMenusTest : public SlideEditorShellHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(openShell()); }
    void cleanup() { closeShell(); }

    // A right-click on the canvas opens the menu of the top box at that point, whichever box is selected. It selects
    // nothing (#571).
    void aBoxsMenuIsAboutTheBoxUnderThePointer()
    {
        m_session->resets = {{"box", true}, {"text", true}};
        // The label overlaps the lyrics, which are selected.
        m_session->placeRegion(QStringLiteral("label"), QRectF(0.4, 0.3, 0.2, 0.1));
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QQuickItem *label = nullptr;
        QTRY_VERIFY((label = findItem(m_shell, "boxMenuTarget_label")) && label->width() > 0);
        auto *menu = m_window->findChild<QObject *>("slideBoxMenu");
        const auto open = [&](QPoint at) {
            return rightClickOpens(m_window.get(), at, m_window.get(), "slideBoxMenu", [&] {
                return QVariantList{m_session->regionId(), m_session->boxEdits, m_session->draggedEdges.size()};
            });
        };
        const auto choose = [&](const QString &entry) { return chooseFromMenu(m_window.get(), menu, entry); };

        QCOMPARE(open(centreOf(*label)), QString());
        QCOMPARE(menu->property("boxId").toString(), QStringLiteral("label"));
        QVERIFY(label->property("marked").toBool());
        QVERIFY(choose("resetBox"));
        QCOMPARE(m_session->boxEdits, QStringList{"label: reset"});
        QCOMPARE(m_session->regionId(), QStringLiteral("label"));

        QCOMPARE(open(centreOf(*label)), QString());
        auto *align = menu->findChild<QObject *>("slideBoxAlignMenu");
        QVERIFY(align && QMetaObject::invokeMethod(align->findChild<QObject *>("alignMenu_centerH"), "triggered"));
        QCOMPARE(m_session->boxEdits.last(), QStringLiteral("label: align centerH"));
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QTRY_VERIFY(!menu->property("visible").toBool());

        // A right-click on the rest of the lyrics' box opens the lyrics' menu.
        QCOMPARE(open(findItem(m_shell, "boxMenuTarget_main")->mapToScene(QPointF(20, 20)).toPoint()), QString());
        QCOMPARE(menu->property("boxId").toString(), QStringLiteral("main"));
        QCOMPARE(m_session->regionId(), QStringLiteral("label"));
        QVERIFY(choose("copyBoxStyle"));
        QCOMPARE(m_session->boxEdits.last(), QStringLiteral("main: copy"));

        // The box's text opens for typing. The Objects list has the same menu, even for a box without its own text.
        QCOMPARE(open(centreOf(*label)), QString());
        QVERIFY(choose("editBoxText"));
        QQuickItem *stage = findItem(m_shell, "editStagePreview");
        QVERIFY(stage->property("editingText").toBool());
        QTRY_VERIFY(findItem(m_shell, "inlineSlideEditor")->hasActiveFocus());
        QCOMPARE(findItem(m_shell, "inlineSlideEditor")->property("text").toString(), QStringLiteral("Sing along"));
        QCOMPARE(open(centreOf(*findItem(m_shell, "slideObject_reference"))), QString());
        QCOMPARE(menu->property("boxId").toString(), QStringLiteral("reference"));
        QVERIFY(!popupItem(menu, "editBoxText")->isVisible());
    }

    // The slide's own template can lack a box that the Objects list shows (#531). The session then refuses the box, and
    // the item must not act on the box that stays selected.
    void aBoxThatCantBeSelectedIsLeftAlone()
    {
        QTRY_VERIFY(findItem(m_shell, "slideObject_reference"));
        m_session->refused = QStringLiteral("reference");
        m_window->grabWindow();   // lays the list out
        QCOMPARE(rightClickOpens(m_window.get(), centreOf(*findItem(m_shell, "slideObject_reference")), m_window.get(), "slideBoxMenu"),
                 QString());
        auto *menu = m_window->findChild<QObject *>("slideBoxMenu");
        QVERIFY(QMetaObject::invokeMethod(menu->findChild<QObject *>("alignMenu_left"), "triggered"));
        QCOMPARE(m_session->boxEdits, QStringList());
        QVERIFY(chooseFromMenu(m_window.get(), menu, "pasteBoxStyle"));
        QCOMPARE(m_session->boxEdits, QStringList());
        QCOMPARE(m_session->regionId(), QStringLiteral("main"));
    }

    // The same for a slide's menu in the strip.
    void aSlideThatCantBeSelectedIsLeftAlone()
    {
        const QString first = m_session->previewSlides()[0].toMap().value("key").toString();
        const QString second = m_session->previewSlides()[1].toMap().value("key").toString();
        m_session->selectSlide(first, false);
        m_window->grabWindow();   // lays the strip out
        QQuickItem *tile = findItem(m_shell, "previewTile1");
        QVERIFY(tile);
        QCOMPARE(rightClickOpens(m_window.get(), centreOf(*tile), m_window.get(), "slideContextMenu"), QString());
        m_session->refused = second;
        QVERIFY(chooseFromMenu(m_window.get(), m_window->findChild<QObject *>("slideContextMenu"), "pasteSlideStyleItem"));
        QCOMPARE(m_session->boxEdits, QStringList());
        QCOMPARE(m_session->selectedKeys(), QStringList{first});
    }

    // A right-click elsewhere leaves the text open too (#571). The edit ends when an item acts on another box.
    void aMenuElsewhereKeepsTheEditGoing()
    {
        QQuickItem *stage = findItem(m_shell, "editStagePreview");
        QQuickItem *artboard = findItem(m_shell, "editSlideArtboard");
        QTRY_VERIFY(findItem(m_shell, "slideObject_reference") && artboard->width() > 100);
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QMetaObject::invokeMethod(stage, "startInlineEdit");
        QQuickItem *editor = findItem(m_shell, "inlineSlideEditor");
        QTRY_VERIFY(editor->hasActiveFocus());
        QTest::keyClick(m_window.get(), Qt::Key_X);
        const QString typed = editor->property("text").toString();
        m_window->grabWindow();   // lays the lists out
        const auto state = [&] { return QVariantList{stage->property("editingText"), editor->property("text"), m_session->textWrites}; };
        const auto corner = artboard->mapToScene(QPointF(artboard->width() - 6, artboard->height() - 6)).toPoint();
        const QList<std::pair<QPoint, QString>> menus{
            {centreOf(*findItem(m_shell, "slideObject_reference")), "slideBoxMenu"},
            {corner, "slideSurfaceMenu"},
            {centreOf(*findItem(m_shell, "previewTile1")), "slideContextMenu"},
        };
        for (const auto &[at, name] : menus) {
            QCOMPARE(rightClickOpens(m_window.get(), at, m_window.get(), name, state), QString());
            QTest::keyClick(m_window.get(), Qt::Key_Escape);
            auto *menu = m_window->findChild<QObject *>(name);
            QTRY_VERIFY(!menu->property("visible").toBool());
            QVERIFY2(editor->hasActiveFocus(), qPrintable(name));
            QVERIFY(stage->property("editingText").toBool());
            QCOMPARE(m_session->textWrites, QStringList());
        }

        // The typed text is applied before the item acts on the other box.
        QCOMPARE(rightClickOpens(m_window.get(), menus[0].first, m_window.get(), "slideBoxMenu", state), QString());
        QVERIFY(chooseFromMenu(m_window.get(), m_window->findChild<QObject *>("slideBoxMenu"), "copyBoxStyle"));
        QVERIFY(!stage->property("editingText").toBool());
        QCOMPARE(m_session->textWrites, QStringList{m_session->documentId() + ": " + typed});
        QCOMPARE(m_session->boxEdits, QStringList{"reference: copy"});
    }

    // Where there is no box, the slide has its own menu. The menu acts on the slide shown when no slide is selected
    // (#571).
    void theSlidesMenuActsOnTheSlideShown()
    {
        m_session->shownResettable = true;
        QQuickItem *artboard = nullptr;
        QTRY_VERIFY((artboard = findItem(m_shell, "editSlideArtboard")) && artboard->width() > 100);
        const QPoint corner = artboard->mapToScene(QPointF(artboard->width() - 6, artboard->height() - 6)).toPoint();
        auto *menu = m_window->findChild<QObject *>("slideSurfaceMenu");
        const auto open = [&] {
            return rightClickOpens(m_window.get(), corner, m_window.get(), "slideSurfaceMenu",
                                   [&] { return QVariantList{m_session->selectedKeys(), m_session->slideResets}; });
        };
        QCOMPARE(open(), QString());
        QCOMPARE(m_session->selectedKeys(), QStringList());
        QVERIFY(!popupItem(menu, "clearSlideBackgroundItem")->isEnabled());
        QVERIFY(clickCentre(m_window.get(), popupItem(menu, "resetAllItem")));
        QCOMPARE(m_session->slideResets, 1);
        QCOMPARE(m_session->selectedKeys().size(), 1);
        QTRY_VERIFY(!menu->property("visible").toBool());

        QCOMPARE(open(), QString());
        QVERIFY(clickCentre(m_window.get(), popupItem(menu, "slideBackgroundItem")));
        auto *picker = m_window->findChild<QObject *>("slideEditorBackgroundPicker");
        QTRY_VERIFY(picker->property("opened").toBool());
    }

    // An inspector row that differs from the template has a menu with its reset button's command (#571).
    void anOverriddenRowsMenuResetsIt()
    {
        m_session->overridden = {"weight"};
        QVERIFY(QMetaObject::invokeMethod(m_shell, "pickBox", Q_ARG(QString, "main")));
        QQuickItem *tab = findItem(m_shell, "textInspectorTab");
        QTRY_VERIFY(tab->isVisible());
        m_window->grabWindow();   // lays the tab out
        const auto label = [&](const char *control) {   // left of the control, where the row's label is
            return findItem(tab, control)->mapToScene(QPointF(-40, 10)).toPoint();
        };
        QTest::mouseClick(m_window.get(), Qt::RightButton, {}, label("fontFamily"));
        QVERIFY(!m_window->findChild<QObject *>("inspectorRowMenu"));   // it follows the template
        QCOMPARE(rightClickOpens(m_window.get(), label("fontWeight"), m_window.get(), "inspectorRowMenu",
                                 [&] { return QVariantList{m_session->resetPaths}; }), QString());
        auto *menu = m_window->findChild<QObject *>("inspectorRowMenu");
        QCOMPARE(menuTexts(menu), QStringList{"Reset to Template"});
        QVERIFY(clickCentre(m_window.get(), popupItem(menu, "resetRowItem")));
        QCOMPARE(m_session->resetPaths, QStringList{"weight"});
    }

    // Over the field of such a row, the menu is about the field's text (#573).
    void theFieldInAnOverriddenRowHasTheTextMenu()
    {
        m_session->overridden = {"maxSize"};
        QVERIFY(QMetaObject::invokeMethod(m_shell, "pickBox", Q_ARG(QString, "main")));
        QQuickItem *tab = findItem(m_shell, "textInspectorTab");
        QTRY_VERIFY(tab->isVisible());
        m_window->grabWindow();
        QQuickItem *size = findItem(tab, "textSizeStepper");
        QVERIFY(clickCentre(m_window.get(), findItem(size, "valueInput"), Qt::RightButton));
        QVERIFY(openMenu(m_window.get()));
        QCOMPARE(openMenu(m_window.get())->objectName(), QStringLiteral("textMenu"));
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QTRY_VERIFY(!openMenu(m_window.get()));
        QVERIFY(clickCentre(m_window.get(), findItem(size, "incrementButton"), Qt::RightButton));
        QCOMPARE(openMenu(m_window.get())->objectName(), QStringLiteral("inspectorRowMenu"));
        QCOMPARE(m_session->resetPaths, QStringList());
    }

    // The open menu takes the focus from the text, but the edit continues (#571).
    void theTextsMenuKeepsTheEditGoing()
    {
        QTRY_VERIFY(findItem(m_shell, "slideObject_main"));
        click(m_window.get(), findItem(m_shell, "slideObject_main"));
        QTRY_VERIFY(m_shell->property("objectSelected").toBool());
        QQuickItem *stage = findItem(m_shell, "editStagePreview");
        QMetaObject::invokeMethod(stage, "startInlineEdit");
        QQuickItem *editor = findItem(m_shell, "inlineSlideEditor");
        QTRY_VERIFY(editor && editor->isVisible() && editor->hasActiveFocus());
        const auto at = [&](int index) {
            QRectF r;
            QMetaObject::invokeMethod(editor, "positionToRectangle", Q_RETURN_ARG(QRectF, r), Q_ARG(int, index));
            return editor->mapToScene(r.center() + QPointF(2, 0)).toPoint();
        };
        auto *menu = m_window->findChild<QObject *>("canvasTextMenu");
        const auto open = [&](QPoint where) {
            QTest::mouseClick(m_window.get(), Qt::RightButton, {}, where);
            return QTest::qWaitFor([&] { return menu->property("opened").toBool(); });
        };
        const auto closed = [&] { return !menu->property("visible").toBool(); };

        QVERIFY(open(at(7)));   // "In the beginning", before "beginning"
        QCOMPARE(editor->property("cursorPosition").toInt(), 7);
        QVERIFY(stage->property("editingText").toBool());
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QTRY_VERIFY(closed());
        QVERIFY(stage->property("editingText").toBool());
        QVERIFY(editor->hasActiveFocus());
        QCOMPARE(m_session->textWrites, QStringList());

        QVERIFY(open(at(7)));
        QVERIFY(clickCentre(m_window.get(), popupItem(menu, "splitSlideHere")));
        QTRY_VERIFY(closed());
        QVERIFY(!stage->property("editingText").toBool());
        QCOMPARE(m_session->splits, QStringList{"In the beginning was the Word at 7"});
        QCOMPARE(m_session->textWrites, QStringList());
    }

    // Only the lyrics box can be split.
    void onlyTheLyricsOfferTheSplit()
    {
        QVERIFY(QMetaObject::invokeMethod(m_shell, "pickBox", Q_ARG(QString, "label")));
        QMetaObject::invokeMethod(findItem(m_shell, "editStagePreview"), "startInlineEdit");
        QQuickItem *editor = findItem(m_shell, "inlineSlideEditor");
        QTRY_VERIFY(editor && editor->isVisible() && editor->hasActiveFocus());
        QTest::mouseClick(m_window.get(), Qt::RightButton, {}, centreOf(*editor));
        auto *menu = m_window->findChild<QObject *>("canvasTextMenu");
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(popupItem(menu, "textMenuPaste")->isVisible());
        QVERIFY(!popupItem(menu, "splitSlideHere")->isVisible());
    }
};

QTEST_MAIN(SlideEditorMenusTest)
#include "tst_slideeditormenus.moc"
