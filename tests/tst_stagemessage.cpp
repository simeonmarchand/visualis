#include "live/stagemessage.h"
#include "live/stagemessagestate.h"

#include <QSignalSpy>
#include <QTest>

using namespace visualis;

// Tests for stage messages (#373). They cover the saved list, as stored in the library and in an
// export, and the message that's up.
class StageMessageTest : public QObject
{
    Q_OBJECT

private slots:
    void theListReadsBackAsSaved()
    {
        const StageMessageList list{{QUuid::createUuid(), QStringLiteral("Wrap up"), 0},
                                    {QUuid::createUuid(), QStringLiteral("It's {clock} \u2014 \"two\" songs left"), 90}};
        const SavedList<StageMessage> read = savedListFromJson(savedStageMessages(), savedListToJson(savedStageMessages(), list));
        QCOMPARE(read.items, list);
        QVERIFY(read.warnings.isEmpty());
        QVERIFY(read.error.isEmpty());
        QVERIFY(savedListFromJson(savedStageMessages(), savedListToJson(savedStageMessages(), {})).items.isEmpty());
    }

    void badEntriesAreSkippedAndReported()
    {
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString other = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString json = QStringLiteral(R"([{"id":"%1","text":" Wrap up ","clearAfter":-5},
            {"id":"%1","text":"Twice"}, {"text":"No id"}, {"id":"%2","text":"   "}, 7,
            {"id":"%2","text":"Slow down"}])").arg(id, other);
        const SavedList<StageMessage> read = savedListFromJson(savedStageMessages(), json);
        QVERIFY(read.error.isEmpty());
        QCOMPARE(read.items.size(), 2);
        QCOMPARE(read.items[0].text, "Wrap up");
        QCOMPARE(read.items[0].clearAfter, 0);
        QCOMPARE(read.items[1].text, "Slow down");
        QCOMPARE(read.warnings.size(), 5);   // the bad time and four entries
        QCOMPARE(read.skipped.size(), 4);
        // These entries are written back unchanged, after the messages.
        const SavedList<StageMessage> again = savedListFromJson(savedStageMessages(), savedListToJson(savedStageMessages(), read.items, read.skipped));
        QCOMPARE(again.items, read.items);
        QCOMPARE(again.skipped, read.skipped);
    }

    void unreadableTextIsAnError()
    {
        for (const char *json : {"", "nonsense", "{\"id\":1}"}) {
            const SavedList<StageMessage> read = savedListFromJson(savedStageMessages(), QString::fromLatin1(json));
            QVERIFY(!read.error.isEmpty());
            QVERIFY(read.items.isEmpty());
        }
    }

    void textIsTrimmedAndLimited()
    {
        QCOMPARE(stageMessageText(" Wrap up\n"), QStringLiteral("Wrap up"));
        QVERIFY(!stageMessageText(" \n"));
        QVERIFY(stageMessageText(QString(kMaxStageMessageLength, 'x')));
        QVERIFY(!stageMessageText(QString(kMaxStageMessageLength + 1, 'x')));
    }

    void tokensShowTheClockAndTheTimer()
    {
        QCOMPARE(fillInStageMessage("Wrap up", "9:05", {}), "Wrap up");
        QCOMPARE(fillInStageMessage("It's {clock}: done by {Clock}?", "9:05", {}), "It's 9:05: done by 9:05?");
        QCOMPARE(fillInStageMessage("{song} {clock", "9:05", {}), "{song} {clock");   // left as typed
        QCOMPARE(fillInStageMessage("{timer} left, {TIMER}!", "9:05", "4:59"), "4:59 left, 4:59!");
        QCOMPARE(fillInStageMessage("{timer} left at {clock}", "9:05", "-0:01"), "-0:01 left at 9:05");
        QCOMPARE(fillInStageMessage("{timer} left", "9:05", {}), "--:-- left");
        // Filled-in text isn't filled in again.
        QCOMPARE(fillInStageMessage("{timer}{clock}", "9:05", "{clock}"), "{clock}9:05");
    }

    void aStageMessageClearsItselfAfterItsTime()
    {
        const StageMessage brief{QUuid::createUuid(), "Slower", 1};
        const StageMessage stays{QUuid::createUuid(), "Wrap up", 0};
        StageMessageState state;
        state.setSaved({brief, stays});
        state.show(brief.id);
        const QDateTime clearsAt = state.live().clearsAt;
        const qint64 left = QDateTime::currentDateTimeUtc().msecsTo(clearsAt);
        QVERIFY(left > 0 && left <= 1000);
        QTRY_VERIFY(state.text().isEmpty());
        QVERIFY(QDateTime::currentDateTimeUtc() >= clearsAt.addMSecs(-50));

        // The next message doesn't inherit the last one's time.
        state.show(brief.id);
        state.show(stays.id);
        QVERIFY(!state.live().clearsAt.isValid());
        QTest::qWait(1200);
        QCOMPARE(state.text(), "Wrap up");
    }

    // An edit to the message that's up reaches the stage, as an edit to the live song does.
    // Deleting the message leaves it up, as deleting the live song does.
    void editsToTheMessageThatIsUpReachTheStage()
    {
        StageMessage m{QUuid::createUuid(), "Wrap up", 0};
        StageMessageState state;
        state.setSaved({m});
        state.show(m.id);
        QSignalSpy messageChanged(&state, &StageMessageState::changed);
        state.applyEdit({QUuid::createUuid(), "Slower", 30, {}}, true);
        state.applyEdit(m, false);
        QCOMPARE(messageChanged.size(), 0);   // another message, and no change

        m.text = "Wrap up now";
        state.applyEdit(m, false);
        QCOMPARE(state.text(), "Wrap up now");
        QCOMPARE(state.secondsLeft(), 0);
        m.clearAfter = 60;
        state.applyEdit(m, true);
        const QDateTime clearsAt = state.live().clearsAt;
        QVERIFY(clearsAt > QDateTime::currentDateTimeUtc().addSecs(50));   // counts from the change
        m.text = "Wrap up";
        state.applyEdit(m, false);
        QCOMPARE(state.live().clearsAt, clearsAt);   // new text keeps the time it had
        QCOMPARE(messageChanged.size(), 3);

        // The saved list alone changes nothing, whether it drops the message or holds other wording.
        state.setSaved({StageMessage{m.id, "Older wording", 5, {}}});
        state.setSaved({});
        QCOMPARE(state.text(), "Wrap up");
        state.clear();
        QVERIFY(state.text().isEmpty());
    }

    void aRestoredStageMessageKeepsTheTimeItHadLeft()
    {
        const QDateTime now = QDateTime::currentDateTimeUtc();
        const StageMessage m{QUuid::createUuid(), "Wrap up", 60};
        StageMessageState state;
        QVERIFY(!state.restore({}));
        QVERIFY(!state.restore({m, now.addSecs(-1)}));   // its time ran out
        QVERIFY(state.text().isEmpty());
        QVERIFY(state.restore({m, now.addSecs(20)}));
        QCOMPARE(state.text(), "Wrap up");
        QCOMPARE(state.live().clearsAt, now.addSecs(20));
        QVERIFY2(state.secondsLeft() > 10 && state.secondsLeft() <= 20, qPrintable(QString::number(state.secondsLeft())));
        // The Mac's clock went back. The time left is never longer than the message's clear time.
        QVERIFY(state.restore({m, now.addSecs(9000)}));
        QVERIFY(state.live().clearsAt <= QDateTime::currentDateTimeUtc().addSecs(60));
        QVERIFY(state.restore({m, now.addMSecs(300)}));
        QTRY_VERIFY(state.text().isEmpty());
        QCOMPARE(state.secondsLeft(), 0);
    }
};

QTEST_GUILESS_MAIN(StageMessageTest)
#include "tst_stagemessage.moc"
