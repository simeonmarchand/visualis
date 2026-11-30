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

private:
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
