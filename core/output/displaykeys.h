#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QRect>
#include <QString>

#include <algorithm>
#include <optional>
#include <utility>

namespace visualis {

// Each display's identity, as last read while the system still listed the display (#276).
// In #276, macOS dropped an unplugged display from its active display list about a second
// before Qt removed its screen. A choice saved in that gap would use the fallback key, which is
// the name, and would never match the display when it comes back. The output would then wait
// for it forever.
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

// A display as the system lists it. On macOS the list comes from CoreGraphics.
struct SystemDisplay
{
    QRect bounds;   // global points, origin at the top-left of the main display, like QScreen
    bool mirrorsAnother = false;   // a secondary in a mirror set
    quint32 vendor = 0;   // vendor, model, and serial are from the monitor's EDID; 0 when it has none
    quint32 model = 0;
    quint32 serial = 0;
};

// Returns the key of the screen at `geometry`, or nullopt if no listed display is there. A mirror
// is never the screen, because Qt makes a screen only for a mirror set's primary and the mirrors
// share its bounds. The key is the monitor's EDID vendor:model:serial, so it stays the same after
// replugs, restarts, and moves to another port. The key is not the display UUID, because a
// replugged virtual display got a new UUID depending on what else was connected (#19). A display
// that reports no vendor or model, such as AirPlay or Sidecar, uses `name` as its key.
inline std::optional<QString> displayKeyAt(const QList<SystemDisplay> &listed, const QRect &geometry,
                                           const QString &name)
{
    for (const SystemDisplay &d : listed) {
        if (d.mirrorsAnother || d.bounds != geometry)
            continue;
        if (d.vendor == 0 && d.model == 0)
            return name;
        return QStringLiteral("%1:%2:%3").arg(d.vendor).arg(d.model).arg(d.serial);
    }
    return std::nullopt;
}

} // namespace visualis
