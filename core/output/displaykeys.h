#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

#include <algorithm>
#include <optional>
#include <utility>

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
    // For a display never read successfully: stores `read` if it found the display. Never
    // replaces an identity already stored.
    void fill(const QObject *display, const std::optional<QString> &read)
    {
        if (read && !m_keys.contains(display))
            m_keys.insert(display, *read);
    }
    // A read of every display at once. Stored only if every display was found: while one display
    // is missing, another may have moved into its place and been read as it.
    void updateAll(const QList<std::pair<const QObject *, std::optional<QString>>> &reads)
    {
        if (std::any_of(reads.cbegin(), reads.cend(), [](const auto &r) { return !r.second; }))
            return;
        for (const auto &[display, read] : reads)
            m_keys.insert(display, *read);
    }
    // Whether a read has found this display.
    bool has(const QObject *display) const { return m_keys.contains(display); }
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
