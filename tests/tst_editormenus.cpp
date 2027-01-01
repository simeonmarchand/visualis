#include "templateharness.h"

#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// The right-click menus of Theme and Edit (#571): that each place opens its own menu on the press and the right-click
// changes nothing, and that the items reach the commands that the buttons use. tst_slideeditorshell tests the menus on
// Edit's canvas, tst_textmenu the menu of text, and tst_menutarget what all right-click menus share.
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

    // Right-clicks a point. Returns "" if the menu opened on the press, stayed open and changed nothing.
    [[nodiscard]] QString opens(QPoint where, const QString &menuName)
    {
        const QVariantList before = state();
        QTest::mousePress(m_window, Qt::RightButton, {}, where);
        QObject *opened = menu(menuName);
        const bool onPress = opened && opened->property("visible").toBool();
        QTest::mouseRelease(m_window, Qt::RightButton, {}, where);
        if (!onPress)
            return menuName + QStringLiteral(" wasn't open when the button went down");
        if (!QTest::qWaitFor([&] { return opened->property("opened").toBool(); }))
            return QStringLiteral("letting go closed it");
        return state() == before ? QString() : QStringLiteral("the right-click changed something");
    }
    [[nodiscard]] QString opens(const QString &itemName, const QString &menuName)
    {
        QQuickItem *item = at(itemName);
        return item ? opens(centreOf(*item), menuName) : QStringLiteral("no ") + itemName;
    }

    // What the open menu lists. A separator is "-", a disabled item is in parentheses, and a checked one starts with "*".
    QStringList listed(const QString &menuName) const
    {
        QStringList texts;
        QObject *open = menu(menuName);
        for (int i = 0; i < open->property("count").toInt(); ++i) {
            QQuickItem *entry = nullptr;
            QMetaObject::invokeMethod(open, "itemAt", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, i));
            if (!entry->isVisible() || entry->height() <= 0)
                continue;
            const QString text = entry->property("text").toString();
            texts << (text.isEmpty() ? QStringLiteral("-") : entry->property("chosen").toBool() ? u'*' + text
                      : entry->isEnabled() ? text : u'(' + text + u')');
        }
        return texts;
    }
    [[nodiscard]] bool choose(const QString &menuName, const QString &entry)
    {
        QObject *open = menu(menuName);
        return clickCentre(m_window, popupItem(open, entry))
               && QTest::qWaitFor([&] { return !open->property("visible").toBool(); });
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
        const QStringList items{"Rename…", "Hide on the Stage", "-", "Bring Forward", "Send Backward", "Align", "-",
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
        QTest::keyClick(m_window, Qt::Key_Return);
        QTRY_COMPARE(m_editor->regionName(), QStringLiteral("New"));

        m_editor->selectRegion(boxes[0]);
        QCOMPARE(opens("templateObject_" + box, "templateBoxMenu"), QString());
        QVERIFY(choose("templateBoxMenu", "deleteBox"));
        QVERIFY(!regionIds(*m_editor).contains(box) && regionIds(*m_editor).contains(boxes[0]));
    }

    // A lyrics template's boxes have menus too, and the top one gets the click. "main" can't be deleted.
    void aLyricsTemplatesTopBoxGetsTheClick()
    {
        QVERIFY(openTheme("lyrics"));
        QCOMPARE(m_editor->addRegion("fixed_text"), QStringLiteral("text"));
        m_editor->setFixedText("Sing along");
        m_editor->selectRegion("main");
        layOut();
        QCOMPARE(opens("boxMenuTarget_text", "templateBoxMenu"), QString());
        QCOMPARE(menu("templateBoxMenu")->property("boxId").toString(), QStringLiteral("text"));
        QCOMPARE(listed("templateBoxMenu"), (QStringList{"Rename…", "-", "(Bring Forward)", "Send Backward", "Align", "-",
                                                         "Copy Text Style", "(Paste Text Style)", "-", "Delete Box"}));
        QVERIFY(choose("templateBoxMenu", "copyTemplateBoxStyle"));
        QVERIFY(m_editor->hasCopiedStyle());
        QCOMPARE(m_editor->regionId(), QStringLiteral("text"));

        QCOMPARE(opens("templateObject_main", "templateBoxMenu"), QString());
        QVERIFY(listed("templateBoxMenu").contains("(Delete Box)"));
        QVERIFY(choose("templateBoxMenu", "pasteTemplateBoxStyle"));
        QCOMPARE(m_editor->regionId(), QStringLiteral("main"));
    }

    // A template's menu is about that template, which opens once an item is chosen.
    void aTemplateOpensItsMenu()
    {
        QVERIFY(openTheme("lyrics"));
        const QString ours = m_editor->templateId(), builtIn = idText(builtInLyricsTemplate().id);
        QCOMPARE(opens("template_" + builtIn, "templateMenu"), QString());
        QCOMPARE(listed("templateMenu"), (QStringList{"New template", "Duplicate"}));
        QVERIFY(choose("templateMenu", "duplicateTemplateItem"));
        const QString copy = m_editor->templateId();
        QVERIFY(copy != ours && copy != builtIn && !m_editor->builtIn());
        layOut();

        QCOMPARE(opens("template_" + ours, "templateMenu"), QString());
        QCOMPARE(listed("templateMenu"), (QStringList{"New template", "Duplicate", "Rename…", "-", "Delete…"}));
        QVERIFY(choose("templateMenu", "renameTemplateItem"));
        QCOMPARE(m_editor->templateId(), ours);
        QTRY_VERIFY(at("templateName")->hasActiveFocus());
        QCOMPARE(at("templateName")->property("selectedText").toString(), QStringLiteral("Ours"));

        // Delete asks, as its button does.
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
        QCOMPARE(listed("templateMenu"), (QStringList{"New stage layout", "Expand"}));
        QVERIFY(close("templateMenu"));
        QQuickItem *sections = at("templateSections");
        QCOMPARE(opens(sections->mapToScene(QPointF(60, sections->height() - 8)).toPoint(), "newTemplateMenu"), QString());
        QCOMPARE(listed("newTemplateMenu"), (QStringList{"New template", "New scripture template", "New title template",
                                                         "New lower third", "New stage layout"}));
        QVERIFY(choose("newTemplateMenu", "newTemplateItem_title"));
        QCOMPARE(m_editor->kind(), QStringLiteral("title"));
    }

    // Where no box is, the menu has what the template can get. Around the slide, it's about the canvas.
    void theCanvasHasAMenuForTheSlideAndOneAroundIt()
    {
        QVERIFY(openTheme("lyrics"));
        const QPoint corner = at("editSlideArtboard")->mapToScene(QPointF(6, 6)).toPoint();
        QCOMPARE(opens(corner, "templateSurfaceMenu"), QString());
        QCOMPARE(listed("templateSurfaceMenu"), (QStringList{"Add Text Box", "-", "Background…", "(Clear Background)", "-",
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
        QCOMPARE(listed("templateSurfaceMenu"), (QStringList{"Add Box", "-", "Background…", "-", "Duplicate Template"}));
    }

    // A built-in template can't be changed, so its boxes offer only what works.
    void aBuiltInsBoxOffersOnlyItsStyle()
    {
        QVERIFY(openTheme("lyrics"));
        m_editor->select(idText(builtInLyricsTemplate().id));
        QVERIFY(m_editor->builtIn());
        layOut();
        QCOMPARE(opens("boxMenuTarget_main", "templateBoxMenu"), QString());
        QCOMPARE(listed("templateBoxMenu"), QStringList{"Copy Text Style"});
        QVERIFY(close("templateBoxMenu"));
        QCOMPARE(opens(at("editSlideArtboard")->mapToScene(QPointF(6, 6)).toPoint(), "templateSurfaceMenu"), QString());
        QCOMPARE(listed("templateSurfaceMenu"), QStringList{"Duplicate Template"});
    }
};

QTEST_MAIN(EditorMenusTest)
#include "tst_editormenus.moc"
