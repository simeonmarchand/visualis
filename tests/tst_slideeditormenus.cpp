#include "menuhelpers.h"
#include "slideeditorshellharness.h"

#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// The right-click menus of SlideEditorShell (#571): a box's, the slide's, an inspector row's, and the menu of the text
// being edited on the canvas. tst_editormenus tests Theme's menus.
class SlideEditorMenusTest : public SlideEditorShellHarness
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(openShell()); }
    void cleanup() { closeShell(); }

    // A right-click on the canvas is about the top box under it, whichever is selected, and selects nothing (#571).
    void aBoxsMenuIsAboutTheBoxUnderThePointer()
    {
        m_session->resets = {{"box", true}, {"text", true}};
        // The label lies over the lyrics, which are selected.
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

        // The rest of the lyrics' box is the lyrics'.
        QCOMPARE(open(findItem(m_shell, "boxMenuTarget_main")->mapToScene(QPointF(20, 20)).toPoint()), QString());
        QCOMPARE(menu->property("boxId").toString(), QStringLiteral("main"));
        QCOMPARE(m_session->regionId(), QStringLiteral("label"));
        QVERIFY(choose("copyBoxStyle"));
        QCOMPARE(m_session->boxEdits.last(), QStringLiteral("main: copy"));

        // Its text opens for typing. The Objects list has the same menu, also for a box without text of its own.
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

    // Where no box is, the slide has its own menu, which works on the slide shown when none is selected (#571).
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

    // An inspector row that differs from the template has its reset button's command in a menu (#571).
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

    // The open menu takes the focus from the text, and the edit goes on all the same (#571).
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

    // A box that isn't the lyrics can't be split.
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
