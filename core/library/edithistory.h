#pragma once

#include <QList>
#include <QString>

#include <chrono>
#include <functional>
#include <optional>

namespace visualis {

// An editor's undo and redo (#404), as snapshots of the document it edits. The history keeps the
// document as of the last step (its baseline): the editor commits the document after each kept
// edit, with what was selected for it, and the history records a step if the content changed.
// Edits with the same merge key that keep coming (a slider dragged, a box nudged key by key,
// typing applied as it goes) are one step: each within kMergeMs of the one before, with no
// undo, redo or breakMerge between them.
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
    // Whether two documents hold the same content, apart from what the store sets on save.
    using SameContent = std::function<bool(const Doc &, const Doc &)>;
    using Clock = std::function<qint64()>;   // milliseconds, monotonic

    explicit EditHistory(SameContent sameContent, Clock clock = steadyMs)
        : m_sameContent(std::move(sameContent))
        , m_clock(std::move(clock))
    {
    }

    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }

    // Starts again from `doc`, with nothing to undo or redo.
    void reset(const Doc &doc)
    {
        m_undo.clear();
        m_redo.clear();
        m_baseline = doc;
        breakMerge();
    }

    // `now` is the document after a kept edit, and `selectionBefore` what was selected for it.
    // True if it recorded a step (or merged into the last one): the content changed.
    bool commit(const Doc &now, Selection selectionBefore, const QString &mergeKey)
    {
        if (m_sameContent(now, m_baseline))
            return false;
        m_redo.clear();
        const qint64 ms = m_clock();
        if (mergeKey.isEmpty() || mergeKey != m_lastKey || ms - m_lastMs > kMergeMs) {
            m_undo.append({m_baseline, std::move(selectionBefore)});
            if (m_undo.size() > kMaxSteps)
                m_undo.removeFirst();
        }
        m_baseline = now;
        m_lastKey = mergeKey;
        m_lastMs = ms;
        return true;
    }

    // The step to show, or nullopt with nothing to undo; `current` becomes the redo.
    std::optional<Step> undo(Step current) { return step(m_undo, m_redo, std::move(current)); }
    std::optional<Step> redo(Step current) { return step(m_redo, m_undo, std::move(current)); }

    // The next commit starts a step of its own, such as after another slide is selected.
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
