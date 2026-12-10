#include "output/displaykeys.h"

namespace visualis {

QString DisplayKeys::key(const void *display, const QString &fallback)
{
    if (const std::optional<QString> read = m_lookup(display)) {
        m_last.insert(display, *read);
        return *read;
    }
    return m_last.value(display, fallback);
}

QString DisplayKeys::remove(const void *display, const QString &fallback)
{
    return m_last.contains(display) ? m_last.take(display) : fallback;
}

} // namespace visualis
