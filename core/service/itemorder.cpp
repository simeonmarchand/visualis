#include "service/itemorder.h"

#include "song/labels.h"
#include "song/slidelist.h"
#include "song/songlimits.h"

#include <algorithm>

namespace visualis {

QUuid blankStepId(const QUuid &itemId, const QString &label)
{
    return QUuid::createUuidV5(itemId, label.trimmed().toLower());
}

QList<OrderStep> orderSteps(const QList<Group> &groups, const QUuid &itemId, const QStringList &labels)
{
    const SequenceMatch match = matchSequence(labels, groups);
    QList<OrderStep> steps;
    for (int i = 0; i < labels.size(); ++i) {
        if (!match.steps[i].isNull())
            steps << OrderStep{i, match.steps[i], {}};
        else if (isLyricless(labels[i]))
            steps << OrderStep{i, blankStepId(itemId, labels[i]), labels[i].trimmed()};
    }
    if (std::ranges::all_of(steps, &OrderStep::isBlank))
        return {};
    return steps;
}

QStringList withStepInserted(const QStringList &labels, const QList<OrderStep> &steps, int before, const QString &label)
{
    QStringList edited = labels;
    edited.insert(before >= 0 && before < steps.size() ? steps[before].label : labels.size(), label);
    return edited;
}

QStringList withStepMoved(const QStringList &labels, const QList<OrderStep> &steps, int from, int to)
{
    // The step goes before the one that follows its new place, or to the end.
    const int next = to > from ? to + 1 : to;
    const int target = next < steps.size() ? steps[next].label : int(labels.size());
    QStringList edited = labels;
    edited.move(steps[from].label, to > from ? target - 1 : target);
    return edited;
}

QStringList withStepRemoved(const QStringList &labels, const QList<OrderStep> &steps, int index)
{
    QStringList edited = labels;
    edited.removeAt(steps[index].label);
    return edited;
}

QString orderProblem(const QList<Group> &groups, const QUuid &itemId, const QStringList &labels)
{
    if (labels.size() > songlimits::kSteps)
        return QStringLiteral("Couldn't change the order: %1.").arg(limitError(QStringLiteral("steps"), labels.size(), songlimits::kSteps));
    if (orderSteps(groups, itemId, labels).isEmpty())
        return QStringLiteral("The order needs at least one of the song's groups.");
    return {};
}

} // namespace visualis
