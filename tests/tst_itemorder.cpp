#include "service/itemorder.h"
#include "song/songlimits.h"

#include <QtTest>

using namespace visualis;

// The steps of a service item's own order, and the edits to it (#596).
class ItemOrderTest : public QObject
{
    Q_OBJECT

private:
    const QUuid m_item = QUuid::createUuid();
    const QList<Group> m_groups{Group{QUuid::createUuid(), "Verse 1", "", {"v1"}}, Group{QUuid::createUuid(), "Chorus", "", {"c1"}}};

    QList<OrderStep> steps(const QStringList &labels) const { return orderSteps(m_groups, m_item, labels); }

    // The steps as text: a song group's own label, or a blank step's label in brackets.
    QStringList shown(const QStringList &labels) const
    {
        QStringList out;
        for (const OrderStep &step : steps(labels)) {
            const auto group = std::ranges::find(m_groups, step.groupId, &Group::id);
            out << (step.isBlank() ? u'(' + step.blankLabel + u')' : group == m_groups.cend() ? QStringLiteral("?") : group->label);
        }
        return out;
    }

private slots:
    void labelsBecomeSteps()
    {
        QCOMPARE(shown({"Intro", "V1", "Rap", "Chorus 1", " Turnaround "}), (QStringList{"(Intro)", "Verse 1", "Chorus", "(Turnaround)"}));
        const QList<OrderStep> some = steps({"Intro", "V1", "Rap", "Chorus", "intro"});
        QCOMPARE(some.size(), 4);
        QCOMPARE(some[2].label, 3);   // Rap isn't a step, but it's still in the list
        QCOMPARE(some[3].groupId, some[0].groupId);   // a repeat is the same blank group
        QCOMPARE(some[0].groupId, steps({"Intro", "Chorus"})[0].groupId);   // and stays the same through an edit
        QVERIFY(some[0].groupId != orderSteps(m_groups, QUuid::createUuid(), {"Intro", "Chorus"})[0].groupId);
    }

    void anOrderWithoutTheSongsGroupsHasNoSteps()
    {
        QVERIFY(steps({}).isEmpty());
        QVERIFY(steps({"Intro", "Rap", "Ending"}).isEmpty());
    }

    void aLabelIsInserted_data()
    {
        QTest::addColumn<int>("at");
        QTest::addColumn<QStringList>("after");
        // Rap isn't a step, so the slots are before Intro, Verse 1 and Chorus, and at the end.
        QTest::newRow("first") << 0 << QStringList{"X", "Intro", "Verse 1", "Rap", "Chorus"};
        QTest::newRow("second") << 1 << QStringList{"Intro", "X", "Verse 1", "Rap", "Chorus"};
        QTest::newRow("after the unseen label") << 2 << QStringList{"Intro", "Verse 1", "Rap", "X", "Chorus"};
        QTest::newRow("last") << 3 << QStringList{"Intro", "Verse 1", "Rap", "Chorus", "X"};
        QTest::newRow("no slot") << -1 << QStringList{"Intro", "Verse 1", "Rap", "Chorus", "X"};
        QTest::newRow("past the end") << 9 << QStringList{"Intro", "Verse 1", "Rap", "Chorus", "X"};
    }

    void aLabelIsInserted()
    {
        QFETCH(int, at);
        QFETCH(QStringList, after);
        const QStringList labels{"Intro", "Verse 1", "Rap", "Chorus"};
        QCOMPARE(withStepInserted(labels, steps(labels), at, "X"), after);
    }

    void aStepMoves_data()
    {
        QTest::addColumn<QStringList>("labels");
        QTest::addColumn<int>("from");
        QTest::addColumn<int>("to");
        QTest::addColumn<QStringList>("after");
        const QStringList repeated{"Intro", "Verse 1", "Intro"}, unseen{"Verse 1", "Rap", "Chorus", "Intro"};
        QTest::newRow("blank to the end") << QStringList{"Intro", "Verse 1", "Chorus"} << 0 << 2 << QStringList{"Verse 1", "Chorus", "Intro"};
        QTest::newRow("blank to the start") << QStringList{"Verse 1", "Chorus", "Intro"} << 2 << 0 << QStringList{"Intro", "Verse 1", "Chorus"};
        QTest::newRow("past a blank") << repeated << 1 << 0 << QStringList{"Verse 1", "Intro", "Intro"};
        QTest::newRow("one of two blanks") << repeated << 2 << 1 << QStringList{"Intro", "Intro", "Verse 1"};
        QTest::newRow("away from an unseen label") << unseen << 0 << 2 << QStringList{"Rap", "Chorus", "Intro", "Verse 1"};
        QTest::newRow("to before an unseen label's step") << unseen << 2 << 0 << QStringList{"Intro", "Verse 1", "Rap", "Chorus"};
        QTest::newRow("to after an unseen label's step") << unseen << 2 << 1 << QStringList{"Verse 1", "Rap", "Intro", "Chorus"};
    }

    void aStepMoves()
    {
        QFETCH(QStringList, labels);
        QFETCH(int, from);
        QFETCH(int, to);
        QFETCH(QStringList, after);
        QCOMPARE(withStepMoved(labels, steps(labels), from, to), after);
    }

    void aStepIsRemoved()
    {
        const QStringList labels{"Intro", "Verse 1", "Rap", "Chorus", "Intro"};
        const auto without = [&](int index) { return withStepRemoved(labels, steps(labels), index); };
        QCOMPARE(without(0), (QStringList{"Verse 1", "Rap", "Chorus", "Intro"}));
        QCOMPARE(without(1), (QStringList{"Intro", "Rap", "Chorus", "Intro"}));
        QCOMPARE(without(3), (QStringList{"Intro", "Verse 1", "Rap", "Chorus"}));
    }

    // The song's default would play in place of such an order, so an edit can't store it.
    void anOrderNeedsOneOfTheSongsGroups()
    {
        QCOMPARE(orderProblem(m_groups, m_item, {"Intro", "Chorus"}), QString());
        const QString needsGroup = QStringLiteral("The order needs at least one of the song's groups.");
        QCOMPARE(orderProblem(m_groups, m_item, {"Intro", "Rap"}), needsGroup);
        QCOMPARE(orderProblem(m_groups, m_item, {}), needsGroup);
    }

    void anOrderHasALimit()
    {
        QStringList labels(songlimits::kSteps, "Chorus");
        QCOMPARE(orderProblem(m_groups, m_item, labels), QString());
        labels << "Rap";   // it counts too, because the live item counts it
        QVERIFY(orderProblem(m_groups, m_item, labels).contains("1,000"));
    }
};

QTEST_APPLESS_MAIN(ItemOrderTest)
#include "tst_itemorder.moc"
