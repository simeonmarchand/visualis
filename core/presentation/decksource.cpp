#include "presentation/decksource.h"

#include <QFileInfo>
#include <QTimeZone>

namespace visualis {

DeckStamp stampOf(const QString &path)
{
    const QFileInfo info(path);
    if (path.isEmpty() || !info.isFile())
        return {};
    return {info.size(), info.lastModified(QTimeZone::UTC)};
}

DeckState deckState(const DeckSource &source)
{
    if (source.path.isEmpty())
        return DeckState::Unknown;
    const DeckStamp now = stampOf(source.path);
    if (now.isNull())
        return DeckState::Missing;
    if (source.imported.isNull())
        return DeckState::Unknown;
    return now == source.imported ? DeckState::Unchanged : DeckState::Changed;
}

} // namespace visualis
