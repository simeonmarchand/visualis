#include "library/libraryexport.h"
#include "library/libraryimport.h"
#include "library/templatelibrary.h"
#include "live/stagemessages.h"
#include "live/savedliststore.h"
#include "operatorharness.h"
#include "output/stagelayout.h"

#include <QJsonDocument>
#include <QSignalSpy>
#include <QSqlQuery>

using namespace visualis;

// Tests for the saved stage messages in the app (#373). They cover the list the library stores, and
// the rail that shows, clears and edits the messages.
class StageMessagesTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(initHarness());
        m_messages = m_engine->singletonInstance<StageMessages *>("Visualis.Ui", "StageMessages");
        m_layout = m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
        QVERIFY(m_messages && m_layout);
    }
    void cleanup()
    {
        m_layout->choose({});   // it's a setting, so it would outlive the test
        m_engine.reset();
    }

    void editsAreSavedInTheLibrary()
    {
        QCOMPARE(m_messages->rowCount(), 0);
        QVERIFY(m_messages->add(" Wrap up ", 0));
        QVERIFY(m_messages->add("Slower", 30));
        QVERIFY(m_messages->add("Louder", 0));
        QCOMPARE(texts(), (QStringList{"Wrap up", "Slower", "Louder"}));

        QVERIFY(m_messages->edit(id(1), "Slow down", 60));
        QCOMPARE(m_messages->data(m_messages->index(1), StageMessages::TextRole).toString(), "Slow down");
        QCOMPARE(m_messages->data(m_messages->index(1), StageMessages::ClearAfterRole).toInt(), 60);
        QVERIFY(m_messages->move(id(2), -1));
        QCOMPARE(texts(), (QStringList{"Wrap up", "Louder", "Slow down"}));
        QVERIFY(m_messages->move(id(0), 1));
        QCOMPARE(texts(), (QStringList{"Louder", "Wrap up", "Slow down"}));
        QVERIFY(m_messages->move(id(0), -1));   // already first
        QVERIFY(m_messages->move(id(2), 1));    // already last
        QVERIFY(m_messages->remove(id(1)));
        QCOMPARE(texts(), (QStringList{"Louder", "Slow down"}));
        QVERIFY(m_messages->report().isEmpty());

        // Another library has its own list. This list comes back when its library opens again.
        const StageMessageList saved = m_messages->messages();
        const QString folder = m_songs->library()->folder();
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_libraries))));
        QCOMPARE(m_messages->rowCount(), 0);
        QVERIFY(m_songs->openLibrary(folder));
        QCOMPARE(m_messages->messages(), saved);
    }

    void badEditsAreRefusedWithAReason()
    {
        QVERIFY(m_messages->add("Wrap up", 0));
        const StageMessageList before = m_messages->messages();
        QVERIFY(!m_messages->add("  ", 0));
        QVERIFY(!m_messages->report().isEmpty());
        QVERIFY(!m_messages->edit(id(0), QString(kMaxStageMessageLength + 1, 'x'), 0));
        QVERIFY(!m_messages->edit("not-an-id", "Text", 0));
        QVERIFY(!m_messages->remove(QUuid::createUuid().toString()));
        QCOMPARE(m_messages->messages(), before);
        QVERIFY(m_messages->edit(id(0), "Wrap up", 10));
        QVERIFY(m_messages->report().isEmpty());
    }

    void aBusyLibraryRefusesTheEditAndKeepsTheList()
    {
        QVERIFY(m_messages->add("Wrap up", 0));
        const StageMessageList before = m_messages->messages();
        OtherProgram other(m_songs->library()->folder());
        QVERIFY(other.holdWriteLock());
        QVERIFY(!m_messages->add("Slower", 0));
        QVERIFY2(m_messages->report().contains("in use by another program"), qPrintable(m_messages->report()));
        QVERIFY(!m_messages->remove(id(0)));
        QCOMPARE(m_messages->messages(), before);
    }

    // An import can add messages while the list is open, and the next edit mustn't drop them.
    void anEditKeepsMessagesAnImportAdded()
    {
        QVERIFY(m_messages->add("Wrap up", 0));
        StageMessageList stored = m_messages->messages();
        stored << StageMessage{QUuid::createUuid(), "Imported", 0};
        QVERIFY(m_songs->library()->setSetting(kStageMessagesSetting, savedListToJson(savedStageMessages(), stored)).ok());
        QVERIFY(m_messages->add("Slower", 0));
        QCOMPARE(texts(), (QStringList{"Wrap up", "Imported", "Slower"}));
    }

    // An unreadable list stays as stored, so a later version or a person can read it. The rail says
    // why the list can't be changed.
    void anUnreadableListIsNeverOverwritten()
    {
        const QString folder = m_songs->library()->folder();
        QVERIFY(m_songs->library()->setSetting(kStageMessagesSetting, "[{\"text\": \"Wrap up").ok());
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_libraries))));
        QVERIFY(m_songs->openLibrary(folder));
        QVERIFY(!m_messages->report().isEmpty());
        QVERIFY(!m_messages->add("Slower", 0));
        QVERIFY(m_messages->report().contains("couldn't be read"));
        m_messages->clearReport();
        QVERIFY(!m_messages->report().isEmpty());   // still true, so still shown
        QCOMPARE(m_songs->library()->setting(kStageMessagesSetting), "[{\"text\": \"Wrap up");
    }

    // Every edit writes back the entries this version can't read, such as a newer version's.
    void anEditKeepsTheEntriesThatCouldNotBeRead()
    {
        QVERIFY(m_songs->library()->setSetting(kStageMessagesSetting, QStringLiteral(
            R"([{"id":"%1","text":"Wrap up"},{"id":"%2","countdown":{"to":"10:30"}},"odd"])")
            .arg(QUuid::createUuid().toString(QUuid::WithoutBraces), QUuid::createUuid().toString(QUuid::WithoutBraces))).ok());
        QVERIFY(m_messages->add("Slower", 0));
        QCOMPARE(texts(), (QStringList{"Wrap up", "Slower"}));
        QVERIFY(m_messages->remove(id(0)));
        const QString stored = m_songs->library()->setting(kStageMessagesSetting);
        QVERIFY2(stored.contains("countdown") && stored.contains("odd"), qPrintable(stored));
        QCOMPARE(texts(), QStringList{"Slower"});
    }

    // Fields from a newer version, and a clear time this version can't use, are written back when
    // any message is edited. Only a new clear time replaces the one it can't use.
    void anEditKeepsTheFieldsThisVersionDoesntKnow()
    {
        const QString stored = QStringLiteral(
            R"([{"id":"%1","text":"Wrap up","clearAfter":-7,"timer":{"to":"10:30"}},{"id":"%2","text":"Slower"}])")
            .arg(QUuid::createUuid().toString(QUuid::WithoutBraces), QUuid::createUuid().toString(QUuid::WithoutBraces));
        QVERIFY(m_songs->library()->setSetting(kStageMessagesSetting, stored).ok());
        QVERIFY(m_messages->add("Louder", 0));
        QVERIFY(m_messages->edit(id(1), "Slow down", 30));
        const auto first = [this] {
            return QJsonDocument::fromJson(m_songs->library()->setting(kStageMessagesSetting).toUtf8())[0].toObject();
        };
        QCOMPARE(first()["timer"].toObject()["to"].toString(), "10:30");
        QCOMPARE(first()["clearAfter"].toInt(), -7);

        // The dialog shows such a time as 0, so saving new text sends 0 back.
        QVERIFY(m_messages->edit(id(0), "Wrap it up", 0));
        QCOMPARE(first()["text"].toString(), "Wrap it up");
        QCOMPARE(first()["clearAfter"].toInt(), -7);

        QVERIFY(m_messages->edit(id(0), "Wrap up now", 60));
        QCOMPARE(first()["text"].toString(), "Wrap up now");
        QCOMPARE(first()["clearAfter"].toInt(), 60);
        QCOMPARE(first()["timer"].toObject()["to"].toString(), "10:30");
    }

    // Another library, such as a restored backup, can hold the same message with older wording.
    // Opening it mustn't change what the people on stage read.
    void openingAnotherLibraryLeavesTheMessageThatIsUp()
    {
        QVERIFY(m_messages->add("Wrap up now", 0));
        StageMessage older = m_messages->messages()[0];
        older.text = "Wrap up";
        older.clearAfter = 60;
        QVERIFY(m_live->stageMessage()->show(older.id));
        QSignalSpy changed(m_live->stageMessage(), &StageMessageState::changed);

        const QString first = m_songs->library()->folder(), copy = m_dir.filePath(QString::number(++m_libraries));
        QVERIFY(m_songs->openLibrary(copy));
        QVERIFY(m_songs->library()->setSetting(kStageMessagesSetting, savedListToJson(savedStageMessages(), {older})).ok());
        QVERIFY(m_songs->openLibrary(first));
        QVERIFY(m_songs->openLibrary(copy));
        QCOMPARE(texts(), QStringList{"Wrap up"});
        QCOMPARE(m_live->stageMessage()->text(), "Wrap up now");
        QVERIFY(!m_live->stageMessage()->live().clearsAt.isValid());
        QCOMPARE(changed.size(), 0);

        // An edit here applies, but new wording alone doesn't bring this library's clear time with it.
        QVERIFY(m_messages->edit(id(0), "Wrap it up", 60));
        QCOMPARE(m_live->stageMessage()->text(), "Wrap it up");
        QCOMPARE(m_live->stageMessage()->secondsLeft(), 0);
        QVERIFY(m_messages->edit(id(0), "Wrap it up", 30));
        QVERIFY(m_live->stageMessage()->secondsLeft() > 0);
    }

    // A read that fails isn't an empty list, so the edit is refused and the list stays as it was.
    void aFailedReadRefusesTheEdit()
    {
        QVERIFY(m_messages->add("Wrap up", 0));
        OtherProgram other(m_songs->library()->folder());
        QSqlQuery q(other.database());
        QVERIFY(q.exec("ALTER TABLE setting RENAME TO setting_away"));
        QVERIFY(!m_messages->add("Slower", 0));
        QVERIFY2(m_messages->report().contains("couldn't be read"), qPrintable(m_messages->report()));
        QCOMPARE(texts(), QStringList{"Wrap up"});
        QVERIFY(!loadSavedList(*m_songs->library(), savedStageMessages()).error.isEmpty());

        QVERIFY(q.exec("ALTER TABLE setting_away RENAME TO setting"));
        QVERIFY(m_messages->add("Slower", 0));
        QCOMPARE(texts(), (QStringList{"Wrap up", "Slower"}));
        QVERIFY(m_messages->report().isEmpty());
    }

    void theListReachesTheLiveState()
    {
        QVERIFY(m_messages->add("Wrap up", 0));
        QVERIFY(m_live->stageMessage()->show(m_messages->messages()[0].id));
        QVERIFY(m_messages->edit(id(0), "Wrap up now", 0));
        QCOMPARE(m_live->stageMessage()->text(), "Wrap up now");
        QVERIFY(m_messages->remove(id(0)));
        QCOMPARE(m_live->stageMessage()->text(), "Wrap up now");   // up until it's cleared
    }

    void clearTimesReadAsWords()
    {
        QCOMPARE(StageMessages::timeText(1), "1 second");
        QCOMPARE(StageMessages::timeText(30), "30 seconds");
        QCOMPARE(StageMessages::timeText(60), "1 minute");
        QCOMPARE(StageMessages::timeText(300), "5 minutes");
        QCOMPARE(StageMessages::timeText(90), "1 min 30 s");
    }

    // The rail has one smoke test per entry point.

    void clickingAMessageShowsItAndClearTakesItDown()
    {
        QVERIFY(m_messages->add("Wrap up", 0));
        QVERIFY(m_messages->add("Slower", 60));
        QQuickWindow *window = railWindow();
        QQuickItem *strip = item(window, "stageMessageStrip");
        QVERIFY(!strip->isVisible());

        click(window, "stageMessage1");
        QTRY_COMPARE(m_live->stageMessage()->text(), "Slower");
        QTRY_VERIFY(strip->isVisible());
        QCOMPARE(item(window, "stageMessageStripText")->property("text").toString(), "Slower");
        QVERIFY(item(window, "stageMessageStripStatus")->property("text").toString().contains("clears in"));
        // The tests have no stage display, so the rail mustn't say the message is on stage.
        QCOMPARE(item(window, "stageMessageUp1")->property("text").toString(), "Not showing");
        QVERIFY(item(window, "stageMessageStripStatus")->property("text").toString().contains("no stage display"));
        QVERIFY(item(window, "stageMessageUp1")->isVisible());
        QVERIFY(!item(window, "stageMessageUp0")->isVisible());

        // The live keys still work after a click in the rail.
        QTest::keyClick(window, Qt::Key_Right);
        QTRY_COMPARE(m_live->slideIndex(), 1);
        QCOMPARE(m_live->stageMessage()->text(), "Slower");

        click(window, "clearStageMessage");
        QTRY_VERIFY(m_live->stageMessage()->text().isEmpty());
        QTRY_VERIFY(!strip->isVisible());
        QTest::keyClick(window, Qt::Key_Right);
        QTRY_COMPARE(m_live->slideIndex(), 2);
    }

    // Typing a message mustn't step slides (Space), black out (.) or clear (c, b). The live keys
    // work again once the dialog closes (#24, #558).
    void addingAMessageHoldsTheLiveKeysUntilItsSaved()
    {
        QQuickWindow *window = railWindow();
        click(window, "addStageMessage");
        QQuickItem *field = item(window, "stageMessageField");
        QTRY_VERIFY(field->hasActiveFocus());
        for (const char c : {'c', ' ', 'b', '.', 'l'})
            QTest::keyClick(window, c);
        QCOMPARE(field->property("text").toString(), "c b.l");
        click(window, "stageMessageInsertClock");
        QCOMPARE(field->property("text").toString(), "c b.l{clock}");
        click(window, "stageMessageInsertTimer");
        QCOMPARE(field->property("text").toString(), "c b.l{clock}{timer}");
        QCOMPARE(m_live->slideIndex(), 0);
        QVERIFY(!m_live->textCleared());
        QCOMPARE(m_live->cover(), LiveState::Cover::None);

        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(texts(), QStringList{"c b.l{clock}{timer}"});
        QTRY_VERIFY(!dialogOpen(window));
        QVERIFY(m_live->stageMessage()->text().isEmpty());   // saving doesn't show it
        QTest::keyClick(window, Qt::Key_Right);
        QTRY_COMPARE(m_live->slideIndex(), 1);
    }

    void escInTheDialogOnlyClosesIt()
    {
        QQuickWindow *window = railWindow();
        click(window, "addStageMessage");
        QTRY_VERIFY(item(window, "stageMessageField")->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialogOpen(window));
        QVERIFY(!m_live->textCleared());
        QCOMPARE(m_messages->rowCount(), 0);
        QTest::keyClick(window, Qt::Key_Right);
        QTRY_COMPARE(m_live->slideIndex(), 1);
    }

    void aSaveThatFailsKeepsTheTypedText()
    {
        QQuickWindow *window = railWindow();
        click(window, "addStageMessage");
        QQuickItem *field = item(window, "stageMessageField");
        QTRY_VERIFY(field->hasActiveFocus());
        field->setProperty("text", "Wrap up");
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            click(window, "stageMessageSave");
            QTRY_VERIFY(item(window, "stageMessageProblem")->isVisible());
            QVERIFY(dialogOpen(window));
            QCOMPARE(field->property("text").toString(), "Wrap up");
        }
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(texts(), QStringList{"Wrap up"});
    }

    void theMenuEditsMovesAndDeletes()
    {
        QVERIFY(m_messages->add("Wrap up", 0));
        QVERIFY(m_messages->add("Slower", 45));   // a time the dialog doesn't list
        QQuickWindow *window = railWindow();

        QVERIFY(pickFromMenu(window, 1, "stageMessageUp"));
        QTRY_COMPARE(texts(), (QStringList{"Slower", "Wrap up"}));
        QVERIFY(pickFromMenu(window, 0, "stageMessageDown"));
        QTRY_COMPARE(texts(), (QStringList{"Wrap up", "Slower"}));

        QVERIFY(pickFromMenu(window, 1, "stageMessageEdit"));
        QQuickItem *field = item(window, "stageMessageField");
        QTRY_VERIFY(field->hasActiveFocus());
        QCOMPARE(field->property("text").toString(), "Slower");
        QCOMPARE(item(window, "stageMessageTime")->property("currentText").toString(), "After 45 seconds");
        field->setProperty("text", "Slow down");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(texts(), (QStringList{"Wrap up", "Slow down"}));
        QCOMPARE(m_messages->messages()[1].clearAfter, 45);
        QTRY_VERIFY(!dialogOpen(window));

        QVERIFY(pickFromMenu(window, 0, "stageMessageDelete"));
        QTRY_COMPARE(texts(), QStringList{"Slow down"});
        QVERIFY(m_live->stageMessage()->text().isEmpty());
    }

    void theRailWarnsWhenTheStageLayoutHasNoMessageBox()
    {
        QVERIFY(m_messages->add("Wrap up", 0));
        QQuickWindow *window = railWindow();
        QQuickItem *warning = item(window, "stageMessagesNoBox");
        QVERIFY(!warning->isVisible());

        Template band = builtInStageTemplate();
        band.id = QUuid();   // {} is ambiguous on Windows, where a GUID also converts
        band.name = "Band";
        band.regions.removeIf([](const TextRegion &r) { return r.source == RegionSource::Message; });
        auto *templates = m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary");
        QVERIFY(templates->save(band).ok);
        m_layout->choose(band.id.toString(QUuid::WithoutBraces));
        QTRY_VERIFY(warning->isVisible());
        QVERIFY(warning->property("text").toString().contains("Band"));

        click(window, "stageMessage0");
        QTRY_COMPARE(m_live->stageMessage()->text(), "Wrap up");
        QTRY_VERIFY(item(window, "stageMessageStripStatus")->property("text").toString().contains("no Message box"));
        QCOMPARE(item(window, "stageMessageUp0")->property("text").toString(), "Not showing");
    }

private:
    QStringList texts() const
    {
        QStringList out;
        for (const StageMessage &m : m_messages->messages())
            out << m.text;
        return out;
    }
    QString id(int row) const { return m_messages->data(m_messages->index(row), StageMessages::IdRole).toString(); }

    // The operator window with a 3-slide song live. It's tall enough for the whole rail.
    QQuickWindow *railWindow()
    {
        QQuickWindow *window = liveOperatorWindow();
        window->resize(1500, 1400);
        QTest::qWait(0);
        return window;
    }
    static bool dialogOpen(QQuickWindow *window) { return window->property("dialogOpen").toBool(); }
    // Opens the menu of message `row` and clicks its item `name`.
    [[nodiscard]] bool pickFromMenu(QQuickWindow *window, int row, const QString &name) const
    {
        if (!waitForRows(window, "stageMessage", m_messages->rowCount()))
            return false;
        click(window, QStringLiteral("stageMessageMore%1").arg(row));
        if (!QTest::qWaitFor([&] { return dialogOpen(window); }))
            return false;
        click(window, name);
        return QTest::qWaitFor([&] {
            auto *menu = window->findChild<QObject *>("stageMessageMenu");
            return !menu || !menu->property("visible").toBool();
        });
    }

    StageMessages *m_messages = nullptr;
    StageLayout *m_layout = nullptr;
};

QTEST_MAIN(StageMessagesTest)
#include "tst_stagemessages.moc"
