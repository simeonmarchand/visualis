#include "library/edithistory.h"

#include <QtTest>

using namespace visualis;

namespace {

// Documents are ints. The tens digit is the content and the units digit is the field the store
// sets, so 21 and 22 are the same content saved twice. Selections are strings.
using History = EditHistory<int, QString>;

bool sameTens(const int &a, const int &b) { return a / 10 == b / 10; }

} // namespace

// Tests the undo history that the song and template editors use (#404).
class EditHistoryTest : public QObject
{
    Q_OBJECT

private slots:
    void undoesAndRedoesInOrder()
    {
        History h(sameTens, clock());
        h.reset(10);
        QVERIFY(!h.canUndo());
        QVERIFY(!h.canRedo());
        QVERIFY(h.commit(20, "a", {}));
        m_ms += 10;
        QVERIFY(h.commit(30, "b", {}));
        QVERIFY(h.canUndo());
        QCOMPARE(undo(h, 30, "now"), (std::pair<int, QString>{20, "b"}));
        QCOMPARE(undo(h, 20, "b"), (std::pair<int, QString>{10, "a"}));
        QVERIFY(!h.undo({10, "a"}));
        QVERIFY(h.canRedo());
        QCOMPARE(redo(h, 10, "a"), (std::pair<int, QString>{20, "b"}));
        QCOMPARE(redo(h, 20, "b"), (std::pair<int, QString>{30, "now"}));
        QVERIFY(!h.redo({30, "now"}));
    }

    // SongEditor asks before some steps (#594), so it has to read a step without taking it.
    void theNextStepsCanBeReadWithoutTakingThem()
    {
        History h(sameTens, clock());
        h.reset(10);
        QVERIFY(!h.nextUndo());
        QVERIFY(!h.nextRedo());
        h.commit(20, "a", {});
        h.commit(30, "b", {});
        QVERIFY(h.nextUndo());
        QCOMPARE(*h.nextUndo(), 20);
        QCOMPARE(*h.nextUndo(), 20);
        QVERIFY(!h.nextRedo());
        QCOMPARE(undo(h, 30, "now"), (std::pair<int, QString>{20, "b"}));
        QCOMPARE(*h.nextUndo(), 10);
        QCOMPARE(*h.nextRedo(), 30);
    }

    // A change to the fields the store sets on save isn't an edit.
    void onlyAChangedContentIsAStep()
    {
        History h(sameTens, clock());
        h.reset(10);
        QVERIFY(!h.commit(11, "a", {}));
        QVERIFY(!h.canUndo());
        QVERIFY(h.commit(20, "a", {}));
        QVERIFY(!h.commit(21, "a", {}));
        QCOMPARE(undo(h, 21, "a"), (std::pair<int, QString>{10, "a"}));
        QVERIFY(!h.canUndo());
    }

    void aNewEditClearsRedo()
    {
        History h(sameTens, clock());
        h.reset(10);
        h.commit(20, "a", {});
        QVERIFY(h.undo({20, "a"}));
        QVERIFY(h.commit(50, "a", {}));
        QVERIFY(!h.canRedo());
        QCOMPARE(undo(h, 50, "a"), (std::pair<int, QString>{10, "a"}));
    }

    // Dragging a slider, or nudging a box key by key, makes one step.
    void editsOfTheSameKeyMergeWhileTheyKeepComing()
    {
        History h(sameTens, clock());
        h.reset(10);
        h.commit(20, "a", "size");
        m_ms += History::kMergeMs;
        h.commit(30, "a", "size");
        m_ms += History::kMergeMs;   // the window slides
        h.commit(40, "a", "size");
        QCOMPARE(undo(h, 40, "a"), (std::pair<int, QString>{10, "a"}));
        QVERIFY(!h.canUndo());
    }

    // A slider dragged away and back leaves no step that changes nothing.
    void aMergedEditBackWhereItStartedIsNoStep()
    {
        History h(sameTens, clock());
        h.reset(10);
        h.commit(20, "a", {});
        h.commit(30, "a", "size");
        h.commit(20, "a", "size");
        QCOMPARE(undo(h, 20, "a"), (std::pair<int, QString>{10, "a"}));
        QVERIFY(!h.canUndo());
        QVERIFY(h.redo({10, "a"}));
        h.commit(40, "a", "size");   // a new step, not merged into the one removed
        QCOMPARE(undo(h, 40, "a").first, 20);
    }

    // Some edits keep merging over a longer window, such as typing applied at each pause.
    void aLongerWindowMergesSlowerEdits()
    {
        History h(sameTens, clock());
        h.reset(10);
        h.commit(20, "a", "lyrics", 5000);
        m_ms += 3000;
        h.commit(30, "a", "lyrics", 5000);
        QCOMPARE(undo(h, 30, "a").first, 10);
    }

    void editsDontMergeAcrossKeysPausesUndoOrABreak()
    {
        History h(sameTens, clock());
        h.reset(10);
        h.commit(20, "a", "size");
        h.commit(30, "a", "color");                     // another key
        m_ms += History::kMergeMs + 1;
        h.commit(40, "a", "color");                     // after a pause
        h.commit(50, "a", {});                          // no key never merges
        h.commit(60, "a", {});
        h.breakMerge();
        h.commit(70, "b", "color");
        h.commit(80, "b", "color");                     // merges into 70's step
        QCOMPARE(undo(h, 80, "b").first, 60);
        QCOMPARE(undo(h, 60, "b").first, 50);
        QCOMPARE(undo(h, 50, "b").first, 40);
        QCOMPARE(undo(h, 40, "b").first, 30);
        h.commit(90, "a", "color");                     // right after an undo: a step of its own
        QCOMPARE(undo(h, 90, "a").first, 30);
        QCOMPARE(undo(h, 30, "a").first, 20);
        QCOMPARE(undo(h, 20, "a").first, 10);
    }

    void keepsOnlyTheNewestSteps()
    {
        History h(sameTens, clock());
        h.reset(0);
        const int edits = History::kMaxSteps + 5;
        for (int i = 1; i <= edits; ++i)
            h.commit(i * 10, {}, {});
        int undone = 0;
        int doc = edits * 10;
        while (const auto back = h.undo({doc, {}})) {
            doc = back->doc;
            ++undone;
        }
        QCOMPARE(undone, History::kMaxSteps);
        QCOMPARE(doc, 50);
    }

    void resetForgetsEverything()
    {
        History h(sameTens, clock());
        h.reset(10);
        h.commit(20, "a", {});
        h.commit(30, "a", {});
        QVERIFY(h.undo({30, "a"}));
        h.reset(90);
        QVERIFY(!h.canUndo());
        QVERIFY(!h.canRedo());
        QVERIFY(!h.commit(91, "a", {}));   // the new baseline
    }

private:
    History::Clock clock() { return [this] { return m_ms; }; }
    static std::pair<int, QString> undo(History &h, int doc, const QString &selection)
    {
        const auto s = h.undo({doc, selection});
        return s ? std::pair{s->doc, s->selection} : std::pair{-1, QString()};
    }
    static std::pair<int, QString> redo(History &h, int doc, const QString &selection)
    {
        const auto s = h.redo({doc, selection});
        return s ? std::pair{s->doc, s->selection} : std::pair{-1, QString()};
    }

    qint64 m_ms = 0;
};

QTEST_GUILESS_MAIN(EditHistoryTest)
#include "tst_edithistory.moc"
