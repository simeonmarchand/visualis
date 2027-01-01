#include "menuhelpers.h"
#include "templateharness.h"

#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Tests the right-click menus of Theme and Edit (#571). Each place opens its own menu on the press, and the right-click
// changes nothing. The items reach the commands that the buttons use. tst_slideeditormenus tests the menus on Edit's
// canvas, tst_textmenu tests the menu of text, and tst_menutarget tests what all right-click menus share.
class EditorMenusTest : public TemplateHarness
{
    Q_OBJECT

private:
    // ThemeView alone in a window, on a new template of `kind`.
    [[nodiscard]] bool openTheme(const QString &kind)
    {
        QQmlComponent component(m_engine.get());
        component.setData("import QtQuick\n"
                          "import Visualis.Ui\n"
                          "Window { width: 1280; height: 800; visible: true; ThemeView { anchors.fill: parent } }\n", {});
        m_theme.reset(qobject_cast<QQuickWindow *>(component.create()));
        if (!m_theme) {
            qWarning("%s", qPrintable(component.errorString()));
            return false;
        }
        m_window = m_theme.get();
        m_editor = m_window->findChild<TemplateEditor *>();
        m_window->requestActivate();
        if (!m_editor || !QTest::qWaitForWindowActive(m_window) || m_editor->create("Ours", kind).isEmpty())
            return false;
        layOut();
        return true;
    }
    void layOut() const { m_window->grabWindow(); }
    QQuickItem *at(const QString &name) const { return findItem(m_window->contentItem(), name); }
    QObject *menu(const QString &name) const { return m_window->findChild<QObject *>(name); }

    // What a right-click must not change.
    QVariantList state() const
    {
        QVariantList s{m_editor->templateId(), m_editor->regionId(), m_editor->regions().size(), m_editor->canUndo(),
                       m_editor->openKinds(), m_templates->templates().size()};
        for (const char *scroller : {"canvasViewport", "templateSections", "templateObjectsList"})
            s << at(scroller)->property("contentY");
        return s << at("templateCanvas")->property("zoomScale");
    }

    [[nodiscard]] QString opens(QPoint where, const QString &menuName)
    {
        return rightClickOpens(m_window, where, m_window, menuName, [this] { return state(); });
    }
    [[nodiscard]] QString opens(const QString &itemName, const QString &menuName)
    {
        QQuickItem *item = at(itemName);
        return item ? opens(centreOf(*item), menuName) : QStringLiteral("no ") + itemName;
    }

    QStringList listed(const QString &menuName) const { return menuTexts(menu(menuName)); }
    [[nodiscard]] bool choose(const QString &menuName, const QString &entry)
    {
        return chooseFromMenu(m_window, menu(menuName), entry);
    }
    [[nodiscard]] bool close(const QString &menuName)
    {
        QTest::keyClick(m_window, Qt::Key_Escape);
        return QTest::qWaitFor([&] { return !menu(menuName)->property("visible").toBool(); });
    }

    std::unique_ptr<QQuickWindow> m_theme;
    QQuickWindow *m_window = nullptr;
    TemplateEditor *m_editor = nullptr;

private slots:
    void init() { QVERIFY(initTemplates()); }
    void cleanup()
    {
        m_theme.reset();
        m_engine.reset();
    }

    void aStageBoxOpensItsMenuOnTheCanvasAndInTheList()
    {
        QVERIFY(openTheme("stage"));
        const QStringList boxes = regionIds(*m_editor);
        QVERIFY(boxes.size() > 2);
        const QString box = boxes[1];
        QVERIFY(m_editor->regionId() != box);
        const QStringList items{"Rename…", "Hide on the Stage", "-", "Bring to Front", "Bring Forward", "Send Backward",
                                "Send to Back", "Align", "-", "Cut Box", "Copy Box", "(Paste Box)", "Duplicate Box", "-",
                                "Copy Text Style", "(Paste Text Style)", "-", "Delete Box"};
        for (const QString &place : {"boxMenuTarget_" + box, "templateObject_" + box}) {
            QCOMPARE(opens(place, "templateBoxMenu"), QString());
            QCOMPARE(listed("templateBoxMenu"), items);
            QVERIFY(at("boxMenuTarget_" + box)->property("marked").toBool());
            QVERIFY(close("templateBoxMenu"));
        }

        // Each item acts on that box, which isn't the selected one.
        QCOMPARE(opens("templateObject_" + box, "templateBoxMenu"), QString());
        QVERIFY(choose("templateBoxMenu", "toggleBoxHidden"));
        QCOMPARE(m_editor->regionId(), box);
        QVERIFY(m_editor->regionHidden());
        m_editor->selectRegion(boxes[0]);
        QCOMPARE(opens("templateObject_" + box, "templateBoxMenu"), QString());
        QVERIFY(listed("templateBoxMenu").contains("Show on the Stage"));
        QVERIFY(choose("templateBoxMenu", "sendBoxBackward"));
        QCOMPARE(regionIds(*m_editor).value(0), box);
        layOut();

        QCOMPARE(opens("templateObject_" + box, "templateBoxMenu"), QString());
        QVERIFY(choose("templateBoxMenu", "renameBox"));
        QQuickItem *name = at("templateObjectRename_" + box);
        QTRY_VERIFY(name->isVisible() && name->hasActiveFocus());
        for (const char key : {'N', 'e', 'w'})
            QTest::keyClick(m_window, key);
        // A right-click on another box keeps the name open. A right-click on the name opens the menu for its text (#573).
        QCOMPARE(opens("templateObject_" + boxes[0], "templateBoxMenu"), QString());
        QVERIFY(close("templateBoxMenu"));
        QVERIFY(name->isVisible() && name->hasActiveFocus());
        QCOMPARE(name->property("text").toString(), QStringLiteral("New"));
        // Beside the name, the row still has its own menu.
        QCOMPARE(opens("templateObjectVisibility_" + box, "templateBoxMenu"), QString());
        QVERIFY(close("templateBoxMenu"));
        QVERIFY(name->isVisible() && name->hasActiveFocus());
        QVERIFY(clickCentre(m_window, name, Qt::RightButton));
        QCOMPARE(openMenu(m_window)->objectName(), QStringLiteral("textMenu"));
        QVERIFY(chooseFromMenu(m_window, openMenu(m_window), "textMenuSelectAll"));
        QVERIFY(name->isVisible() && name->hasActiveFocus());
        QCOMPARE(name->property("selectedText").toString(), QStringLiteral("New"));
        for (const char key : {'N', 'e', 'w'})
            QTest::keyClick(m_window, key);
        QTest::keyClick(m_window, Qt::Key_Return);
        QTRY_COMPARE(m_editor->regionName(), QStringLiteral("New"));

        m_editor->selectRegion(boxes[0]);
        QCOMPARE(opens("templateObject_" + box, "templateBoxMenu"), QString());
        QVERIFY(choose("templateBoxMenu", "deleteBox"));
        QVERIFY(!regionIds(*m_editor).contains(box) && regionIds(*m_editor).contains(boxes[0]));
    }

    // The box can be gone when the item is chosen. The item must not act on the box that's selected then.
    void aBoxThatIsGoneIsLeftAlone()
    {
        QVERIFY(openTheme("stage"));
        const QString box = regionIds(*m_editor)[1];
        QCOMPARE(opens("templateObject_" + box, "templateBoxMenu"), QString());
        m_editor->selectRegion(box);
        m_editor->removeRegion();
        QVERIFY(m_editor->regionId() != box);
        const QVariantList left = m_editor->regions();
        for (const char *entry : {"deleteBox", "toggleBoxHidden", "sendBoxBackward", "bringBoxForward", "sendBoxToBack",
                                  "bringBoxToFront", "cutBox", "duplicateBox", "alignMenu_right"}) {
            QVERIFY(QMetaObject::invokeMethod(menu("templateBoxMenu")->findChild<QObject *>(entry), "triggered"));
            QVERIFY2(m_editor->regions() == left, entry);
        }
    }

    // A lyrics template's boxes have menus too, and the top box gets the click. "main" can't be deleted.
    void aLyricsTemplatesTopBoxGetsTheClick()
    {
        QVERIFY(openTheme("lyrics"));
        QCOMPARE(m_editor->addRegion("fixed_text"), QStringLiteral("text"));
        m_editor->setFixedText("Sing along");
        m_editor->selectRegion("main");
        layOut();
        QCOMPARE(opens("boxMenuTarget_text", "templateBoxMenu"), QString());
        QCOMPARE(menu("templateBoxMenu")->property("boxId").toString(), QStringLiteral("text"));
        QCOMPARE(listed("templateBoxMenu"), (QStringList{"Rename…", "-", "(Bring to Front)", "(Bring Forward)", "Send Backward",
                                                         "Send to Back", "Align", "-", "Cut Box", "Copy Box", "(Paste Box)",
                                                         "Duplicate Box", "-", "Copy Text Style", "(Paste Text Style)", "-", "Delete Box"}));
        QVERIFY(choose("templateBoxMenu", "copyTemplateBoxStyle"));
        QVERIFY(m_editor->hasCopiedStyle());
        QCOMPARE(m_editor->regionId(), QStringLiteral("text"));

        QCOMPARE(opens("templateObject_main", "templateBoxMenu"), QString());
        QVERIFY(listed("templateBoxMenu").contains("(Delete Box)"));
        QVERIFY(choose("templateBoxMenu", "pasteTemplateBoxStyle"));
        QCOMPARE(m_editor->regionId(), QStringLiteral("main"));
    }

    // A template's menu acts on that template, which opens once the user chooses an item.
    void aTemplateOpensItsMenu()
    {
        QVERIFY(openTheme("lyrics"));
        const QString ours = m_editor->templateId(), builtIn = idText(builtInLyricsTemplate().id);
        QCOMPARE(opens("template_" + builtIn, "templateMenu"), QString());
        QCOMPARE(listed("templateMenu"), (QStringList{"New Template", "Duplicate"}));
        QVERIFY(choose("templateMenu", "duplicateTemplateItem"));
        const QString copy = m_editor->templateId();
        QVERIFY(copy != ours && copy != builtIn && !m_editor->builtIn());
        layOut();

        QCOMPARE(opens("template_" + ours, "templateMenu"), QString());
        QCOMPARE(listed("templateMenu"), (QStringList{"New Template", "Duplicate", "Rename…", "-", "Delete…"}));
        QVERIFY(choose("templateMenu", "renameTemplateItem"));
        QCOMPARE(m_editor->templateId(), ours);
        QTRY_VERIFY(at("templateName")->hasActiveFocus());
        QCOMPARE(at("templateName")->property("selectedText").toString(), QStringLiteral("Ours"));

        // Delete asks first, as its button does.
        QCOMPARE(opens("template_" + copy, "templateMenu"), QString());
        QVERIFY(choose("templateMenu", "deleteTemplateItem"));
        QCOMPARE(m_editor->templateId(), copy);
        QTRY_VERIFY(menu("confirmDeleteTemplate")->property("opened").toBool());
        QVERIFY(m_templates->templates().contains(QUuid::fromString(copy)));
    }

    void headingsAndEmptySpaceOfferANewTemplate()
    {
        QVERIFY(openTheme("lyrics"));
        QCOMPARE(opens("stageTemplateHeader", "templateMenu"), QString());
        QCOMPARE(listed("templateMenu"), (QStringList{"New Stage Layout", "Expand"}));
        QVERIFY(close("templateMenu"));
        QQuickItem *sections = at("templateSections");
        QCOMPARE(opens(sections->mapToScene(QPointF(60, sections->height() - 8)).toPoint(), "newTemplateMenu"), QString());
        QCOMPARE(listed("newTemplateMenu"), (QStringList{"New Template", "New Scripture Template", "New Title Template",
                                                         "New Lower Third", "New Stage Layout"}));
        QVERIFY(choose("newTemplateMenu", "newTemplateItem_title"));
        QCOMPARE(m_editor->kind(), QStringLiteral("title"));
    }

    // Where there is no box, the menu has what the template can be given. Around the slide, the canvas's menu opens.
    void theCanvasHasAMenuForTheSlideAndOneAroundIt()
    {
        QVERIFY(openTheme("lyrics"));
        const QPoint corner = at("editSlideArtboard")->mapToScene(QPointF(6, 6)).toPoint();
        QCOMPARE(opens(corner, "templateSurfaceMenu"), QString());
        QCOMPARE(listed("templateSurfaceMenu"), (QStringList{"Add Text Box", "(Paste Box)", "-", "Background…", "(Clear Background)", "-",
                                                             "Duplicate Template"}));
        QVERIFY(choose("templateSurfaceMenu", "addTextBoxItem"));
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text"}));
        QCOMPARE(opens(corner, "templateSurfaceMenu"), QString());
        QVERIFY(choose("templateSurfaceMenu", "templateBackgroundItem"));
        QTRY_VERIFY(menu("templateBackgroundPicker")->property("opened").toBool());
        QVERIFY(close("templateBackgroundPicker"));

        const QPoint around = at("canvasViewport")->mapToScene(QPointF(8, at("canvasViewport")->height() - 8)).toPoint();
        QCOMPARE(opens(around, "canvasViewMenu"), QString());
        QVERIFY(listed("canvasViewMenu").contains("*Fit"));
        QVERIFY(choose("canvasViewMenu", "viewZoom50"));
        QCOMPARE(at("templateCanvas")->property("zoomScale").toDouble(), 0.5);
        const bool grid = at("canvasGridOverlay")->isVisible();
        QCOMPARE(opens(around, "canvasViewMenu"), QString());
        QVERIFY(listed("canvasViewMenu").contains("*50%") && listed("canvasViewMenu").contains(grid ? "*Grid Overlay" : "Grid Overlay"));
        QVERIFY(choose("canvasViewMenu", "viewGrid"));
        QCOMPARE(at("canvasGridOverlay")->isVisible(), !grid);

        QVERIFY(!m_editor->create("Stage", "stage").isEmpty());
        layOut();
        QQuickItem *boxes = at("templateObjectsList");
        const int count = int(m_editor->regions().size());
        for (int i = 0; i < count - 1; ++i)   // so the list has space below its rows
            m_editor->removeRegion();
        layOut();
        QCOMPARE(opens(boxes->mapToScene(QPointF(60, boxes->height() - 6)).toPoint(), "templateSurfaceMenu"), QString());
        QCOMPARE(listed("templateSurfaceMenu"), (QStringList{"Add Box", "(Paste Box)", "-", "Background…", "-", "Duplicate Template"}));
    }

    // #642. Each item runs its command on the box that was right-clicked.
    void aBoxIsCutCopiedPastedDuplicatedAndOrdered()
    {
        QVERIFY(openTheme("lyrics"));
        m_editor->addRegion("fixed_text");
        m_editor->selectRegion("main");
        const auto chooses = [this](const QString &box, const QString &entry) {
            layOut();
            const QString problem = opens("templateObject_" + box, "templateBoxMenu");
            return problem.isEmpty() && choose("templateBoxMenu", entry);
        };
        QVERIFY(chooses("text", "duplicateBox"));
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text", "text2"}));
        QCOMPARE(m_editor->regionId(), QStringLiteral("text2"));
        QVERIFY(chooses("text", "bringBoxToFront"));
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text2", "text"}));
        QVERIFY(chooses("text", "sendBoxToBack"));
        QCOMPARE(regionIds(*m_editor), (QStringList{"text", "main", "text2"}));
        QVERIFY(chooses("text", "cutBox"));
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text2"}));
        QVERIFY(chooses("main", "pasteBox"));
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text2", "text"}));
        QVERIFY(chooses("text2", "copyBox"));
        layOut();
        QCOMPARE(opens(at("editSlideArtboard")->mapToScene(QPointF(6, 6)).toPoint(), "templateSurfaceMenu"), QString());
        QVERIFY(choose("templateSurfaceMenu", "pasteBoxItem"));
        QCOMPARE(regionIds(*m_editor), (QStringList{"main", "text2", "text", "text3"}));
    }

    // The menu shows a key only for the picked box, and only if the key would act on it. A disabled item says why.
    void aBoxsMenuShowsItsKeysAndWhatStopsAnItem()
    {
        QVERIFY(openTheme("lyrics"));
        m_editor->addRegion("fixed_text");
        layOut();
        const auto keys = [this](const QString &box) {
            QStringList out{opens("templateObject_" + box, "templateBoxMenu")};
            for (const char *entry : {"cutBox", "copyBox", "pasteBox", "duplicateBox", "deleteBox"})
                out << menu("templateBoxMenu")->findChild<QObject *>(entry)->property("shortcutText").toString();
            return out.join(QString()) + (close("templateBoxMenu") ? QString() : QStringLiteral(" stays open"));
        };
        const QString all = QStringLiteral("⌘X⌘C⌘V⌘D⌫");
        QCOMPARE(keys("text"), QStringLiteral("⌘V"));   // selected, but not picked; Paste needs no box
        QTest::mouseClick(m_window, Qt::LeftButton, {}, centreOf(*at("templateObject_text")));
        QCOMPARE(keys("text"), all);
        QCOMPARE(keys("main"), QStringLiteral("⌘V"));
        at("templateObjectsList")->forceActiveFocus();
        QCOMPARE(keys("text"), QStringLiteral("⌘C⌘V⌘D"));
        at("templateInspector")->setProperty("tab", "box");   // a hidden field can't keep the focus
        at("regionName")->forceActiveFocus();
        QVERIFY(at("regionName")->isVisible() && at("regionName")->hasActiveFocus());
        QCOMPARE(keys("text"), QString());
        // While a menu is open over a name being typed, the user is still typing (#573).
        QCOMPARE(opens("templateObject_text", "templateBoxMenu"), QString());
        QVERIFY(!at("themeView")->property("copyKeyMeansBox").toBool());
        QVERIFY(close("templateBoxMenu"));
        QVERIFY(at("regionName")->hasActiveFocus());
        at("templateObjectsList")->forceActiveFocus();
        QVERIFY(at("themeView")->property("copyKeyMeansBox").toBool());

        const auto reason = [this](const char *entry) {
            return menu("templateBoxMenu")->findChild<QObject *>(entry)->property("toolTip").toString();
        };
        QCOMPARE(opens("templateObject_main", "templateBoxMenu"), QString());
        QVERIFY(reason("cutBox").contains("can't be deleted"));
        QVERIFY(reason("duplicateBox").contains("only one"));
        QCOMPARE(reason("pasteBox"), QStringLiteral("Copy a box first."));
    }

    // A built-in template can't be changed, so its boxes can only be copied.
    void aBuiltInsBoxCanOnlyBeCopied()
    {
        QVERIFY(openTheme("lyrics"));
        m_editor->select(idText(builtInLyricsTemplate().id));
        QVERIFY(m_editor->builtIn());
        layOut();
        QCOMPARE(opens("boxMenuTarget_main", "templateBoxMenu"), QString());
        QCOMPARE(listed("templateBoxMenu"), (QStringList{"(Cut Box)", "Copy Box", "(Paste Box)", "(Duplicate Box)", "-",
                                                         "Copy Text Style"}));
        QVERIFY(choose("templateBoxMenu", "copyBox"));
        QCOMPARE(opens(at("editSlideArtboard")->mapToScene(QPointF(6, 6)).toPoint(), "templateSurfaceMenu"), QString());
        QCOMPARE(listed("templateSurfaceMenu"), (QStringList{"(Paste Box)", "-", "Duplicate Template"}));
        QVERIFY(menu("templateSurfaceMenu")->findChild<QObject *>("pasteBoxItem")->property("toolTip").toString().contains("built in"));
    }
};

QTEST_MAIN(EditorMenusTest)
#include "tst_editormenus.moc"
