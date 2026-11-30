#include "operatorharness.h"

#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// The operator window's modes (#154): Show, Edit, Reflow and Theme. Only Show drives the
// live output from the keyboard; a mode whose view isn't ready can't be chosen.
class ModesTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { useTestKeychainEntry(); }
    void init() { initHarness(); }
    void cleanup() { m_engine.reset(); }

    void disabledModesCantBeChosen()
    {
        QQuickWindow *window = liveOperatorWindow();
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
        QQuickItem *editButton = item(window, "modeEditButton");
        QVERIFY(!editButton->isEnabled());
        click(window, editButton);
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        setMode(window, "edit");
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
    }

    void anAvailableModeIsChosenByItsButtonOrCommandNumber()
    {
        QQuickWindow *window = liveOperatorWindow();
        makeAvailable(window, {"editView", "themeView"});
        click(window, item(window, "modeEditButton"));
        QCOMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        QTest::keyClick(window, Qt::Key_4, Qt::ControlModifier);
        QCOMPARE(window->property("mode").toString(), QStringLiteral("theme"));
        QTest::keyClick(window, Qt::Key_3, Qt::ControlModifier);   // Reflow isn't ready
        QCOMPARE(window->property("mode").toString(), QStringLiteral("theme"));
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QCOMPARE(window->property("mode").toString(), QStringLiteral("show"));
    }

    // No key drives the live output outside Show, the clicker's Page keys and Esc included.
    void liveKeysAreInertOutsideShow()
    {
        QQuickWindow *window = liveOperatorWindow();
        makeAvailable(window, {"editView"});
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), 1);
        setMode(window, "edit");
        QCOMPARE(window->property("mode").toString(), QStringLiteral("edit"));
        for (const Qt::Key key : {Qt::Key_Right, Qt::Key_Down, Qt::Key_Space, Qt::Key_PageDown,
                                  Qt::Key_Left, Qt::Key_Up, Qt::Key_PageUp, Qt::Key_Return,
                                  Qt::Key_C, Qt::Key_B, Qt::Key_Escape})
            QTest::keyClick(window, key);
        QTest::keyClick(window, Qt::Key_C, Qt::ShiftModifier);   // the next Chorus
        QCOMPARE(m_live->slideIndex(), 1);
        QVERIFY(!m_live->textCleared() && !m_live->backgroundCleared());

        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), 2);
    }

    // Esc while typing only leaves the field; with no field focused it clears everything.
    void escWhileTypingLeavesTheFieldWithoutClearing()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *search = item(window, "songSearch");
        click(window, search);
        QTRY_VERIFY(search->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!search->hasActiveFocus());
        QVERIFY(!m_live->textCleared() && !m_live->backgroundCleared());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(m_live->textCleared());
    }

    // A field focused in one mode mustn't keep the keys after a switch: back in Show, Space
    // drives the slides instead of typing into the search.
    void switchingModesLeavesTextFields()
    {
        QQuickWindow *window = liveOperatorWindow();
        makeAvailable(window, {"editView"});
        QQuickItem *search = item(window, "songSearch");
        click(window, search);
        QTRY_VERIFY(search->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QVERIFY(!search->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
        QCOMPARE(search->property("text").toString(), QString());
    }

    // Typing the song editor hasn't taken yet (a title before Return) is saved when the
    // operator leaves Edit, and when the operator window closes.
    void leavingEditSavesPendingTyping_data()
    {
        QTest::addColumn<bool>("closeWindow");
        QTest::newRow("switch to Show") << false;
        QTest::newRow("close the window") << true;
    }

    void leavingEditSavesPendingTyping()
    {
        QFETCH(bool, closeWindow);
        QQuickWindow *window = liveOperatorWindow();
        makeAvailable(window, {"editView"});
        setMode(window, "edit");
        QVERIFY(QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songs->selectedId())));
        auto *editorWindow = window->findChild<QQuickWindow *>("songEditorWindow");
        QVERIFY(editorWindow && QTest::qWaitForWindowActive(editorWindow));
        QQuickItem *title = findItem(editorWindow->contentItem(), "songTitle");
        title->forceActiveFocus();
        for (const char ch : QByteArray(" Renamed"))
            QTest::keyClick(editorWindow, ch);
        QCOMPARE(title->property("text").toString(), QStringLiteral("Amazing Grace Renamed"));

        if (closeWindow) {
            // Closing quits the app; a test has nothing to quit.
            QObject::disconnect(m_engine.get(), &QQmlEngine::quit, nullptr, nullptr);
            window->close();
        } else {
            setMode(window, "show");
        }
        QCOMPARE(m_songs->songs().value(0).toMap().value("title").toString(),
                 QStringLiteral("Amazing Grace Renamed"));
    }

private:
    static void setMode(QQuickWindow *window, const QString &mode)
    {
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, mode)));
    }

    // The Edit, Reflow and Theme views are stubs until their issues land; these tests stand
    // in for a ready view.
    static void makeAvailable(QQuickWindow *window, const QStringList &views)
    {
        for (const QString &name : views)
            QVERIFY(item(window, name)->setProperty("available", true));
    }
};

QTEST_MAIN(ModesTest)
#include "tst_modes.moc"
