#pragma once

#include <QString>
#include <optional>

namespace visualis {

// Normalizes a color for storage. "#rrggbb" in either case becomes "#RRGGBB". An empty string
// stays empty and means no color. Anything else gives nullopt.
std::optional<QString> storedColor(const QString &color);

} // namespace visualis
