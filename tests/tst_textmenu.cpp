#include <QClipboard>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include <memory>

#include "quickitems.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

// Tests the right-click menu of text being edited (#571), which is TextMenuTarget and its TextMenu. tst_menutarget
// tests what it shares with every other right-click menu.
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
    QObject *menuOf(const QString &editor) const { return m_window->findChild<QObject *>(editor + "Menu"); }
    bool isOpen(const QString &editor) const { return menuOf(editor)->property("opened").toBool(); }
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
                component Target: TextMenuTarget {
                    anchors.fill: parent
                    editor: parent
                    key: parent.objectName
                    menu.objectName: parent.objectName + "Menu"
                }
                TextEdit { objectName: "edit"; width: 300; height: 100; text: "Amazing grace how sweet"; Target {} }
                TextArea { objectName: "area"; y: 150; width: 300; height: 100; text: "Amazing grace how sweet"; Target {} }
                TextField { objectName: "field"; y: 300; width: 300; text: "Amazing grace how sweet"; Target {} }
                TextField { objectName: "fixed"; y: 350; width: 300; readOnly: true; text: "Amazing grace"; Target {} }
                TextField { objectName: "secret"; y: 400; width: 300; echoMode: TextInput.Password; text: "Amazing"; Target {} }
                TextField { objectName: "empty"; y: 450; width: 300; Target {} }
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
        QQuickItem *text = editor(name);
        const auto choose = [&](const QString &entry) {
            return clickCentre(m_window.get(), popupItem(menuOf(name), entry))
                   && QTest::qWaitFor([&] { return !menuOf(name)->property("visible").toBool(); });
        };
        select(text, 0, 8);
        rightClick(at(text, 2));
        QTRY_VERIFY(isOpen(name));
        QVERIFY(choose("textMenuCut"));
        QCOMPARE(text->property("text").toString(), "grace how sweet");
        QCOMPARE(QGuiApplication::clipboard()->text(), "Amazing ");
        QVERIFY(text->hasActiveFocus());

        rightClick(at(text, 6));
        QTRY_VERIFY(isOpen(name));
        QVERIFY(choose("textMenuPaste"));
        QCOMPARE(text->property("text").toString(), "grace Amazing how sweet");

        rightClick(at(text, 6));
        QTRY_VERIFY(isOpen(name));
        QVERIFY(choose("textMenuSelectAll"));
        QCOMPARE(selection(text), qMakePair(0, 23));
        rightClick(at(text, 6));
        QTRY_VERIFY(isOpen(name));
        QVERIFY(!enabled(name, "textMenuSelectAll"));
        QVERIFY(choose("textMenuCopy"));
        QCOMPARE(QGuiApplication::clipboard()->text(), "grace Amazing how sweet");
        QCOMPARE(text->property("text").toString(), "grace Amazing how sweet");
    }

    void whatTheTextDoesntAllowIsDimmed()
    {
        select(editor("fixed"), 0, 7);
        rightClick(at(editor("fixed"), 2));
        QTRY_VERIFY(isOpen("fixed"));
        QVERIFY(!enabled("fixed", "textMenuCut") && !enabled("fixed", "textMenuPaste"));
        QVERIFY(enabled("fixed", "textMenuCopy"));

        select(editor("secret"), 0, 7);
        rightClick(centreOf(*editor("secret")) - QPoint(140, 0));
        QTRY_VERIFY(isOpen("secret"));
        QVERIFY(!enabled("secret", "textMenuCut") && !enabled("secret", "textMenuCopy"));

        QTest::keyClick(m_window.get(), Qt::Key_Escape);   // the menu covers the next field
        QTRY_VERIFY(!isOpen("secret"));
        rightClick(centreOf(*editor("empty")));
        QTRY_VERIFY(isOpen("empty"));
        QVERIFY(!enabled("empty", "textMenuSelectAll") && enabled("empty", "textMenuPaste"));
    }

    // Qt Quick Controls gives its text fields their own menu.
    void qtsOwnMenuStaysClosed()
    {
        rightClick(at(editor("area"), 3));
        QTRY_VERIFY(isOpen("area"));
        int open = 0;
        for (QObject *menu : m_window->findChildren<QObject *>()) {
            if (menu->inherits("QQuickMenu") && menu->property("visible").toBool())
                ++open;
        }
        QCOMPARE(open, 1);
        QCOMPARE(QGuiApplication::topLevelWindows().size(), 1);   // Qt's opens in its own window
    }
};

QTEST_MAIN(TextMenuTest)
#include "tst_textmenu.moc"
