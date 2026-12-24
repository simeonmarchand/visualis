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

} // namespace visualis
