#pragma once

#include "song/song.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <QUuid>

namespace visualis {

// One step of an ItemOrder that the operator can land on.
struct OrderStep
{
    int label = 0;        // its index in the order's labels
    QUuid groupId;        // the song's group, or the blank group that the live copy adds for the step
    QString blankLabel;   // a blank step's label; empty for a group of the song

    // A blank step always has a label, because an empty label isn't lyricless (isLyricless).
    bool isBlank() const { return !blankLabel.isEmpty(); }
    bool operator==(const OrderStep &) const = default;
};

// The id of the blank group for lyricless label `label` of item `itemId`. Named from the item and
// label, so it's the same id each time the service loads.
QUuid blankStepId(const QUuid &itemId, const QString &label);

// A service item's own order for its song: a list of labels from Planning Center
// (ServiceItem::customSequence, #55), and the steps they give. The live item plays it, and Show's
// Arrangements bar edits it (#596).
//
// Labels match groups forgivingly (matchSequence: "Pre Chorus 1" finds "PreChorus"). A lyricless
// label the song has no group for (Intro, Turnaround, Ending) is a blank step. Other unmatched
// labels aren't steps, but they stay in the list through every edit.
class ItemOrder
{
public:
    ItemOrder() = default;
    ItemOrder(const QList<Group> &groups, const QUuid &itemId, const QStringList &labels);

    // By value, so a loop over a temporary order's steps is safe.
    QStringList labels() const { return m_labels; }
    // Empty when no label names one of the song's groups. The item then plays its arrangement.
    QList<OrderStep> steps() const { return m_steps; }
    QList<QUuid> groupIds() const;       // one per step
    QList<QUuid> songGroupIds() const;   // the same without the blank steps
    // Why the item can't play this order, for the operator, or empty when it can.
    QString problem() const;
    // Whether the order can have a step for `group`: its label must lead back to it. One of two
    // groups with the same label can't, and neither can a group in another language.
    bool canHold(const Group &group) const;

    // The order after an edit. Positions count steps. A label that isn't a step keeps its place
    // after the step before it. A move or removal out of range changes nothing.
    // `label` goes before step `before`, or at the end if that's out of range.
    ItemOrder inserted(const QString &label, int before) const;
    ItemOrder moved(int from, int to) const;
    ItemOrder removed(int index) const;

private:
    bool hasStep(int index) const { return index >= 0 && index < m_steps.size(); }
    ItemOrder withLabels(const QStringList &labels) const { return {m_groups, m_itemId, labels}; }

    QList<Group> m_groups;
    QUuid m_itemId;
    QStringList m_labels;
    QList<OrderStep> m_steps;
};

} // namespace visualis
