#include "library/hexcolor.h"

#include <QRegularExpression>

namespace visualis {

std::optional<QString> storedColor(const QString &color)
{
    if (color.isEmpty())
        return QString();
    static const QRegularExpression hex(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    return hex.match(color).hasMatch() ? std::optional(color.toUpper()) : std::nullopt;
}

} // namespace visualis
