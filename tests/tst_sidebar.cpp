#include "operatorharness.h"

#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// The sidebar's source list (#157): the library (Songs, Media), every service with the live
// one badged, and the open service's items with collapsible headers and one filter.
class SidebarTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { useTestKeychainEntry(); }
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // Ported from tst_operator's servicePicker check (#145): a click opens the service, and
    // the open row follows ServiceList.openId however the service was opened.
    void clickingAServiceRowOpensItAndTheOpenRowFollows()
    {
        QVERIFY(m_services->createService("First Service"));
        const QString first = m_services->openId();
        QVERIFY(m_services->createService("Second Service"));
        const QString second = m_services->openId();
        QQuickWindow *window = activeOperatorWindow();

        click(window, serviceRow(window, first));
        QCOMPARE(m_services->openId(), first);
        QVERIFY(serviceRow(window, first)->property("isOpen").toBool());
        QVERIFY(!serviceRow(window, second)->property("isOpen").toBool());

        QVERIFY(m_services->createService("Third Service"));
        const QString third = m_services->openId();
        QTRY_VERIFY(serviceRow(window, third)->property("isOpen").toBool());
        QVERIFY(!serviceRow(window, first)->property("isOpen").toBool());
        QVERIFY(m_services->openService(second));
        QTRY_VERIFY(serviceRow(window, second)->property("isOpen").toBool());
        QVERIFY(!serviceRow(window, third)->property("isOpen").toBool());
    }

    // The service menu moved onto the rows: it acts on the row's service. The C++ edits only
    // the open service (#130), so on another row the edits are off and Open opens it.
    void aServiceRowsMenuActsOnThatService()
    {
        QVERIFY(m_services->createService("Easter"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        QQuickWindow *window = activeOperatorWindow();
        QObject *menu = window->findChild<QObject *>("serviceMenu");
        QObject *rename = window->findChild<QObject *>("renameService");
        QObject *open = window->findChild<QObject *>("openService");
        QObject *nameDialog = window->findChild<QObject *>("serviceNameDialog");
        QVERIFY(menu && rename && open && nameDialog);

        rightClick(window, serviceRow(window, easter));
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(menu->property("serviceId").toString(), easter);
        QVERIFY(!rename->property("enabled").toBool());
        QVERIFY(open->property("enabled").toBool());
        QVERIFY(m_services->addHeader(christmas, "Welcome"));   // the open service changes
        QTest::qWait(50);
        QVERIFY(menu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(open, "triggered"));
        QCOMPARE(m_services->openId(), easter);
        QTRY_VERIFY(!menu->property("visible").toBool());

        rightClick(window, serviceRow(window, easter));
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(rename->property("enabled").toBool());
        QVERIFY(!open->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(rename, "triggered"));
        QTRY_VERIFY(nameDialog->property("visible").toBool());
        nameDialog->findChild<QObject *>("nameField")->setProperty("text", "Easter Sunday");
        QVERIFY(QMetaObject::invokeMethod(nameDialog, "accept"));
        QCOMPARE(m_services->openTitle(), QStringLiteral("Easter Sunday"));
        QTRY_COMPARE(serviceRow(window, easter)->property("text").toString(), QStringLiteral("Easter Sunday"));

        // Opened directly (as tst_operator's #130 tests do), the menu is the open service's.
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(m_services->openService(christmas));
        QVERIFY(QMetaObject::invokeMethod(menu, "open"));
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(menu->property("serviceId").toString(), christmas);
    }

    void theNewServiceButtonCreatesAndOpensAService()
    {
        QQuickWindow *window = activeOperatorWindow();
        QObject *nameDialog = window->findChild<QObject *>("serviceNameDialog");
        QVERIFY(nameDialog);
        click(window, item(window, "newService"));
        QTRY_VERIFY(nameDialog->property("visible").toBool());
        nameDialog->findChild<QObject *>("nameField")->setProperty("text", "Pentecost");
        QVERIFY(QMetaObject::invokeMethod(nameDialog, "accept"));
        QCOMPARE(m_services->openTitle(), QStringLiteral("Pentecost"));
        QTRY_VERIFY(serviceRow(window, m_services->openId())->property("isOpen").toBool());
    }

    // The service whose item is on screen is badged LIVE; a library song live badges none.
    void theLiveServicesRowIsBadged()
    {
        const QStringList songs = makeSongs({"Amazing Grace"});
        QVERIFY(m_services->createService("Christmas"));
        const QString christmas = m_services->openId();
        QVERIFY(m_services->createService("Easter"));
        const QString easter = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QQuickWindow *window = activeOperatorWindow();
        QVERIFY(!serviceRow(window, easter)->property("isLive").toBool());

        QVERIFY(m_live->goToItem(0, 0));
        QTRY_VERIFY(serviceRow(window, easter)->property("isLive").toBool());
        QVERIFY(!serviceRow(window, christmas)->property("isLive").toBool());

        m_songs->select(songs[0]);
        QVERIFY(m_songs->goLive(0));
        QTRY_VERIFY(!serviceRow(window, easter)->property("isLive").toBool());
    }

    // Importing a plan starts from the service menu too. Signed out, it's off; its dialog
    // stops the keys driving the output while it's up, as every dialog does.
    void planningCenterImportIsOnTheServiceMenu()
    {
        QQuickWindow *window = liveOperatorWindow();
        QObject *menu = window->findChild<QObject *>("serviceMenu");
        QObject *import = window->findChild<QObject *>("importFromPlanningCenter");
        QObject *picker = window->findChild<QObject *>("servicePlanPicker");
        QVERIFY(menu && import && picker);
        QVERIFY(QMetaObject::invokeMethod(menu, "open"));
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(!import->property("enabled").toBool());

        QVERIFY(QMetaObject::invokeMethod(import, "triggered"));
        QTRY_VERIFY(picker->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 0);
        QVERIFY(QMetaObject::invokeMethod(picker, "reject"));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
    }

private:
    static void rightClick(QQuickWindow *window, QQuickItem *item)
    {
        const QPointF centre = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
        QTest::mouseClick(window, Qt::RightButton, {}, centre.toPoint());
    }

    QQuickWindow *activeOperatorWindow()
    {
        QQuickWindow *window = loadOperatorWindow();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window))
            qFatal("operator window didn't activate");
        return window;
    }

    // The source list's row for service `id`; null when there's none within 2 s.
    static QQuickItem *serviceRow(QQuickWindow *window, const QString &id)
    {
        for (int waited = 0; waited < 2000; waited += 20) {
            for (int i = 0;; ++i) {
                QQuickItem *row = findItem(window->contentItem(), QStringLiteral("serviceRow%1").arg(i));
                if (!row)
                    break;
                if (row->property("serviceId").toString() == id)
                    return row;
            }
            QTest::qWait(20);
        }
        qFatal("no service row for %s", qPrintable(id));
    }
};

QTEST_MAIN(SidebarTest)
#include "tst_sidebar.moc"
