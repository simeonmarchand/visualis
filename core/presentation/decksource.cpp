#include "presentation/decksource.h"
#include "deck/slideimages.h"

#include <QFileInfo>
#include <QTimeZone>

namespace visualis {

DeckStamp stampOf(const QString &path)
{
    const QFileInfo info(path);
    if (path.isEmpty())
        return {};
    if (info.isDir()) {
        // A folder of slide images (#515): their total size and the latest of their times, so an
        // image exported again, added or removed changes it, and other files don't.
        DeckStamp stamp{0, info.lastModified(QTimeZone::UTC)};
        QDateTime latest;
        for (const QString &image : listSlideImages(path).images) {
            const QFileInfo file(image);
            stamp.size += file.size();
            if (const QDateTime t = file.lastModified(QTimeZone::UTC); !latest.isValid() || t > latest)
                latest = t;
        }
        if (latest.isValid())
            stamp.modified = latest;
        return stamp;
    }
    if (!info.isFile())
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
