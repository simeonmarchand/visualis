#include "operatorharness.h"

#include "library/globalsearch.h"

#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// The toolbar search (#160): Cmd+F, the SearchPanel popover off the field, and its Open,
// Add to service and Show actions. A result never goes live without Show.
class SearchPanelTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { useTestKeychainEntry(); }
    void init()
    {
        QVERIFY(initHarness());
        m_search = m_engine->singletonInstance<GlobalSearch *>("Visualis.Ui", "GlobalSearch");
        QVERIFY(m_search);
    }
    void cleanup() { m_engine.reset(); }

    // Cmd+F reaches the field from any mode; the panel it opens isn't a dialog, so it
    // doesn't hold the keys (the field does, while it has focus).
    void commandFFocusesTheSearchFromAnyMode()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *field = item(window, "globalSearchField");
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(field->hasActiveFocus());
        typeText(window, "grace");
        QCOMPARE(m_search->query(), QStringLiteral("grace"));
        QTRY_VERIFY(panel(window)->property("visible").toBool());
        QVERIFY(!window->property("dialogOpen").toBool());

        QTest::keyClick(window, Qt::Key_Escape);
        item(window, "editView")->setProperty("available", true);
        QVERIFY(QMetaObject::invokeMethod(window, "setMode", Q_ARG(QString, "edit")));
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(field->hasActiveFocus());
    }

    // Esc leaves the field and closes the panel; it's the next Esc, with no field focused,
    // that clears the output.
    void escClosesThePanelWithoutClearing()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *field = searchFor(window, "grace");
        QTRY_VERIFY(panel(window)->property("visible").toBool());

        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!field->hasActiveFocus());
        QTRY_VERIFY(!panel(window)->property("visible").toBool());
        QVERIFY(!m_live->textCleared() && !m_live->backgroundCleared());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(m_live->textCleared());
    }

    // A click elsewhere does what it does, closes the panel and leaves the field, so the
    // keys drive the output again.
    void aClickOutsideClosesThePanelAndLeavesTheField()
    {
        QQuickWindow *window = liveOperatorWindow();
        QQuickItem *field = searchFor(window, "grace");
        QTRY_VERIFY(panel(window)->property("visible").toBool());

        click(window, item(window, "toggleRightRail"));
        QVERIFY(!window->property("rightRailVisible").toBool());   // the click still lands
        QTRY_VERIFY(!panel(window)->property("visible").toBool());
        QVERIFY(!field->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(m_live->slideIndex(), 1);
    }

private:
    // Cmd+F and `text` typed into the toolbar search.
    static QQuickItem *searchFor(QQuickWindow *window, const QString &text)
    {
        QQuickItem *field = item(window, "globalSearchField");
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        if (!QTest::qWaitFor([field] { return field->hasActiveFocus(); }))
            qFatal("the search field didn't take focus");
        typeText(window, text);
        return field;
    }

    static void typeText(QQuickWindow *window, const QString &text)
    {
        for (const QChar ch : text)
            QTest::keyClick(window, ch.toLatin1());
    }

    static QObject *panel(QQuickWindow *window)
    {
        QObject *found = window->findChild<QObject *>("searchPanel");
        if (!found)
            qFatal("no search panel");
        return found;
    }

    GlobalSearch *m_search = nullptr;
};

QTEST_MAIN(SearchPanelTest)
#include "tst_searchpanel.moc"
