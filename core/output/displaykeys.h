#pragma once

#include <QHash>
#include <QObject>
#include <QString>

#include <optional>

namespace visualis {

// Each display's identity, as last read while the system still listed the display (#276).
// When a display is unplugged, macOS drops it from its display list about a second before Qt
// removes its screen. A choice saved in that gap would use the fallback, which is the name, and
// would never match the display when it comes back. The output would then wait for it forever.
class DisplayKeys
{
public:
    // `read` is the identity read now, or nullopt when the system doesn't list the display.
    // A nullopt keeps the identity from the last read.
    void update(const QObject *display, const std::optional<QString> &read)
    {
        if (read)
            m_keys.insert(display, *read);
    }
    // Returns the identity from the last read, or `fallback` if there is none.
    QString key(const QObject *display, const QString &fallback) const { return m_keys.value(display, fallback); }
    // Call this when the display is gone. Returns its identity, or `fallback` if there is none.
    // Then forgets the identity, because a new display can reuse the old display's address.
    QString take(const QObject *display, const QString &fallback)
    {
        return m_keys.contains(display) ? m_keys.take(display) : fallback;
    }

private:
    QHash<const QObject *, QString> m_keys;
};

} // namespace visualis
