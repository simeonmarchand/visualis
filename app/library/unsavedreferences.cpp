#include "library/unsavedreferences.h"

#include "service/service.h"

#include <QLoggingCategory>
#include <QStringList>

#include <algorithm>

using namespace visualis;

Q_LOGGING_CATEGORY(lcUnsaved, "visualis.services")

bool UnsavedReferences::hasReading(const Service &service, const QUuid &item)
{
    return std::ranges::any_of(service.items, [&](const ServiceItem &it) {
        return it.id == item && it.kind == ServiceItem::Kind::Scripture;
    });
}

QString UnsavedReferences::text() const
{
    QStringList lines;
    for (const Entry &entry : m_entries)
        lines << entry.message;
    return lines.join(u'\n');
}

void UnsavedReferences::add(const QUuid &service, const QUuid &reading, const QString &title, const QString &typed,
                            Why why)
{
    QString message;
    switch (why) {
    case Why::Live:
        message = tr("The reference \"%1\" for the reading \"%2\" wasn't saved: its reading is live. "
                     "Type it again and press Return to show it.");
        break;
    case Why::ReadingRemoved:
        message = tr("The reference \"%1\" for the reading \"%2\" wasn't saved: its reading was removed.");
        break;
    case Why::ServiceOpened:
        message = tr("The reference \"%1\" for the reading \"%2\" wasn't saved: another service was opened.");
        break;
    case Why::LibraryClosed:
        message = tr("The reference \"%1\" for the reading \"%2\" wasn't saved: the library was closed.");
        break;
    case Why::SaveFailed:
        message = tr("The reference \"%1\" for the reading \"%2\" couldn't be saved.");
        break;
    }
    message = message.arg(typed.trimmed(), title);
    qCWarning(lcUnsaved).noquote() << message;   // at quit, the log is all that's left of it
    m_entries.removeIf([&](const Entry &entry) { return entry.reading == reading; });
    m_entries.append({reading, why == Why::Live ? service : QUuid(), message});
    emit changed();
}

void UnsavedReferences::saved(const QUuid &reading)
{
    forget([&](const Entry &entry) { return entry.reading == reading; });
}

void UnsavedReferences::serviceStored(const Service &service)
{
    forget([&](const Entry &entry) {
        return entry.liveIn == service.id && !hasReading(service, entry.reading);
    });
}

void UnsavedReferences::serviceRemoved(const QUuid &service)
{
    forget([&](const Entry &entry) { return entry.liveIn == service; });
}

bool UnsavedReferences::hasLiveReadingOf(const QUuid &service) const
{
    return std::ranges::any_of(m_entries, [&](const Entry &entry) { return entry.liveIn == service; });
}

void UnsavedReferences::clear()
{
    forget([](const Entry &) { return true; });
}

void UnsavedReferences::forget(const std::function<bool(const Entry &)> &gone)
{
    if (m_entries.removeIf(gone) > 0)
        emit changed();
}
