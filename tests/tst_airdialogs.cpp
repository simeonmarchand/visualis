#include "operatorharness.h"
#include "output/outputcontroller.h"

#include <QGuiApplication>
#include <QScreen>
#include <QSettings>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Tests the questions before an output closes or goes black (#580), in the operator window. tst_airquestions
// tests when they're asked. This test runs on three offscreen displays, as tst_outputdisplays does, so the
// audience and the stage each have one.
class AirDialogsTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { QCOMPARE(QGuiApplication::screens().size(), 3); }

    void init()
    {
        QSettings().remove("outputs");
        QVERIFY(initHarness());
    }

    void cleanup() { m_engine.reset(); }

    // Every way to quit asks first while something is live (#580). No output closes while the question is
    // unanswered. This test never answers Quit. tst_airquestions covers that answer.
    void everyWayToQuitAsksFirst_data()
    {
        QTest::addColumn<QString>("way");
        for (const char *way : {"menu", "window", "system"})
            QTest::newRow(way) << QString::fromLatin1(way);
    }
    void everyWayToQuitAsksFirst()
    {
        QFETCH(QString, way);
        QQuickWindow *window = liveOperatorWindow();
        auto *audience = window->findChild<QQuickWindow *>("audienceOutput");
        QObject *question = window->findChild<QObject *>("quitDialog");
        QVERIFY(question && audience->isVisible());
        if (way == "menu") {
            auto *action = window->findChild<QObject *>("quitAction");
            QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        } else if (way == "window") {
            QVERIFY(!window->close());
        } else {   // as the Dock sends it
            QEvent quit(QEvent::Quit);
            QCoreApplication::sendEvent(qApp, &quit);
            QVERIFY(!quit.isAccepted());
        }
        QTRY_VERIFY(question->property("opened").toBool());
        QCOMPARE(question->property("title").toString(), QStringLiteral("Quit while \"Amazing Grace\" is on screen?"));
        QVERIFY(window->isVisible() && audience->isVisible());
        snapshot(window, "quit");

        QTest::keyClick(window, Qt::Key_Return);   // Cancel is the default
        QTRY_VERIFY(!question->property("visible").toBool());
        QVERIFY(window->isVisible() && audience->isVisible());
        QCOMPARE(m_live->slideIndex(), 0);
        QVERIFY(!m_live->textCleared());
    }

    // Asking to quit again brings the operator window back with the question, in case Settings covers it.
    void quittingAgainShowsTheOpenQuestion()
    {
        QQuickWindow *window = liveOperatorWindow();
        QObject *question = window->findChild<QObject *>("quitDialog");
        QVERIFY(!window->close());
        QTRY_VERIFY(question->property("opened").toBool());
        window->showMinimized();
        QTRY_COMPARE(window->visibility(), QWindow::Minimized);
        QVERIFY(!window->close());
        QTRY_VERIFY(window->visibility() != QWindow::Minimized);
        QVERIFY(question->property("visible").toBool());
    }

    // The live keys work while a question is open (#580), even if the operator was typing.
    void theLiveKeysWorkWhileAQuestionIsOpen()
    {
        QQuickWindow *window = liveOperatorWindow();
        QObject *question = window->findChild<QObject *>("quitDialog");
        const auto ask = [&] {
            window->close();
            return QTest::qWaitFor([question] { return question->property("opened").toBool(); });
        };
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(window->property("editingText").toBool());
        QVERIFY(ask());

        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->slideIndex(), 1);
        QTest::keyClick(window, Qt::Key_PageDown);   // as a clicker
        QCOMPARE(m_live->slideIndex(), 2);
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(m_live->slideIndex(), 1);
        QTest::keyClick(window, Qt::Key_Period);
        QCOMPARE(m_live->cover(), LiveState::Cover::Black);
        QVERIFY(question->property("visible").toBool());   // the stage still shows the slide
        QTest::keyClick(window, Qt::Key_Period);
        QCOMPARE(m_live->cover(), LiveState::Cover::None);

        // Esc cancels the question, so it doesn't clear the screen.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!question->property("visible").toBool());
        QVERIFY(!m_live->textCleared());

        // The text follows what's live, and the question closes once nothing is live.
        QVERIFY(ask());
        QVERIFY(m_songs->createFromPaste("Joy to the World", kLyrics));
        QVERIFY(m_songs->goLive(0));
        QCOMPARE(question->property("title").toString(), QStringLiteral("Quit while \"Joy to the World\" is on screen?"));
        QTest::keyClick(window, Qt::Key_C);
        QVERIFY(m_live->textCleared());
        QTRY_VERIFY(!question->property("visible").toBool());
        QVERIFY(window->isVisible());
    }

    // Esc and Return still cancel the question when an output's window is in front.
    void anOutputsWindowCancelsTheQuestionToo()
    {
        QQuickWindow *window = liveOperatorWindow();
        auto *audience = window->findChild<QQuickWindow *>("audienceOutput");
        QObject *question = window->findChild<QObject *>("quitDialog");
        for (Qt::Key key : {Qt::Key_Escape, Qt::Key_Return}) {
            window->close();
            QTRY_VERIFY(question->property("opened").toBool());
            audience->requestActivate();
            QVERIFY(QTest::qWaitForWindowActive(audience));
            QTest::keyClick(audience, Qt::Key_Space);
            QTest::keyClick(audience, key);
            QTRY_VERIFY(!question->property("visible").toBool());
            QVERIFY(!m_live->textCleared());
        }
        QCOMPARE(m_live->slideIndex(), 2);
    }

    // The pill, the key and the Displays page each ask before turning the audience output off (#580). Turning
    // it back on doesn't ask. Turning the stage off or on never asks.
    void turningTheAudienceOffAsksFirst_data()
    {
        QTest::addColumn<QString>("way");
        for (const char *way : {"pill", "key", "settings"})
            QTest::newRow(way) << QString::fromLatin1(way);
    }
    void turningTheAudienceOffAsksFirst()
    {
        QFETCH(QString, way);
        QQuickWindow *window = liveOperatorWindow();
        auto *outputs = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        QQuickWindow *settings = way == "settings" ? openDisplaysPage(window) : nullptr;
        QObject *question = settings ? settings->findChild<QObject *>("displaysAudienceOffDialog")
                                     : window->findChild<QObject *>("audienceOffDialog");
        QVERIFY(question);
        const auto toggle = [&](const QString &role) {
            if (way == "pill")
                click(window, item(window, role + "OutputToggle"));
            else if (way == "key")
                QTest::keyClick(window, role == "audience" ? Qt::Key_1 : Qt::Key_2, Qt::ControlModifier | Qt::ShiftModifier);
            else
                QMetaObject::invokeMethod(findItem(settings->contentItem(), role + "OnOffButton"), "clicked");
        };
        toggle("stage");
        QTRY_COMPARE(outputs->turnedOff(), QStringList{"stage"});
        QVERIFY(!question->property("visible").toBool());

        toggle("audience");
        QTRY_VERIFY(question->property("opened").toBool());
        QCOMPARE(outputs->turnedOff(), QStringList{"stage"});
        const QString message = question->property("message").toString();
        QVERIFY2(message.startsWith("\"Amazing Grace\" is on screen."), qPrintable(message));
        snapshot(settings ? settings : window, "audience-off-" + way);
        QVERIFY(QMetaObject::invokeMethod(question, "accept"));
        QCOMPARE(outputs->turnedOff(), (QStringList{"stage", "audience"}));
        QTRY_VERIFY(!question->property("visible").toBool());

        toggle("audience");
        QTRY_COMPARE(outputs->turnedOff(), QStringList{"stage"});
        QVERIFY(!question->property("visible").toBool());
    }
};

QTEST_MAIN(AirDialogsTest)
#include "tst_airdialogs.moc"
