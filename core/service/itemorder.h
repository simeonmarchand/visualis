#pragma once

#include "song/song.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <QUuid>

namespace visualis {

// One step of an ItemOrder. The operator can go to it.
struct OrderStep
{
    int label = 0;        // its index in the order's labels
    QUuid groupId;        // the song's group, or the blank group that the live copy adds for the step
    QString blankLabel;   // a blank step's label; empty for a group of the song

    // A blank step always has a label, because an empty label isn't lyricless (isLyricless).
    bool isBlank() const { return !blankLabel.isEmpty(); }
    bool operator==(const OrderStep &) const = default;
};

// Returns the id of the blank group for lyricless label `label` of item `itemId`. The id is built from
// the item and the label, so it's the same each time the service loads.
QUuid blankStepId(const QUuid &itemId, const QString &label);

// A service item's own order for its song. It has a list of labels from Planning Center
// (ServiceItem::customSequence, #55) and the steps that the labels give. The live item plays this
// order, and the Arrangements bar in Show edits it (#596).
//
// A label doesn't have to match a group's name exactly (matchSequence: "Pre Chorus 1" finds
// "PreChorus"). A lyricless label that the song has no group for (Intro, Turnaround, Ending) is a
// blank step. Other unmatched labels aren't steps, but every edit keeps them in the list.
class ItemOrder
{
public:
    ItemOrder() = default;
    ItemOrder(const QList<Group> &groups, const QUuid &itemId, const QStringList &labels);

    // Returns by value, so a loop over the steps of a temporary order is safe.
    QStringList labels() const { return m_labels; }
    // This is empty when no label names one of the song's groups. The item then plays its arrangement.
    QList<OrderStep> steps() const { return m_steps; }
    QList<QUuid> groupIds() const;       // one per step
    QList<QUuid> songGroupIds() const;   // the same without the blank steps
    // Tells the operator why the item can't play this order. It's empty when the item can play it.
    QString problem() const;
    // Whether the order can have a step for `group`. Looking up the group's label must find that group.
    // One of two groups with the same label can't have a step, and neither can a group in another
    // language.
    bool canHold(const Group &group) const;

    // These return the order after an edit. Positions count steps only. A label that isn't a step stays
    // after the step before it. A move or removal that is out of range changes nothing.
    // `label` goes before step `before`, or at the end if `before` is out of range.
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
