#pragma once

#include "song/song.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <QUuid>

namespace visualis {

// A service item's own order for its song: a list of labels from Planning Center
// (ServiceItem::customSequence, #55). The live item plays it, and Show's Arrangements bar edits it (#596).

// One step that the operator can land on.
struct OrderStep
{
    int label = 0;        // its index in the item's list
    QUuid groupId;        // the song's group, or the blank group that the live copy adds for the step
    QString blankLabel;   // a blank step's label; empty for a group of the song

    bool isBlank() const { return !blankLabel.isEmpty(); }
    bool operator==(const OrderStep &) const = default;
};

// The id of the blank group for lyricless label `label` of item `itemId`. Named from the item and
// label, so it's the same id each time the service loads.
QUuid blankStepId(const QUuid &itemId, const QString &label);

// The steps that `labels` give. Labels match groups forgivingly (matchSequence: "Pre Chorus 1" finds
// "PreChorus"). A lyricless label the song has no group for (Intro, Turnaround, Ending) is a blank
// step. Other unmatched labels aren't steps. Empty when no label names one of the song's groups, and
// then the item plays its arrangement.
QList<OrderStep> orderSteps(const QList<Group> &groups, const QUuid &itemId, const QStringList &labels);

// Edits to `labels`, whose steps are `steps`. Positions count steps, and must be in range except
// where noted. A label that isn't a step keeps its place after the step before it.
QStringList withStepInserted(const QStringList &labels, const QList<OrderStep> &steps, int before, const QString &label);   // at the end if out of range
QStringList withStepMoved(const QStringList &labels, const QList<OrderStep> &steps, int from, int to);
QStringList withStepRemoved(const QStringList &labels, const QList<OrderStep> &steps, int index);

// Why the item can't play this order, for the operator, or empty when it can.
QString orderProblem(const QList<Group> &groups, const QUuid &itemId, const QStringList &labels);

} // namespace visualis
