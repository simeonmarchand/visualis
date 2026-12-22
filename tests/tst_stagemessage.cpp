#include "live/stagemessage.h"

#include <QTest>

using namespace visualis;

// The saved list of stage messages (#373), as stored in the library and in an export.
class StageMessageTest : public QObject
{
    Q_OBJECT

private slots:
    void theListReadsBackAsSaved()
    {
        const StageMessageList list{{QUuid::createUuid(), QStringLiteral("Wrap up"), 0},
                                    {QUuid::createUuid(), QStringLiteral("It's {clock} \u2014 \"two\" songs left"), 90}};
        const StageMessagesResult read = stageMessagesFromJson(stageMessagesToJson(list));
        QCOMPARE(read.messages, list);
        QVERIFY(read.warnings.isEmpty());
        QVERIFY(read.error.isEmpty());
        QVERIFY(stageMessagesFromJson(stageMessagesToJson({})).messages.isEmpty());
    }

    void badEntriesAreSkippedAndReported()
    {
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString other = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString json = QStringLiteral(R"([{"id":"%1","text":" Wrap up ","clearAfter":-5},
            {"id":"%1","text":"Twice"}, {"text":"No id"}, {"id":"%2","text":"   "}, 7,
            {"id":"%2","text":"Slow down"}])").arg(id, other);
        const StageMessagesResult read = stageMessagesFromJson(json);
        QVERIFY(read.error.isEmpty());
        QCOMPARE(read.messages.size(), 2);
        QCOMPARE(read.messages[0].text, "Wrap up");
        QCOMPARE(read.messages[0].clearAfter, 0);
        QCOMPARE(read.messages[1].text, "Slow down");
        QCOMPARE(read.warnings.size(), 5);   // the bad time and four entries
    }

    void unreadableTextIsAnError()
    {
        for (const char *json : {"", "nonsense", "{\"id\":1}"}) {
            const StageMessagesResult read = stageMessagesFromJson(QString::fromLatin1(json));
            QVERIFY(!read.error.isEmpty());
            QVERIFY(read.messages.isEmpty());
        }
    }

    void textIsTrimmedAndLimited()
    {
        QCOMPARE(stageMessageText(" Wrap up\n"), QStringLiteral("Wrap up"));
        QVERIFY(!stageMessageText(" \n"));
        QVERIFY(stageMessageText(QString(kMaxStageMessageLength, 'x')));
        QVERIFY(!stageMessageText(QString(kMaxStageMessageLength + 1, 'x')));
    }
};

QTEST_GUILESS_MAIN(StageMessageTest)
#include "tst_stagemessage.moc"
