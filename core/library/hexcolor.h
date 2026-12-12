#pragma once

#include <QString>
#include <optional>

namespace visualis {

// A color as stored: "#RRGGBB" for "#rrggbb" in either case, empty for empty (no color), and
// nullopt for anything else.
std::optional<QString> storedColor(const QString &color);

} // namespace visualis
