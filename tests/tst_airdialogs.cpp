#include "library/heldtyping.h"
#include "library/sheetprinter.h"
#include "menuhelpers.h"
#include "operatorharness.h"
#include "output/airquestions.h"
#include "output/outputcontroller.h"
#include "song/songtext.h"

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

    // Typing that Reflow holds adds no question of its own (#581). Quit saves it, and the outputs stay as they are.
    void quittingWithHeldTypingAsksOnce()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(m_services->goLive(0));
        const QString songId = m_live->songId(), live = m_live->currentText();
        QMetaObject::invokeMethod(window, "openSongIn", Q_ARG(QString, songId), Q_ARG(QString, "reflow"));
        QQuickItem *text = findItem(item(window, "reflowView"), "lyricsText");
        QTRY_VERIFY(text->isVisible());
        text->forceActiveFocus();
        text->setProperty("cursorPosition", int(text->property("text").toString().indexOf("Amazing")));
        QTest::keyClick(window, 'x');   // and no pause
        auto *questions = m_engine->singletonInstance<AirQuestions *>("Visualis.Ui", "AirQuestions");
        QSignalSpy asked(questions, &AirQuestions::quitAsked);
        QObject *question = window->findChild<QObject *>("quitDialog");
        QVERIFY(!window->close());
        QTRY_VERIFY(question->property("opened").toBool());
        window->grabWindow();
        click(window, findItem(question->property("footer").value<QQuickItem *>(), "dialogAccept"));
        QTRY_VERIFY(!window->isVisible());
        QCOMPARE(asked.count(), 1);
        QVERIFY(!window->findChild<QObject *>("heldTypingDialog")->property("visible").toBool());
        m_engine->singletonInstance<HeldTyping *>("Visualis.Ui", "HeldTyping")->finish();   // aboutToQuit, which no test sends
        QVERIFY(lyricsText(*m_songs->loadSong(QUuid::fromString(songId))).contains("xAmazing"));
        QCOMPARE(m_live->currentText(), live);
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

    // A dialog for a job that can run during a service takes the focus from a text field, so the live keys don't
    // type there (#613). In Show mode, the field doesn't get the focus back when the dialog closes.
    void aJobsDialogTakesTheFocusFromATextField_data()
    {
        QTest::addColumn<QString>("name");
        for (const char *name : {"exportLibraryDialog", "slideExportDialog", "importLibraryDialog"})
            QTest::newRow(name) << QString::fromLatin1(name);
    }
    void aJobsDialogTakesTheFocusFromATextField()
    {
        QFETCH(QString, name);
        QQuickWindow *window = liveOperatorWindow();
        QObject *dialog = window->findChild<QObject *>(name);
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(window->property("editingText").toBool());
        QTest::keyClick(window, Qt::Key_G);
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_PageDown);
        QCOMPARE(m_live->slideIndex(), 1);

        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_PageDown);
        QCOMPARE(m_live->slideIndex(), 2);
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(m_live->textCleared());
        QCOMPARE(window->findChild<QObject *>("globalSearchField")->property("text").toString(), QStringLiteral("g"));
    }

    // Return cancels a question. A print is not a question, so Return doesn't stop it, even from an output's
    // window. Esc does (#613).
    void onlyEscStopsAPrintFromAnOutputsWindow()
    {
        QTemporaryDir out;
        QQuickWindow *window = liveOperatorWindow();
        auto *audience = window->findChild<QQuickWindow *>("audienceOutput");
        auto *printer = m_engine->singletonInstance<SheetPrinter *>("Visualis.Ui", "SheetPrinter");
        printer->setFolder(out.path());
        printer->setOpener([](const QString &) { return false; });
        printer->setBeforePrint(waitFor());
        QVERIFY(m_services->createService("Sunday"));
        QObject *dialog = window->findChild<QObject *>("printDialog");
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("printAction"), "trigger"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("printOpenPdf"), "clicked"));
        QVERIFY(printer->running());
        audience->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(audience));

        QTest::keyClick(audience, Qt::Key_Return);
        QTest::keyClick(audience, Qt::Key_PageDown);
        QCOMPARE(m_live->slideIndex(), 1);
        QVERIFY(dialog->property("visible").toBool());
        QTest::keyClick(audience, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTRY_VERIFY(!printer->running());
        QCOMPARE(m_live->slideIndex(), 1);
        QVERIFY(!m_live->textCleared());
    }

    // The Print dialog closes itself once the PDF is open. If the operator pressed ⌘Q meanwhile, the question on
    // top keeps the focus, so Esc still cancels it (#613). Then the live keys work, even if the operator was typing.
    void aPrintThatEndsLeavesTheFocusToTheQuestionOnTop()
    {
        QQuickWindow *window = liveOperatorWindow();
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(window->property("editingText").toBool());
        QObject *print = window->findChild<QObject *>("printDialog");
        QVERIFY(QMetaObject::invokeMethod(print, "open"));
        QTRY_VERIFY(print->property("opened").toBool());
        QObject *question = window->findChild<QObject *>("quitDialog");
        QVERIFY(!window->close());
        QTRY_VERIFY(question->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(print, "close"));
        QTRY_VERIFY(!print->property("visible").toBool());

        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!question->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_PageDown);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // The pill, the key, the Displays page and its right-click menu each ask before turning the audience output off (#580). Turning
    // it back on doesn't ask. Turning the stage off or on never asks.
    void turningTheAudienceOffAsksFirst_data()
    {
        QTest::addColumn<QString>("way");
        for (const char *way : {"pill", "key", "settings", "rightClick"})
            QTest::newRow(way) << QString::fromLatin1(way);
    }
    void turningTheAudienceOffAsksFirst()
    {
        QFETCH(QString, way);
        QQuickWindow *window = liveOperatorWindow();
        auto *outputs = m_engine->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
        QQuickWindow *settings = way == "settings" || way == "rightClick" ? openDisplaysPage(window) : nullptr;
        QObject *question = settings ? settings->findChild<QObject *>("displaysAudienceOffDialog")
                                     : window->findChild<QObject *>("audienceOffDialog");
        QVERIFY(question);
        const auto toggle = [&](const QString &role) {
            if (way == "pill")
                click(window, item(window, role + "OutputToggle"));
            else if (way == "key")
                QTest::keyClick(window, role == "audience" ? Qt::Key_1 : Qt::Key_2, Qt::ControlModifier | Qt::ShiftModifier);
            else if (way == "settings")
                QMetaObject::invokeMethod(findItem(settings->contentItem(), role + "OnOffButton"), "clicked");
            else
                QVERIFY(clickCentre(settings, findItem(settings->contentItem(), role + "InWindowButton"), Qt::RightButton)
                        && chooseFromMenu(settings, openMenu(settings), "toggleOutputItem"));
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
