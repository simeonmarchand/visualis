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

ItemOrder::ItemOrder(const QList<Group> &groups, const QUuid &itemId, const QStringList &labels)
    : m_groups(groups)
    , m_itemId(itemId)
    , m_labels(labels)
{
    const SequenceMatch match = matchSequence(labels, groups);
    QList<OrderStep> steps;
    for (int i = 0; i < labels.size(); ++i) {
        if (!match.steps[i].isNull())
            steps << OrderStep{i, match.steps[i], {}};
        else if (isLyricless(labels[i]))
            steps << OrderStep{i, blankStepId(itemId, labels[i]), labels[i].trimmed()};
    }
    if (!std::ranges::all_of(steps, &OrderStep::isBlank))
        m_steps = steps;
}

QList<QUuid> ItemOrder::groupIds() const
{
    QList<QUuid> ids;
    for (const OrderStep &step : m_steps)
        ids << step.groupId;
    return ids;
}

QList<QUuid> ItemOrder::songGroupIds() const
{
    QList<QUuid> ids;
    for (const OrderStep &step : m_steps) {
        if (!step.isBlank())
            ids << step.groupId;
    }
    return ids;
}

QString ItemOrder::problem() const
{
    if (m_labels.size() > songlimits::kSteps)
        return QStringLiteral("Couldn't change the order: %1.").arg(limitError(QStringLiteral("steps"), m_labels.size(), songlimits::kSteps));
    if (m_steps.isEmpty())
        return QStringLiteral("The order needs at least one of the song's groups.");
    return {};
}

bool ItemOrder::canHold(const Group &group) const
{
    return !group.label.trimmed().isEmpty() && matchSequence({group.label}, m_groups).steps.first() == group.id;
}

ItemOrder ItemOrder::inserted(const QString &label, int before) const
{
    QStringList edited = m_labels;
    edited.insert(hasStep(before) ? m_steps[before].label : m_labels.size(), label);
    return withLabels(edited);
}

ItemOrder ItemOrder::moved(int from, int to) const
{
    if (!hasStep(from) || !hasStep(to))
        return *this;
    // The step goes before the step that follows its new place, or to the end.
    const int next = to > from ? to + 1 : to;
    const int target = hasStep(next) ? m_steps[next].label : int(m_labels.size());
    QStringList edited = m_labels;
    edited.move(m_steps[from].label, to > from ? target - 1 : target);
    return withLabels(edited);
}

ItemOrder ItemOrder::removed(int index) const
{
    if (!hasStep(index))
        return *this;
    QStringList edited = m_labels;
    edited.removeAt(m_steps[index].label);
    return withLabels(edited);
}

} // namespace visualis
