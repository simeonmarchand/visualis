#include "library/edithistory.h"

#include <QtTest>

using namespace visualis;

// The undo history behind the song and template editors (#404), with ints for documents.
class EditHistoryTest : public QObject
{
    Q_OBJECT

private slots:
    void undoesAndRedoesInOrder()
    {
        EditHistory<int> h;
        QVERIFY(!h.canUndo());
        QVERIFY(!h.canRedo());
        h.record(1, {}, 0);   // 1 → 2
        h.record(2, {}, 10);  // 2 → 3
        QVERIFY(h.canUndo());
        QCOMPARE(h.undo(3), std::optional<int>(2));
        QCOMPARE(h.undo(2), std::optional<int>(1));
        QCOMPARE(h.undo(1), std::nullopt);
        QVERIFY(h.canRedo());
        QCOMPARE(h.redo(1), std::optional<int>(2));
        QCOMPARE(h.redo(2), std::optional<int>(3));
        QCOMPARE(h.redo(3), std::nullopt);
    }

    void aNewEditClearsRedo()
    {
        EditHistory<int> h;
        h.record(1, {}, 0);
        QCOMPARE(h.undo(2), std::optional<int>(1));
        h.record(1, {}, 10);   // 1 → 5
        QVERIFY(!h.canRedo());
        QCOMPARE(h.undo(5), std::optional<int>(1));
    }

    // A slider dragged, or a box nudged key by key, is one step.
    void editsOfTheSameKeyMergeWhileTheyKeepComing()
    {
        EditHistory<int> h;
        h.record(1, QStringLiteral("size"), 0);
        h.record(2, QStringLiteral("size"), EditHistory<int>::kMergeMs);
        h.record(3, QStringLiteral("size"), 2 * EditHistory<int>::kMergeMs);   // the window slides
        QCOMPARE(h.undo(4), std::optional<int>(1));
        QVERIFY(!h.canUndo());
    }

    void editsDontMergeAcrossKeysPausesOrUndo()
    {
        EditHistory<int> h;
        h.record(1, QStringLiteral("size"), 0);
        h.record(2, QStringLiteral("color"), 10);                               // another key
        h.record(3, QStringLiteral("color"), 10 + EditHistory<int>::kMergeMs + 1);   // after a pause
        h.record(4, {}, 20'000);                                               // no key never merges
        h.record(5, {}, 20'001);
        QCOMPARE(h.undo(6), std::optional<int>(5));
        QCOMPARE(h.undo(5), std::optional<int>(4));
        QCOMPARE(h.undo(4), std::optional<int>(3));
        QCOMPARE(h.undo(3), std::optional<int>(2));
        h.record(2, QStringLiteral("color"), 20'002);   // right after an undo: a step of its own
        QCOMPARE(h.undo(7), std::optional<int>(2));
        QCOMPARE(h.undo(2), std::optional<int>(1));
    }

    void keepsOnlyTheNewestSteps()
    {
        EditHistory<int> h;
        for (int i = 0; i < EditHistory<int>::kMaxSteps + 5; ++i)
            h.record(i, {}, i);
        int undone = 0;
        int state = EditHistory<int>::kMaxSteps + 5;
        while (const std::optional<int> back = h.undo(state)) {
            state = *back;
            ++undone;
        }
        QCOMPARE(undone, EditHistory<int>::kMaxSteps);
        QCOMPARE(state, 5);
    }

    // An edit recorded and then refused leaves no step to undo.
    void discardLastDropsTheNewestStep()
    {
        EditHistory<int> h;
        h.record(1, {}, 0);
        h.record(2, {}, 10);
        h.discardLast();
        QCOMPARE(h.undo(2), std::optional<int>(1));
        QVERIFY(!h.canUndo());
    }

    void clearForgetsEverything()
    {
        EditHistory<int> h;
        h.record(1, {}, 0);
        h.record(2, {}, 10);
        QVERIFY(h.undo(3));
        h.clear();
        QVERIFY(!h.canUndo());
        QVERIFY(!h.canRedo());
    }
};

QTEST_GUILESS_MAIN(EditHistoryTest)
#include "tst_edithistory.moc"
