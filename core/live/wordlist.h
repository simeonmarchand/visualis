#pragma once

#include <QString>
#include <QStringList>

namespace visualis {

// Returns "a", "a and b" or "a, b and c".
inline QString inWords(const QStringList &parts)
{
    if (parts.size() < 2)
        return parts.value(0);
    return parts.first(parts.size() - 1).join(QStringLiteral(", ")) + QStringLiteral(" and ") + parts.last();
}

// Joins the names as inWords does. Past `most` names, it ends with a count of the rest, as in "a, b, c and 2 more".
inline QString firstInWords(const QStringList &names, qsizetype most)
{
    if (names.size() <= most)
        return inWords(names);
    return inWords(names.first(most) << QStringLiteral("%1 more").arg(names.size() - most));
}

} // namespace visualis
