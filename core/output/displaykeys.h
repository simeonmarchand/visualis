#pragma once

#include <QHash>
#include <QString>

#include <functional>
#include <optional>

namespace visualis {

// Each display's identity, kept from while the system could still report it (#276). When a
// display is unplugged, macOS drops it from its display list about a second before Qt removes
// its screen. A choice saved in that gap under the fallback (the name) would never match the
// display when it comes back, so the output would wait for it forever.
class DisplayKeys
{
public:
    // Reads a display's identity now; nullopt when the system doesn't list the display.
    using Lookup = std::function<std::optional<QString>(const void *display)>;

    explicit DisplayKeys(Lookup lookup) : m_lookup(std::move(lookup)) {}

    // The identity read now, else the last one read for this display, else `fallback`.
    QString key(const void *display, const QString &fallback);
    // The display is gone: its last identity read, else `fallback`. Not read again, since another
    // display may have moved to its place. Forgets it, as a new display can reuse its handle.
    QString remove(const void *display, const QString &fallback);

private:
    Lookup m_lookup;
    QHash<const void *, QString> m_last;
};

} // namespace visualis
