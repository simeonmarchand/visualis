#pragma once

#include <QString>
#include <QStringList>

namespace visualis {

// "a", "a and b", "a, b and c".
inline QString inWords(const QStringList &parts)
{
    if (parts.size() < 2)
        return parts.value(0);
    return parts.first(parts.size() - 1).join(QStringLiteral(", ")) + QStringLiteral(" and ") + parts.last();
}

} // namespace visualis
