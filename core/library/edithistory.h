#pragma once

#include <QList>
#include <QString>
#include <optional>

namespace visualis {

// An editor's undo and redo (#404), as snapshots of the document it edits. The editor records
// the state from before each edit; undo hands back the state to show and keeps the current one
// for redo. Edits with the same merge key that keep coming (a slider dragged, a box nudged key
// by key, typing applied as it goes) are one step: each within kMergeMs of the one before.
template <typename State>
class EditHistory
{
public:
    static constexpr int kMergeMs = 1000;
    static constexpr int kMaxSteps = 100;

    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }

    // `before` is the state the edit started from; `nowMs` is a monotonic clock. An empty
    // `mergeKey` never merges.
    void record(State before, const QString &mergeKey, qint64 nowMs)
    {
        m_redo.clear();
        const bool merges = !mergeKey.isEmpty() && m_merging && mergeKey == m_lastKey
                            && nowMs - m_lastMs <= kMergeMs && !m_undo.isEmpty();
        if (!merges) {
            m_undo.append(std::move(before));
            if (m_undo.size() > kMaxSteps)
                m_undo.removeFirst();
        }
        m_merging = true;
        m_lastKey = mergeKey;
        m_lastMs = nowMs;
    }

    // The state to go back to, or nullopt with nothing to undo; `current` becomes the redo.
    std::optional<State> undo(State current) { return step(m_undo, m_redo, std::move(current)); }
    std::optional<State> redo(State current) { return step(m_redo, m_undo, std::move(current)); }

    // Forgets the newest step: its edit was refused after it was recorded.
    void discardLast()
    {
        if (!m_undo.isEmpty())
            m_undo.removeLast();
        m_merging = false;
    }

    void clear()
    {
        m_undo.clear();
        m_redo.clear();
        m_merging = false;
    }

private:
    std::optional<State> step(QList<State> &from, QList<State> &to, State current)
    {
        m_merging = false;
        if (from.isEmpty())
            return std::nullopt;
        to.append(std::move(current));
        return from.takeLast();
    }

    QList<State> m_undo;
    QList<State> m_redo;
    bool m_merging = false;   // the last thing done was a record, so the next may merge into it
    QString m_lastKey;
    qint64 m_lastMs = 0;
};

} // namespace visualis
