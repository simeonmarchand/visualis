#include "presentation/decksource.h"

#include "presentation/presentationstore.h"
#include "service/service.h"

#include <QFileInfo>
#include <QTimeZone>

namespace visualis {

std::optional<DeckStamp> stampOf(const QString &path)
{
    const QFileInfo info(path);
    if (path.isEmpty() || !info.isFile())
        return std::nullopt;
    return DeckStamp{info.size(), info.lastModified(QTimeZone::UTC)};
}

DeckState deckState(const DeckSource &source)
{
    if (source.path.isEmpty())
        return DeckState::Unknown;
    const std::optional<DeckStamp> now = stampOf(source.path);
    if (!now)
        return DeckState::Missing;
    if (source.imported.isNull())
        return DeckState::Unknown;
    return *now == source.imported ? DeckState::Unchanged : DeckState::Changed;
}

QList<DeckSource> deckSources(Library &library, const QList<ServiceItem> &items)
{
    QList<DeckSource> sources;
    const PresentationStore store(library);
    for (const ServiceItem &item : items) {
        if (item.kind != ServiceItem::Kind::Presentation)
            continue;
        const std::optional<PresentationStore::Source> source = store.source(item.ref);
        if (source && !source->path.isEmpty())
            sources << DeckSource{item.id, item.title, source->path, source->stamp};
    }
    return sources;
}

QList<DeckSource> changedDecks(const QList<DeckSource> &sources)
{
    QList<DeckSource> changed;
    for (const DeckSource &s : sources) {
        if (deckState(s) == DeckState::Changed)
            changed << s;
    }
    return changed;
}

} // namespace visualis
