#pragma once

#include <QList>
#include <QString>

#include <chrono>
#include <functional>
#include <optional>

namespace visualis {

// Undo and redo for an editor (#404), stored as snapshots of the document it edits. The history
// keeps a baseline, which is the document as of the last step. After each kept edit, the editor
// commits the document with the selection for that edit. The history records a step if the
// content changed. Edits with the same merge key make one step when each comes within kMergeMs
// of the one before, with no undo, redo or breakMerge between them. Dragging a slider, nudging
// a box key by key, and typing that Reflow applies at each pause all produce such edits.
template <typename Doc, typename Selection>
class EditHistory
{
public:
    static constexpr int kMergeMs = 1000;
    static constexpr int kMaxSteps = 100;

    struct Step {
        Doc doc;
        Selection selection;
    };
    // Returns whether two documents have the same content, ignoring the fields the store sets
    // on save.
    using SameContent = std::function<bool(const Doc &, const Doc &)>;
    using Clock = std::function<qint64()>;   // milliseconds, monotonic

    explicit EditHistory(SameContent sameContent, Clock clock = steadyMs)
        : m_sameContent(std::move(sameContent))
        , m_clock(std::move(clock))
    {
    }

    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    // The document as of the last step.
    const Doc &baseline() const { return m_baseline; }
    // The document that undo() or redo() would return, or null if there is no step.
    const Doc *nextUndo() const { return m_undo.isEmpty() ? nullptr : &m_undo.last().doc; }
    const Doc *nextRedo() const { return m_redo.isEmpty() ? nullptr : &m_redo.last().doc; }

    // Resets to `doc`, with nothing to undo or redo.
    void reset(const Doc &doc)
    {
        m_undo.clear();
        m_redo.clear();
        m_baseline = doc;
        breakMerge();
    }

    // `now` is the document after a kept edit, and `selectionBefore` is the selection for that edit.
    // An edit merges into the last step when it comes within `mergeMs` of the one before.
    // Returns true if the content changed, which means the history recorded a step or merged the
    // edit into the last step.
    bool commit(const Doc &now, Selection selectionBefore, const QString &mergeKey, qint64 mergeMs = kMergeMs)
    {
        if (m_sameContent(now, m_baseline))
            return false;
        m_redo.clear();
        const qint64 ms = m_clock();
        const bool merges = !mergeKey.isEmpty() && mergeKey == m_lastKey && ms - m_lastMs <= mergeMs
                            && !m_undo.isEmpty();
        if (!merges) {
            m_undo.append({m_baseline, std::move(selectionBefore)});
            if (m_undo.size() > kMaxSteps)
                m_undo.removeFirst();
        }
        m_baseline = now;
        m_lastKey = mergeKey;
        m_lastMs = ms;
        if (merges && m_sameContent(now, m_undo.last().doc)) {
            // Back where the step started, such as a slider dragged away and back: nothing to undo.
            m_undo.removeLast();
            breakMerge();
        }
        return true;
    }

    // Returns the step to show, or nullopt if there is nothing to undo. `current` becomes the redo
    // step.
    std::optional<Step> undo(Step current) { return step(m_undo, m_redo, std::move(current)); }
    std::optional<Step> redo(Step current) { return step(m_redo, m_undo, std::move(current)); }

    // Makes the next commit start a new step. The editor calls this when the user selects another
    // slide, for example.
    void breakMerge() { m_lastKey.clear(); }

private:
    static qint64 steadyMs()
    {
        using namespace std::chrono;
        return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    }

    std::optional<Step> step(QList<Step> &from, QList<Step> &to, Step current)
    {
        breakMerge();
        if (from.isEmpty())
            return std::nullopt;
        to.append(std::move(current));
        Step next = from.takeLast();
        m_baseline = next.doc;
        return next;
    }

    SameContent m_sameContent;
    Clock m_clock;
    Doc m_baseline{};
    QList<Step> m_undo;
    QList<Step> m_redo;
    QString m_lastKey;   // empty: the next commit doesn't merge
    qint64 m_lastMs = 0;
};

} // namespace visualis
