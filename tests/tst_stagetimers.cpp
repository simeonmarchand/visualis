#include "library/templatelibrary.h"
#include "live/savedliststore.h"
#include "live/stagetimers.h"
#include "operatorharness.h"
#include "output/stagelayout.h"
#include "output/stagestatus.h"

#include <QJsonDocument>
#include <QSignalSpy>

using namespace visualis;

// Tests for the saved stage timers in the app (#372). They cover the list the library stores, and the
// rail that starts, pauses, restarts, clears and edits the timers.
class StageTimersTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(initHarness());
        m_timers = m_engine->singletonInstance<StageTimers *>("Visualis.Ui", "StageTimers");
        m_layout = m_engine->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout");
        QVERIFY(m_timers && m_layout);
        m_running = m_live->stageTimer();
    }
    void cleanup()
    {
        m_layout->choose({});   // it's a setting, so it would outlive the test
        m_engine.reset();
    }

    void editsAreSavedInTheLibrary()
    {
        QVERIFY(m_timers->add(" Sermon ", "countdown", 1800, -1));
        QVERIFY(m_timers->add("Service", "until", 0, 10 * 60));
        QVERIFY(m_timers->add("Worship", "count_up", 0, -1));
        QCOMPARE(rows(), (QStringList{"Sermon, 30:00", "Service, until 10:00 AM", "Worship, counts up"}));
        QCOMPARE(role(1, StageTimers::MinuteOfDayRole).toInt(), 600);
        QCOMPARE(role(0, StageTimers::MinuteOfDayRole).toInt(), -1);

        QVERIFY(m_timers->edit(id(1), "Evening", "until", 0, 18 * 60 + 30));
        QVERIFY(m_timers->move(id(2), -1));
        QVERIFY(m_timers->move(id(0), -1));   // already first
        QCOMPARE(rows(), (QStringList{"Sermon, 30:00", "Worship, counts up", "Evening, until 6:30 PM"}));
        QVERIFY(m_timers->remove(id(1)));
        QVERIFY(m_timers->report().isEmpty());

        // Another library has its own list. This list shows again when its library is reopened.
        const QList<StageTimer> saved = m_timers->timers();
        QCOMPARE(saved.size(), 2);
        const QString folder = m_songs->library()->folder();
        QVERIFY(m_songs->openLibrary(m_dir.filePath(QString::number(++m_libraries))));
        QCOMPARE(m_timers->rowCount(), 0);
        QVERIFY(m_songs->openLibrary(folder));
        QCOMPARE(m_timers->timers(), saved);
    }

    void badEditsAreRefusedWithAReason()
    {
        QVERIFY(m_timers->add("Sermon", "countdown", 60, -1));
        const QList<StageTimer> before = m_timers->timers();
        QVERIFY(!m_timers->add("  ", "countdown", 60, -1));
        QVERIFY(m_timers->report().contains("name"));
        QVERIFY(!m_timers->add("A", "countdown", 0, -1));
        QVERIFY(m_timers->report().contains("24 hours"));
        QVERIFY(!m_timers->edit(id(0), "A", "countdown", 86401, -1));
        QVERIFY(!m_timers->edit(id(0), "A", "until", 60, 24 * 60));
        QVERIFY(!m_timers->edit(id(0), "A", "until", 60, -1));
        QVERIFY(!m_timers->edit("not-an-id", "A", "count_up", 0, -1));
        QVERIFY(!m_timers->remove(QUuid::createUuid().toString()));
        QCOMPARE(m_timers->timers(), before);

        OtherProgram other(m_songs->library()->folder());
        QVERIFY(other.holdWriteLock());
        QVERIFY(!m_timers->remove(id(0)));
        QVERIFY2(m_timers->report().contains("in use by another program"), qPrintable(m_timers->report()));
        QCOMPARE(m_timers->timers(), before);
    }

    // An unreadable list stays as stored, and so do single entries and fields this version doesn't
    // know. The rail says why the list can't be changed.
    void anEditNeverLosesWhatItCantRead()
    {
        const QString setting = savedStageTimers().setting;
        const auto reopenWith = [&](const QString &stored) {
            const QString folder = m_songs->library()->folder();
            return m_songs->library()->setSetting(setting, stored).ok()
                   && m_songs->openLibrary(m_dir.filePath(QString::number(++m_libraries))) && m_songs->openLibrary(folder);
        };
        QVERIFY(reopenWith("[{\"name\": \"Sermon"));
        QVERIFY(!m_timers->report().isEmpty());
        QVERIFY(!m_timers->add("Worship", "count_up", 0, -1));
        QVERIFY(m_timers->report().contains("couldn't be read"));
        QCOMPARE(m_songs->library()->setting(setting), "[{\"name\": \"Sermon");

        QVERIFY(reopenWith(QStringLiteral(R"([{"id":"%1","name":"Dusk","kind":"sunset"},
            {"id":"%2","name":"Sermon","kind":"countdown","seconds":60,"color":"red"}])")
                               .arg(QUuid::createUuid().toString(QUuid::WithoutBraces),
                                    QUuid::createUuid().toString(QUuid::WithoutBraces))));
        QCOMPARE(rows(), QStringList{"Sermon, 1:00"});
        QVERIFY(m_timers->edit(id(0), "Talk", "countdown", 90, -1));
        const QString stored = m_songs->library()->setting(setting);
        QVERIFY2(stored.contains("sunset") && stored.contains("Dusk") && stored.contains("red"), qPrintable(stored));
    }

    // An edit here changes the timer that's up. Another library's version of the timer doesn't.
    void theListReachesTheLiveState()
    {
        QVERIFY(m_timers->add("Sermon", "countdown", 1800, -1));
        StageTimer other = m_timers->timers()[0];
        QVERIFY(m_running->start(other.id));
        const LiveStageTimer started = m_running->live();
        other.name = "Older";
        other.seconds = 60;
        const QString first = m_songs->library()->folder(), copy = m_dir.filePath(QString::number(++m_libraries));
        QVERIFY(m_songs->openLibrary(copy));
        QVERIFY(m_songs->library()->setSetting(savedStageTimers().setting, savedListToJson(savedStageTimers(), {other})).ok());
        QVERIFY(m_songs->openLibrary(first));
        QVERIFY(m_songs->openLibrary(copy));
        QCOMPARE(rows(), QStringList{"Older, 1:00"});
        QCOMPARE(m_running->live(), started);

        // Changing only the name doesn't apply this library's duration to the timer that's up.
        QVERIFY(m_timers->edit(id(0), "Talk", "countdown", 60, -1));
        QCOMPARE(m_running->name(), "Talk");
        QCOMPARE(m_running->live().mark, started.mark);
        QVERIFY(m_timers->edit(id(0), "Talk", "countdown", 120, -1));
        QVERIFY(m_running->live().mark < started.mark);
        QVERIFY(m_timers->remove(id(0)));
        QCOMPARE(m_running->name(), "Talk");   // up until it's cleared
    }

    // The rail has one smoke test per entry point.

    void clickingATimerStartsItAndTheStripControlsIt()
    {
        QVERIFY(m_timers->add("Sermon", "countdown", 1800, -1));
        QVERIFY(m_timers->add("Service", "until", 0, 10 * 60));
        QQuickWindow *window = railWindow();
        QQuickItem *strip = item(window, "stageTimerStrip");
        QVERIFY(!strip->isVisible());

        click(window, "stageTimer0");
        QTRY_COMPARE(m_running->name(), "Sermon");
        QTRY_VERIFY(strip->isVisible());
        QCOMPARE(textOf(window, "stageTimerStripName"), "Sermon");
        const LiveStageTimer started = m_running->live();
        // The tests have no stage display, so the rail mustn't say the timer is on stage.
        QCOMPARE(textOf(window, "stageTimerUp0"), "Not showing");
        QVERIFY(textOf(window, "stageTimerStripStatus").contains("no stage display"));
        QVERIFY(!item(window, "stageTimerUp1")->isVisible());
        click(window, "stageTimer0");   // the second click of a double-click
        QCOMPARE(m_running->live(), started);

        click(window, "pauseStageTimer");
        QTRY_VERIFY(m_running->isPaused());
        const QString reading = m_running->live().text(QDateTime::currentDateTime());
        QTRY_COMPARE(textOf(window, "stageTimerStripReading"), reading);
        QTRY_COMPARE(textOf(window, "stageTimerReading0"), reading);
        QVERIFY(textOf(window, "stageTimerStripStatus").contains("paused"));
        click(window, "pauseStageTimer");
        QTRY_VERIFY(!m_running->isPaused());
        click(window, "pauseStageTimer");
        QTRY_VERIFY(m_running->isPaused());
        click(window, "restartStageTimer");
        QTRY_VERIFY(!m_running->isPaused());

        click(window, "stageTimer1");
        QTRY_COMPARE(m_running->name(), "Service");
        QTRY_VERIFY(!item(window, "pauseStageTimer")->isEnabled());
        QVERIFY(!item(window, "restartStageTimer")->isEnabled());

        // The live keys still work after clicks in the rail.
        QTest::keyClick(window, Qt::Key_Right);
        QTRY_COMPARE(m_live->slideIndex(), 1);
        click(window, "clearStageTimer");
        QTRY_VERIFY(m_running->live().isNull());
        QTRY_VERIFY(!strip->isVisible());
    }

    // Typing a name mustn't step slides (Space), black out (.) or clear (c, b). The live keys work
    // again once the dialog closes (#24, #558).
    void addingATimerHoldsTheLiveKeysUntilItsSaved()
    {
        QQuickWindow *window = railWindow();
        click(window, "addStageTimer");
        QQuickItem *field = item(window, "stageTimerField");
        QTRY_VERIFY(field->hasActiveFocus());
        for (const char c : {'c', ' ', 'b', '.', 'l'})
            QTest::keyClick(window, c);
        QCOMPARE(field->property("text").toString(), "c b.l");
        QCOMPARE(m_live->slideIndex(), 0);
        QVERIFY(!m_live->textCleared());
        QCOMPARE(m_live->cover(), LiveState::Cover::None);

        // A number that the operator is still typing is saved too.
        type(window, "stageTimerMinutes", "12");
        type(window, "stageTimerSeconds", "30");
        click(window, "stageTimerSave");
        QTRY_COMPARE(rows(), QStringList{"c b.l, 12:30"});
        QTRY_VERIFY(!dialogOpen(window));
        QVERIFY(m_running->live().isNull());   // saving doesn't start it
        QTest::keyClick(window, Qt::Key_Right);
        QTRY_COMPARE(m_live->slideIndex(), 1);
    }

    void theDialogSetsATimeOfDayAndACountUp()
    {
        QQuickWindow *window = railWindow();
        click(window, "addStageTimer");
        QTRY_VERIFY(item(window, "stageTimerField")->hasActiveFocus());
        item(window, "stageTimerField")->setProperty("text", "Service");
        click(window, "stageTimerUntil");
        QTRY_VERIFY(item(window, "stageTimerHour")->isVisible());
        type(window, "stageTimerHour", "12");
        type(window, "stageTimerMinute", "05");
        click(window, "stageTimerSave");
        QTRY_COMPARE(rows(), QStringList{"Service, until 12:05 AM"});
        QTRY_VERIFY(!dialogOpen(window));

        QVERIFY(pickFromMenu(window, 0, "stageTimerEdit"));
        QTRY_VERIFY(item(window, "stageTimerField")->hasActiveFocus());
        QCOMPARE(item(window, "stageTimerHour")->property("value").toInt(), 12);
        QCOMPARE(findItem(item(window, "stageTimerMinute"), "valueInput")->property("text").toString(), "05");
        click(window, "stageTimerPm");
        click(window, "stageTimerSave");
        QTRY_COMPARE(rows(), QStringList{"Service, until 12:05 PM"});
        QTRY_VERIFY(!dialogOpen(window));

        QVERIFY(pickFromMenu(window, 0, "stageTimerEdit"));
        QTRY_VERIFY(item(window, "stageTimerField")->hasActiveFocus());
        click(window, "stageTimerCountUp");
        click(window, "stageTimerSave");
        QTRY_COMPARE(rows(), QStringList{"Service, counts up"});
    }

    // Save is clicked while the number is still being typed. The timer gets the number the operator
    // meant, or the dialog stays open and says what it changed. The next Save saves what it shows.
    void aTypedNumberIsNeverChangedUnseen_data()
    {
        QTest::addColumn<QString>("kind");
        QTest::addColumn<QString>("field");
        QTest::addColumn<QString>("typed");
        QTest::addColumn<QString>("problem");   // "" when the first Save saves
        QTest::addColumn<QString>("saved");     // "" when it can't be saved at all
        const QString down = "stageTimerCountdown", until = "stageTimerUntil";
        const QString minutes = "stageTimerMinutes", seconds = "stageTimerSeconds";
        const QString hour = "stageTimerHour", minute = "stageTimerMinute";
        // The dialog opens on 5 min 0 s, and on 10:00 AM.
        QTest::newRow("minutes") << down << minutes << "12" << "" << "12:00";
        QTest::newRow("90 seconds") << down << seconds << "90" << "" << "6:30";
        QTest::newRow("24 hours") << down << minutes << "1440" << "" << "24:00:00";
        QTest::newRow("over 24 hours") << down << minutes << "1441" << "24 hours" << "";
        QTest::newRow("far over 24 hours") << down << seconds << "9999999" << "9999999" << "";
        QTest::newRow("empty") << down << minutes << "" << "empty" << "5:00";
        QTest::newRow("a time in the minutes") << down << minutes << "1:30" << "1:30" << "1:00";
        QTest::newRow("a fraction") << down << minutes << "1.5" << "1.5" << "2:00";
        QTest::newRow("negative") << down << seconds << "-5" << "-5" << "5:00";
        QTest::newRow("2 PM as 14") << until << hour << "14" << "" << "until 2:00 PM";
        QTest::newRow("midnight as 0") << until << hour << "0" << "" << "until 12:00 AM";
        QTest::newRow("hour 25") << until << hour << "25" << "25" << "until 11:00 PM";
        QTest::newRow("minute 75") << until << minute << "75" << "75" << "until 10:59 AM";
        QTest::newRow("no minute") << until << minute << "" << "empty" << "until 10:00 AM";
    }
    void aTypedNumberIsNeverChangedUnseen()
    {
        QFETCH(QString, kind);
        QFETCH(QString, field);
        QFETCH(QString, typed);
        QFETCH(QString, problem);
        QFETCH(QString, saved);
        QQuickWindow *window = railWindow();
        openNewTimer(window, kind);
        type(window, field, typed);
        click(window, "stageTimerSave");
        const QStringList expected = saved.isEmpty() ? QStringList() : QStringList{"Timer, " + saved};
        if (!problem.isEmpty()) {
            QTRY_VERIFY(item(window, "stageTimerProblem")->isVisible());
            QVERIFY2(textOf(window, "stageTimerProblem").contains(problem), qPrintable(textOf(window, "stageTimerProblem")));
            QVERIFY(dialogOpen(window));
            QCOMPARE(rows(), QStringList());
            window->grabWindow();   // lays out the dialog, because the callout moves the button
            click(window, "stageTimerSave");
        }
        QTRY_COMPARE(rows(), expected);
        QTRY_COMPARE(dialogOpen(window), saved.isEmpty());
    }

    void returnAndAmPmTakeTheNumberBeingTyped()
    {
        QQuickWindow *window = railWindow();
        openNewTimer(window, "stageTimerUntil");
        // Return in a number field takes the number and leaves the dialog open to show it.
        type(window, "stageTimerHour", "14");
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(findItem(item(window, "stageTimerHour"), "valueInput")->property("text").toString(), "2");
        QCOMPARE(item(window, "stageTimerAmPm")->property("currentIndex").toInt(), 1);
        QVERIFY(dialogOpen(window));
        QCOMPARE(m_timers->rowCount(), 0);

        // AM, clicked after 15, wins over the PM that 15 means.
        type(window, "stageTimerHour", "15");
        click(window, "stageTimerAm");
        item(window, "stageTimerField")->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(rows(), QStringList{"Timer, until 3:00 AM"});
    }

    // The warning about a number has to outlast the click that caused it.
    void aBadNumberIsStillReportedAfterAmOrPm()
    {
        QQuickWindow *window = railWindow();
        openNewTimer(window, "stageTimerUntil");
        type(window, "stageTimerMinute", "75");
        click(window, "stageTimerPm");
        QCOMPARE(item(window, "stageTimerAmPm")->property("currentIndex").toInt(), 1);
        QTRY_VERIFY(item(window, "stageTimerProblem")->isVisible());
        QVERIFY(textOf(window, "stageTimerProblem").contains("75"));
        QCOMPARE(findItem(item(window, "stageTimerMinute"), "valueInput")->property("text").toString(), "59");
        QCOMPARE(rows(), QStringList());
        window->grabWindow();   // lays out the dialog, because the callout moves the button
        click(window, "stageTimerSave");
        QTRY_COMPARE(rows(), QStringList{"Timer, until 10:59 PM"});
    }

    // Save must not stop over a number that isn't on screen any more.
    void aBadNumberDoesntMatterToAnotherKindOfTimer()
    {
        QQuickWindow *window = railWindow();
        openNewTimer(window, "stageTimerCountdown");
        type(window, "stageTimerMinutes", "1:30");
        click(window, "stageTimerCountUp");
        window->grabWindow();
        click(window, "stageTimerSave");
        QTRY_COMPARE(rows(), QStringList{"Timer, counts up"});
    }

    void aChoiceFromTheKeyboardKeepsTheFocus()
    {
        QQuickWindow *window = railWindow();
        openNewTimer(window, "stageTimerUntil");
        for (const char *name : {"stageTimerPm", "stageTimerCountUp"}) {
            QQuickItem *segment = item(window, name);
            segment->forceActiveFocus(Qt::TabFocusReason);
            QTest::keyClick(window, Qt::Key_Space);
            QVERIFY2(segment->hasActiveFocus(), name);
        }
        click(window, "stageTimerSave");
        QTRY_COMPARE(rows(), QStringList{"Timer, counts up"});
    }

    void aSaveThatFailsKeepsTheDialogOpenAndEscClosesIt()
    {
        QQuickWindow *window = railWindow();
        click(window, "addStageTimer");
        QQuickItem *field = item(window, "stageTimerField");
        QTRY_VERIFY(field->hasActiveFocus());
        field->setProperty("text", "Sermon");
        type(window, "stageTimerMinutes", "0");
        click(window, "stageTimerSave");
        QTRY_VERIFY(item(window, "stageTimerProblem")->isVisible());
        QVERIFY(dialogOpen(window));
        QCOMPARE(field->property("text").toString(), "Sermon");

        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialogOpen(window));
        QVERIFY(!m_live->textCleared());
        QCOMPARE(m_timers->rowCount(), 0);
        QTest::keyClick(window, Qt::Key_Right);
        QTRY_COMPARE(m_live->slideIndex(), 1);
    }

    void theMenuMovesAndDeletes()
    {
        QVERIFY(m_timers->add("Sermon", "countdown", 1800, -1));
        QVERIFY(m_timers->add("Worship", "count_up", 0, -1));
        QQuickWindow *window = railWindow();
        QVERIFY(pickFromMenu(window, 1, "stageTimerUp"));
        QTRY_COMPARE(rows(), (QStringList{"Worship, counts up", "Sermon, 30:00"}));
        QVERIFY(pickFromMenu(window, 0, "stageTimerDown"));
        QTRY_COMPARE(rows(), (QStringList{"Sermon, 30:00", "Worship, counts up"}));
        QVERIFY(pickFromMenu(window, 0, "stageTimerDelete"));
        QTRY_COMPARE(rows(), QStringList{"Worship, counts up"});
        QVERIFY(m_running->live().isNull());
    }

    // Without a Timer box, the stage still shows the timer in a message with {timer}. The tests have no
    // stage display, so for a timer that has a box, the rail gives that as the reason instead.
    void aTimerInAMessageReachesTheStage()
    {
        auto *status = m_engine->singletonInstance<StageStatus *>("Visualis.Ui", "StageStatus");
        const StageMessage plain{QUuid::createUuid(), "Wrap up", 0}, left{QUuid::createUuid(), "{Timer} left", 0};
        m_live->stageMessage()->setSaved({plain, left});
        QCOMPARE(status->timerProblem(), "no stage display");

        Template band = bandWithoutTimerBox();
        m_layout->choose(band.id.toString(QUuid::WithoutBraces));
        QCOMPARE(status->timerProblem(), "no Timer box");
        QVERIFY(m_live->stageMessage()->show(plain.id));
        QCOMPARE(status->timerProblem(), "no Timer box");
        QSignalSpy changed(status, &StageStatus::changed);
        QVERIFY(m_live->stageMessage()->show(left.id));
        QCOMPARE(changed.size(), 1);
        QVERIFY(status->timerHasBox());
        QCOMPARE(status->timerProblem(), "no stage display");

        // A hidden Message box shows neither.
        band.region("message")->hidden = true;
        QVERIFY(m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary")->save(band).ok);
        QCOMPARE(status->timerProblem(), "no Timer box");
        band.region("message")->hidden = false;
        QVERIFY(m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary")->save(band).ok);
        QVERIFY(status->timerHasBox());
        m_live->stageMessage()->clear();
        QCOMPARE(status->timerProblem(), "no Timer box");
    }

    void theRailWarnsWhenTheStageLayoutHasNoTimerBox()
    {
        QVERIFY(m_timers->add("Worship", "count_up", 0, -1));
        QQuickWindow *window = railWindow();
        QQuickItem *warning = item(window, "stageTimersNoBox");
        QVERIFY(!warning->isVisible());

        const Template band = bandWithoutTimerBox();
        m_layout->choose(band.id.toString(QUuid::WithoutBraces));
        QTRY_VERIFY(warning->isVisible());
        QVERIFY(warning->property("text").toString().contains("Band"));
        click(window, "stageTimer0");
        QTRY_VERIFY(textOf(window, "stageTimerStripStatus").contains("no Timer box"));
        QCOMPARE(textOf(window, "stageTimerUp0"), "Not showing");

        // A message with {timer} does show the timer.
        const StageMessage left{QUuid::createUuid(), "{timer} left", 0};
        m_live->stageMessage()->setSaved({left});
        QVERIFY(m_live->stageMessage()->show(left.id));
        QTRY_VERIFY(!warning->isVisible());
        QTRY_VERIFY(textOf(window, "stageTimerStripStatus").contains("no stage display"));
    }

    // When a timer and a message are both up in the smallest window, both strips stay inside it and
    // their buttons can be clicked.
    void bothStripsFitInTheSmallestWindow()
    {
        QVERIFY(m_timers->add("A long name for a timer that has to be cut short", "countdown", 7200, -1));
        QQuickWindow *window = liveOperatorWindow();
        window->resize(window->minimumSize());
        QVERIFY(m_running->start(m_timers->timers()[0].id));
        const StageMessage message{QUuid::createUuid(), "Wrap up", 0};
        m_live->stageMessage()->setSaved({message});
        QVERIFY(m_live->stageMessage()->show(message.id));
        for (const char *name : {"clearStageTimer", "pauseStageTimer", "restartStageTimer", "clearStageMessage",
                                 "stageTimerStripReading"}) {
            QQuickItem *i = item(window, name);
            const auto inside = [&] {
                const QRectF r = i->mapRectToScene(QRectF(0, 0, i->width(), i->height()));
                return i->isVisible() && r.width() > 0 && QRectF(QPointF(), QSizeF(window->size())).contains(r);
            };
            QTRY_VERIFY2(inside(), name);
        }
        QTRY_VERIFY(item(window, "stageTimerStripName")->width() > 20);
        // The strips don't cover the buttons above them.
        QQuickItem *black = item(window, "blackButton"), *strip = item(window, "stageTimerStrip");
        QTRY_VERIFY(black->mapToScene(QPointF(0, black->height())).y() <= strip->mapToScene(QPointF()).y());
    }

private:
    // The Default layout without its Timer box, saved in the open library as "Band".
    Template bandWithoutTimerBox()
    {
        Template band = builtInStageTemplate();
        band.id = QUuid();   // {} is ambiguous on Windows, where a GUID also converts
        band.name = "Band";
        band.regions.removeIf([](const TextRegion &r) { return r.source == RegionSource::Timer; });
        if (!m_engine->singletonInstance<TemplateLibrary *>("Visualis.Ui", "TemplateLibrary")->save(band).ok)
            qFatal("couldn't save the template");
        return band;
    }
    QVariant role(int row, int role) const { return m_timers->data(m_timers->index(row), role); }
    QString id(int row) const { return role(row, StageTimers::IdRole).toString(); }
    // Each timer as "name, timing".
    QStringList rows() const
    {
        QStringList out;
        for (int i = 0; i < m_timers->rowCount(); ++i)
            out << role(i, StageTimers::NameRole).toString() + ", " + role(i, StageTimers::TimingTextRole).toString();
        return out;
    }
    static QString textOf(QQuickWindow *window, const QString &name) { return item(window, name)->property("text").toString(); }

    // The operator window with a 3-slide song live. It's tall enough for the whole rail.
    QQuickWindow *railWindow()
    {
        QQuickWindow *window = liveOperatorWindow();
        window->resize(1500, 1400);
        QTest::qWait(0);
        return window;
    }
    // Opens the dialog for a new timer named "Timer" that counts the way the button `kind` says.
    static void openNewTimer(QQuickWindow *window, const QString &kind)
    {
        click(window, "addStageTimer");
        QTRY_VERIFY(item(window, "stageTimerField")->hasActiveFocus());
        item(window, "stageTimerField")->setProperty("text", "Timer");
        click(window, kind);
    }
    // Types over the number in the stepper `name`, and leaves the cursor there.
    static void type(QQuickWindow *window, const QString &name, const QString &digits)
    {
        QQuickItem *input = findItem(item(window, name), "valueInput");
        QVERIFY(input);
        input->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Backspace);   // focus selected the old number
        for (const QChar c : digits)
            QTest::keyClick(window, c.toLatin1());
    }
    [[nodiscard]] bool pickFromMenu(QQuickWindow *window, int row, const QString &name) const
    {
        return pickFromRowMenu(window, "stageTimer", m_timers->rowCount(), row, name);
    }

    StageTimers *m_timers = nullptr;
    StageLayout *m_layout = nullptr;
    StageTimerState *m_running = nullptr;
};

QTEST_MAIN(StageTimersTest)
#include "tst_stagetimers.moc"
