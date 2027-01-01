#include <QClipboard>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include <memory>

#include "menuhelpers.h"
#include "quickitems.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

// Tests the right-click menu of text being edited (#571, #573), and that an open menu doesn't end an edit. The bare
// TextEdit has a TextMenuTarget, and the other fields have the menu that every field shares. tst_menutarget tests the
// behavior that this menu shares with every other right-click menu.
class TextMenuTest : public QObject
{
    Q_OBJECT

private:
    QPoint at(QQuickItem *editor, int position) const
    {
        QRectF r;
        QMetaObject::invokeMethod(editor, "positionToRectangle", Q_RETURN_ARG(QRectF, r), Q_ARG(int, position));
        // A TextInput leaves its padding out of the rectangle.
        const double padding = editor->inherits("QQuickTextInput") ? editor->property("leftPadding").toDouble() : 0;
        return editor->mapToScene(r.center() + QPointF(padding + 2, 0)).toPoint();   // just inside the character after it
    }
    void rightClick(QPoint at) { QTest::mouseClick(m_window.get(), Qt::RightButton, {}, at); }
    QObject *menuOf(const QString &name) const
    {
        if (auto *own = m_window->findChild<QObject *>(name + "Menu"))
            return own;
        return m_engine->singletonInstance<QObject *>("Visualis.Ui", "RightClick")->findChild<QObject *>("textMenu");
    }
    bool isOpen(const QString &name) const
    {
        const QObject *menu = menuOf(name);
        return menu && menu->property("opened").toBool()
               && menu->property("editor").value<QQuickItem *>() == editor(name);
    }
    // Right-clicks a field at a character and chooses an item. Returns whether the menu then closed.
    bool choose(const QString &name, int position, const QString &entry)
    {
        rightClick(at(editor(name), position));
        return QTest::qWaitFor([&] { return isOpen(name); }) && chooseFromMenu(m_window.get(), menuOf(name), entry);
    }
    void type(const char *keys)
    {
        for (const char *key = keys; *key; ++key)
            QTest::keyClick(m_window.get(), *key);
    }
    QString text(const QString &name) const { return editor(name)->property("text").toString(); }
    QStringList log() const { return m_window->property("log").toStringList(); }
    bool enabled(const QString &editor, const QString &entry) const
    {
        return popupItem(menuOf(editor), entry)->isEnabled();
    }
    static QPair<int, int> selection(const QQuickItem *editor)
    {
        return {editor->property("selectionStart").toInt(), editor->property("selectionEnd").toInt()};
    }
    static void select(QQuickItem *editor, int start, int end)
    {
        QMetaObject::invokeMethod(editor, "select", Q_ARG(int, start), Q_ARG(int, end));
    }
    QQuickItem *editor(const QString &name) const { return findItem(m_window->contentItem(), name); }

    std::unique_ptr<QQmlApplicationEngine> m_engine;
    std::unique_ptr<QQuickWindow> m_window;

private slots:
    void init()
    {
        QGuiApplication::clipboard()->setText("pasted");
        m_engine = std::make_unique<QQmlApplicationEngine>();
        QQmlComponent component(m_engine.get());
        component.setData(R"(
            import QtQuick
            import QtQuick.Controls.Basic
            import Visualis.Ui
            Window {
                width: 800; height: 600; visible: true
                property var log: []
                function note(what) { log = log.concat([what]) }
                TextEdit {
                    id: edit
                    objectName: "edit"; width: 300; height: 100; text: "Amazing grace how sweet"
                    TextMenuTarget { anchors.fill: parent; editor: edit; key: "edit"; menu: TextMenu { objectName: "editMenu"; editor: edit } }
                }
                TextArea { objectName: "area"; y: 150; width: 300; height: 100; text: "Amazing grace how sweet" }
                TextField {
                    objectName: "field"; y: 300; width: 300; text: "Amazing grace how sweet"
                    onEditingFinished: note("saved " + text)
                    onTextEdited: note("edited")
                    FieldFocus.onActiveChanged: note(FieldFocus.active ? "in" : "out")
                }
                TextField { objectName: "fixed"; y: 350; width: 300; readOnly: true; text: "Amazing grace" }
                TextField { objectName: "secret"; y: 400; width: 300; echoMode: TextInput.Password; text: "Amazing" }
                TextField { objectName: "empty"; y: 450; width: 300 }
                VStepper {
                    objectName: "stepper"; y: 500; width: 200; to: 1000; value: 425
                    onValueEdited: v => { note("value " + v); value = v }
                }
                Rectangle {
                    objectName: "row"
                    x: 400; y: 300; width: 380; height: 60
                    TextField { objectName: "inRow"; x: 20; y: 15; width: 200; text: "Amazing grace" }
                    MenuTarget { anchors.fill: parent; key: "row"; menuFor: () => rowMenu }
                }
                // This takes the focus, as the sidebar's rows do.
                Rectangle {
                    id: taking
                    objectName: "taking"
                    x: 400; y: 400; width: 380; height: 60
                    MenuTarget { anchors.fill: parent; key: "taking"; menuFor: () => { taking.forceActiveFocus(); return rowMenu } }
                }
                VSearchField { objectName: "search"; x: 400; y: 500; width: 200; text: "grace" }
                VMenu {
                    id: rowMenu
                    objectName: "rowMenu"
                    VMenuItem { objectName: "act"; text: "Act"; onTriggered: note("acted") }
                }
            })",
                          QUrl("qrc:/tst_textmenu/fields.qml"));
        m_window.reset(qobject_cast<QQuickWindow *>(component.create()));
        QVERIFY2(m_window, qPrintable(component.errorString()));
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
    }
    void cleanup()
    {
        m_window.reset();
        m_engine.reset();
    }

    void kinds()
    {
        QTest::addColumn<QString>("name");
        for (const char *name : {"edit", "area", "field"})
            QTest::newRow(name) << QString::fromLatin1(name);
    }

    void aClickOutsideTheSelectionMovesTheCaret_data() { kinds(); }
    void aClickOutsideTheSelectionMovesTheCaret()
    {
        QFETCH(QString, name);
        QQuickItem *text = editor(name);
        select(text, 0, 7);
        rightClick(at(text, 14));
        QTRY_VERIFY(isOpen(name));
        QCOMPARE(text->property("cursorPosition").toInt(), 14);
        QCOMPARE(selection(text), qMakePair(14, 14));
        QVERIFY(!enabled(name, "textMenuCut") && !enabled(name, "textMenuCopy"));
        QVERIFY(enabled(name, "textMenuPaste") && enabled(name, "textMenuSelectAll"));
    }

    void aClickInsideTheSelectionKeepsIt_data() { kinds(); }
    void aClickInsideTheSelectionKeepsIt()
    {
        QFETCH(QString, name);
        QQuickItem *text = editor(name);
        select(text, 8, 13);
        rightClick(at(text, 8));   // its first character
        QTRY_VERIFY(isOpen(name));
        QCOMPARE(selection(text), qMakePair(8, 13));
        QVERIFY(enabled(name, "textMenuCut") && enabled(name, "textMenuCopy"));
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QTRY_VERIFY(!isOpen(name));
        QCOMPARE(selection(text), qMakePair(8, 13));

        rightClick(at(text, 7));   // the space before it
        QCOMPARE(selection(text).first, selection(text).second);
    }

    // The editor has the focus again when the item acts, so the effects of losing the focus can't undo the edit.
    void theItemsEditTheText_data() { kinds(); }
    void theItemsEditTheText()
    {
        QFETCH(QString, name);
        QQuickItem *field = editor(name);
        select(field, 0, 8);
        QVERIFY(choose(name, 2, "textMenuCut"));
        QCOMPARE(text(name), "grace how sweet");
        QCOMPARE(QGuiApplication::clipboard()->text(), "Amazing ");
        QVERIFY(field->hasActiveFocus());

        QVERIFY(choose(name, 6, "textMenuPaste"));
        QCOMPARE(text(name), "grace Amazing how sweet");

        QVERIFY(choose(name, 6, "textMenuSelectAll"));
        QCOMPARE(selection(field), qMakePair(0, 23));
        QVERIFY(choose(name, 6, "textMenuCopy"));
        QCOMPARE(QGuiApplication::clipboard()->text(), "grace Amazing how sweet");

        select(field, 6, 14);
        QVERIFY(choose(name, 8, "textMenuDelete"));
        QCOMPARE(text(name), "grace how sweet");
        QCOMPARE(QGuiApplication::clipboard()->text(), "grace Amazing how sweet");
        QVERIFY(choose(name, 2, "textMenuUndo"));
        QCOMPARE(text(name), "grace Amazing how sweet");
        QVERIFY(choose(name, 2, "textMenuRedo"));
        QCOMPARE(text(name), "grace how sweet");
    }

    void whatTheTextDoesntAllowIsDimmedOrLeftOut()
    {
        rightClick(at(editor("field"), 2));
        QTRY_VERIFY(isOpen("field"));
        QCOMPARE(menuTexts(menuOf("field")), QStringList({"(Undo)", "(Redo)", "-", "(Cut)", "(Copy)", "Paste", "(Delete)", "Select All"}));
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QTRY_VERIFY(!isOpen("field"));

        select(editor("fixed"), 0, 7);
        rightClick(at(editor("fixed"), 2));
        QTRY_VERIFY(isOpen("fixed"));
        QCOMPARE(menuTexts(menuOf("fixed")), QStringList({"Copy", "Select All"}));
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QTRY_VERIFY(!isOpen("fixed"));

        select(editor("secret"), 0, 7);
        rightClick(centreOf(*editor("secret")) - QPoint(140, 0));
        QTRY_VERIFY(isOpen("secret"));
        QCOMPARE(menuTexts(menuOf("secret")), QStringList({"(Undo)", "(Redo)", "-", "(Cut)", "(Copy)", "Paste", "Delete", "(Select All)"}));
        QVERIFY(clickCentre(m_window.get(), popupItem(menuOf("secret"), "textMenuCopy")));
        QCOMPARE(QGuiApplication::clipboard()->text(), "pasted");
        QVERIFY(chooseFromMenu(m_window.get(), menuOf("secret"), "textMenuPaste"));
        QCOMPARE(text("secret"), "pasted");

        rightClick(centreOf(*editor("empty")));
        QTRY_VERIFY(isOpen("empty"));
        QVERIFY(!enabled("empty", "textMenuSelectAll") && enabled("empty", "textMenuPaste"));
    }

    // A field, such as a search field, can act on each edit that the operator makes. Edits from the menu count the same
    // as edits from the keys.
    void theMenusEditsCountAsTyping()
    {
        select(editor("field"), 0, 8);
        for (const char *entry : {"textMenuDelete", "textMenuUndo", "textMenuRedo", "textMenuPaste"}) {
            m_window->setProperty("log", QStringList());
            QVERIFY(choose("field", 2, entry));
            QVERIFY2(log().contains("edited"), entry);
            QVERIFY(!log().contains("out") && log().filter("saved").isEmpty());
        }
    }

    // A field saves when it loses the focus. An open menu has the focus, but a right-click alone must save nothing.
    void anOpenMenuDoesntEndTheEdit()
    {
        editor("field")->forceActiveFocus();
        select(editor("field"), 0, 7);
        type("Sweet");
        select(editor("field"), 0, 5);
        m_window->setProperty("log", QStringList());
        const QPoint row = centreOf(*editor("row")) + QPoint(120, 0);
        QCOMPARE(rightClickOpens(m_window.get(), row, m_window.get(), "rowMenu"), QString());
        QVERIFY(!editor("field")->hasActiveFocus());
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QTRY_VERIFY(!openMenu(m_window.get()));
        QVERIFY(editor("field")->hasActiveFocus());
        QCOMPARE(selection(editor("field")), qMakePair(0, 5));
        QCOMPARE(log(), QStringList());

        // The operator right-clicks again while the menu is open, then chooses an item. The field saves before the item
        // acts.
        rightClick(row);
        QTRY_VERIFY(openMenu(m_window.get()));
        rightClick(row - QPoint(0, 20));
        QTRY_VERIFY(menuOf("row")->property("opened").toBool());
        QCOMPARE(log(), QStringList());
        QVERIFY(chooseFromMenu(m_window.get(), menuOf("row"), "act"));
        QCOMPARE(log(), QStringList({"saved Sweet grace how sweet", "out", "acted", "in"}));
    }

    // A sidebar row takes the focus, so that the keys control the slides after the operator has searched. A field that
    // saves still keeps its edit open until the operator chooses an item.
    void aTargetThatTakesTheFocus()
    {
        editor("field")->forceActiveFocus();
        type("x");
        m_window->setProperty("log", QStringList());
        rightClick(centreOf(*editor("taking")));
        QTRY_VERIFY(openMenu(m_window.get()));
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QTRY_VERIFY(!openMenu(m_window.get()));
        QVERIFY(editor("field")->hasActiveFocus());
        QCOMPARE(log(), QStringList());
        rightClick(centreOf(*editor("taking")));
        QTRY_VERIFY(openMenu(m_window.get()));
        QVERIFY(chooseFromMenu(m_window.get(), menuOf("row"), "act"));
        QCOMPARE(log(), QStringList({"saved Amazing grace how sweetx", "out", "acted"}));
        QVERIFY(editor("taking")->hasActiveFocus());

        editor("search")->forceActiveFocus();
        rightClick(centreOf(*editor("taking")));
        QTRY_VERIFY(openMenu(m_window.get()));
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QTRY_VERIFY(!openMenu(m_window.get()));
        QVERIFY(editor("taking")->hasActiveFocus());
    }

    // The field can't take the focus back if it was hidden while the menu was open, so it saves then.
    void aFieldThatCantGoOnSavesWhenTheMenuCloses()
    {
        editor("field")->forceActiveFocus();
        type("x");
        m_window->setProperty("log", QStringList());
        rightClick(centreOf(*editor("row")) + QPoint(120, 0));
        QTRY_VERIFY(openMenu(m_window.get()));
        editor("field")->setVisible(false);
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QTRY_VERIFY(!openMenu(m_window.get()));
        QCOMPARE(log(), QStringList({"saved Amazing grace how sweetx", "out"}));
    }

    // A list that rebuilds its rows can destroy an open menu, and the menu then doesn't say that it closed. The edit
    // continues, and the field still saves later.
    void aMenuDestroyedWhileOpen()
    {
        editor("field")->forceActiveFocus();
        type("x");
        m_window->setProperty("log", QStringList());
        rightClick(centreOf(*editor("row")) + QPoint(120, 0));
        QTRY_VERIFY(openMenu(m_window.get()));
        delete menuOf("row");
        QTRY_VERIFY(editor("field")->hasActiveFocus());
        QCOMPARE(log(), QStringList());
        QTest::mouseClick(m_window.get(), Qt::LeftButton, {}, at(editor("fixed"), 2));
        QCOMPARE(log(), QStringList({"saved Amazing grace how sweetx", "out"}));
    }

    // A right-click on another field saves the first one, as a left click there does.
    void aClickOnAnotherFieldSavesTheFirst()
    {
        editor("field")->forceActiveFocus();
        type("x");
        m_window->setProperty("log", QStringList());
        rightClick(at(editor("fixed"), 2));
        QTRY_VERIFY(isOpen("fixed"));
        QCOMPARE(log(), QStringList({"saved Amazing grace how sweetx", "out"}));
    }

    // A stepper shows its value again when it loses the focus, and selects all its text when it gets the focus back.
    void aStepperKeepsItsSelection()
    {
        QQuickItem *input = findItem(editor("stepper"), "valueInput");
        QTest::mouseClick(m_window.get(), Qt::LeftButton, {}, centreOf(*input));
        input->setProperty("text", "4259");
        select(input, 3, 4);
        QRectF nine;
        QMetaObject::invokeMethod(input, "positionToRectangle", Q_RETURN_ARG(QRectF, nine), Q_ARG(int, 3));
        rightClick(input->mapToScene(nine.center()).toPoint() + QPoint(2, 0));
        QTRY_VERIFY(openMenu(m_window.get()));
        QCOMPARE(selection(input), qMakePair(3, 4));
        QVERIFY(chooseFromMenu(m_window.get(), openMenu(m_window.get()), "textMenuCut"));
        QCOMPARE(input->property("text").toString(), "425");
        QCOMPARE(QGuiApplication::clipboard()->text(), "9");
        QCOMPARE(log(), QStringList());
    }

    // A row's own target covers the fields in the row.
    void overAFieldTheMenuIsAboutItsText()
    {
        rightClick(at(editor("inRow"), 2));
        QTRY_VERIFY(isOpen("inRow"));
        QVERIFY(!menuOf("row")->property("visible").toBool());
    }

    // The operator can press, drag to an item and release, as in every right-click menu.
    void dragToAnItemAndLetGo()
    {
        const QPoint at(this->at(editor("field"), 3));
        QTest::mousePress(m_window.get(), Qt::RightButton, {}, at);
        QTRY_VERIFY(isOpen("field"));
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
        const QPoint all = centreOf(*popupItem(menuOf("field"), "textMenuSelectAll"));
        QTest::mouseMove(m_window.get(), all);
        QTest::mouseRelease(m_window.get(), Qt::RightButton, {}, all);
        QTRY_VERIFY(!isOpen("field"));
        QCOMPARE(selection(editor("field")), qMakePair(0, 23));
    }

    // The field doesn't hear that the button went up if the operator switched apps meanwhile. A left drag must still
    // select text there.
    void aMissedRelease()
    {
        QQuickItem *field = editor("field");
        QTest::mousePress(m_window.get(), Qt::RightButton, {}, at(field, 3));
        QTRY_VERIFY(isOpen("field"));
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QTRY_VERIFY(!isOpen("field"));
        QTest::mousePress(m_window.get(), Qt::LeftButton, {}, at(field, 0));
        QTest::mouseMove(m_window.get(), at(field, 4));
        QTest::mouseMove(m_window.get(), at(field, 7));
        QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, at(field, 7));
        QCOMPARE(selection(field).first, 0);
        QVERIFY(selection(field).second >= 7);
    }

    // Qt Quick Controls gives its text fields their own menu.
    void qtsOwnMenuStaysClosed()
    {
        rightClick(at(editor("area"), 3));
        QTRY_VERIFY(isOpen("area"));
        for (const QObject *menu : m_window->findChildren<QObject *>())
            QVERIFY(!menu->inherits("QQuickMenu") || !menu->property("visible").toBool());   // ours isn't the window's child
        QCOMPARE(QGuiApplication::topLevelWindows().size(), 1);   // Qt's opens in its own window
    }

    // A field without its own TextMenuTarget also has the menu (#573).
    void everyFieldHasTheMenu_data()
    {
        QTest::addColumn<QString>("type");
        for (const char *type : {"TextField", "TextArea", "VTextField", "VSearchField", "VStepper", "VLengthField"})
            QTest::newRow(type) << QString::fromLatin1(type);
    }
    void everyFieldHasTheMenu()
    {
        QFETCH(QString, type);
        QQmlComponent component(m_engine.get());
        component.setData(QStringLiteral(R"(
            import QtQuick
            import QtQuick.Controls
            import Visualis.Ui
            Window {
                width: 600; height: 500; visible: true
                readonly property string used: RightClick.key
                %1 { x: 20; y: 20; width: 300; %2 }
            })").arg(type, type == "VLengthField" ? "seconds: 90" : type == "VStepper" ? "value: 42" : "text: 'Amazing'")
                              .toUtf8(), QUrl("qrc:/tst_textmenu/one.qml"));
        const std::unique_ptr<QQuickWindow> window(qobject_cast<QQuickWindow *>(component.create()));
        QVERIFY2(window, qPrintable(component.errorString()));
        QVERIFY(QTest::qWaitForWindowExposed(window.get()));
        const QList<QQuickItem *> editors = textEditors(window->contentItem());
        QCOMPARE(editors.size(), type == "VLengthField" ? 2 : 1);
        for (QQuickItem *editor : editors) {
            QTest::mousePress(window.get(), Qt::RightButton, {}, centreOf(*editor));
            QObject *menu = openMenu(window.get());
            QVERIFY(menu);
            QCOMPARE(menu->property("editor").value<QQuickItem *>(), editor);
            QTest::mouseRelease(window.get(), Qt::RightButton, {}, centreOf(*editor));
            QTest::keyClick(window.get(), Qt::Key_Escape);
            QTRY_VERIFY(!openMenu(window.get()));
            QVERIFY(editor->hasActiveFocus());
        }
    }
};

QTEST_MAIN(TextMenuTest)
#include "tst_textmenu.moc"
