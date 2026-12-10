#pragma once

#include <QHash>
#include <QObject>
#include <QString>

#include <optional>

namespace visualis {

// Each display's identity, kept from while the system could still read it (#276). When a
// display is unplugged, macOS drops it from its display list about a second before Qt removes
// its screen. A choice saved in that gap under the fallback (the name) would never match the
// display when it comes back, so the output would wait for it forever.
class DisplayKeys
{
public:
    // `read` is the identity read now, or nullopt when the system doesn't list the display,
    // which keeps the identity last read.
    void update(const QObject *display, const std::optional<QString> &read)
    {
        if (read)
            m_keys.insert(display, *read);
    }
    // The identity last read, else `fallback`.
    QString key(const QObject *display, const QString &fallback) const { return m_keys.value(display, fallback); }
    // The display is gone: its identity, else `fallback`. Forgets it, as a new display can reuse its address.
    QString take(const QObject *display, const QString &fallback)
    {
        return m_keys.contains(display) ? m_keys.take(display) : fallback;
    }

private:
    QHash<const QObject *, QString> m_keys;
};

} // namespace visualis
